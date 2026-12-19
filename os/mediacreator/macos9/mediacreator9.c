/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Media Creator for Mac OS 9 (Retro68): the same panes, texts,
 * disc check and media writer as on Windows, Mac OS X and Linux
 * (../core), drawn by the real Toolbox and Appearance Manager, laid out
 * like Install EncoreOS (os/installer).
 *
 * Mac OS 9 specifics:
 *   - the Mac OS install CD in the CD drive is found by itself (a locked
 *     volume other than the startup disk whose disc passes the disc
 *     check) and read raw through its driver, as Disk Copy reads a disc;
 *     or a disc image is chosen with the standard Open dialog and read
 *     through the File Manager;
 *   - the output is an ISO image file chosen with the standard Save
 *     dialog (writing USB sticks from Mac OS 9 comes later);
 *   - the EncoreOS base image is "encoreos-base.img" in the application's
 *     folder, or chosen with an Open dialog if it isn't there;
 *   - the job is stepped from the event loop, so the Mac stays usable.
 * File Manager offsets are 32-bit: images up to 2 GB (install CDs and the
 * 1 GiB base are well under that).
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>

#include "../../installer/appearance_compat.h"
#include "../core/blockio.h"
#include "../core/media.h"
#include "../core/panes.h"

enum { kProcPushButton = 368, kProcProgressBar = 80 };

static WindowPtr gWin;
static ControlHandle gBack, gContinue, gProgress, gChoose, gUseCD;
static Rect gContent;
static Boolean gQuit;
static mc_state st;
static FSSpec gDiscSpec, gDestSpec, gBaseSpec;
static Boolean gHaveDest;
static unsigned long gNextScan;

/* ---- File Manager I/O for the core ---- */

typedef struct { short ref; short vref; } mfile;
static mfile fBase, fDisc, fDest;

static int m_read(void *h, uint64_t off, void *buf, uint32_t len)
{
    mfile *f = h;
    long n = (long)len;
    if (off + len > 0x7fffffffULL) return -1;
    if (SetFPos(f->ref, fsFromStart, (long)off)) return -1;
    return FSRead(f->ref, &n, buf) || n != (long)len ? -1 : 0;
}

static int m_write(void *h, uint64_t off, const void *buf, uint32_t len)
{
    mfile *f = h;
    long n = (long)len;
    if (off + len > 0x7fffffffULL) return -1;
    if (SetFPos(f->ref, fsFromStart, (long)off)) return -1;
    return FSWrite(f->ref, &n, buf) || n != (long)len ? -1 : 0;
}

static int m_flush(void *h)
{
    mfile *f = h;
    return FlushVol(NULL, f->vref) ? -1 : 0;
}

static const mc_io kMacIO = { m_read, m_write, m_flush };

static long FileSize(short ref)
{
    long eof = 0;
    GetEOF(ref, &eof);
    return eof;
}

static void CStrFromP(char *out, size_t size, const unsigned char *p)
{
    size_t n = p[0] < size - 1 ? p[0] : size - 1;
    memcpy(out, p + 1, n);
    out[n] = 0;
}

/* ---- the Mac OS CD in a CD drive ---- */

/* raw reads of a drive through its driver (ioRefNum: the driver, ioVRefNum:
 * the drive number), from the start of the disc; whole 512-byte blocks */
typedef struct { short drive, ref; } cdrv;
static cdrv gDrive;
static mc_block gCDBlock;
static Boolean gCDOpen;

static int drv_read(void *h, uint64_t off, void *buf, uint32_t len)
{
    cdrv *d = h;
    ParamBlockRec pb;
    if (off + len > 0x7fffffffULL) return -1;
    memset(&pb, 0, sizeof pb);
    pb.ioParam.ioRefNum = d->ref;
    pb.ioParam.ioVRefNum = d->drive;
    pb.ioParam.ioBuffer = buf;
    pb.ioParam.ioReqCount = (long)len;
    pb.ioParam.ioPosMode = fsFromStart;
    pb.ioParam.ioPosOffset = (long)off;
    return PBReadSync(&pb) || pb.ioParam.ioActCount != (long)len ? -1 : 0;
}

static const mc_io kDrvIO = { drv_read, NULL, NULL };

/* the drive's size, from its drive queue element (dQDrvSz, and dQDrvSz2
 * as the high word when qType is 1), in 512-byte blocks */
static uint64_t DriveBytes(short drive)
{
    QHdrPtr q = GetDrvQHdr();
    DrvQEl *e;
    for (e = (DrvQEl *)q->qHead; e; e = (DrvQEl *)e->qLink)
        if (e->dQDrive == drive) {
            uint32_t blocks = e->dQDrvSz;
            if (e->qType == 1) blocks |= (uint32_t)e->dQDrvSz2 << 16;
            return (uint64_t)blocks * 512;
        }
    return 0;
}

static Boolean OpenDrive(const mc_source *src, uint64_t *size)
{
    int drive, ref;
    if (sscanf(src->path, "drive %d %d", &drive, &ref) != 2) return false;
    gDrive.drive = (short)drive;
    gDrive.ref = (short)ref;
    *size = DriveBytes(gDrive.drive);
    if (!*size || mc_block_init(&gCDBlock, &kDrvIO, &gDrive, 2048, *size, 64L * 1024)) return false;
    gCDOpen = true;
    return true;
}

static void CloseDrive(void)
{
    if (gCDOpen) mc_block_free(&gCDBlock);
    gCDOpen = false;
}

static void CheckDrive(mc_source *src)
{
    uint64_t size;
    memset(&src->disc, 0, sizeof src->disc);
    if (OpenDrive(src, &size)) {
        mc_disc_check(mc_block_io.read, &gCDBlock, &src->disc);
        CloseDrive();
    } else {
        src->disc.status = MC_DISC_UNREADABLE;
    }
    src->checked = 1;
}

static mc_source gFileSource;
static Boolean gHaveFile;

/* the mounted CDs (locked volumes other than the startup disk), checked
 * once each; a usable one is chosen when the disc image isn't */
static void ScanCDs(void)
{
    mc_source old[MC_MAX_SOURCES];
    int oldN = st.source_count, n = 0, i, k;
    char selPath[64] = "";
    short bootV = 0;
    long bootD = 0;
    memcpy(old, st.sources, sizeof old);
    if (st.source_sel >= 0 && st.source_sel < oldN) snprintf(selPath, sizeof selPath, "%s", old[st.source_sel].path);
    FindFolder(kOnSystemDisk, kSystemFolderType, false, &bootV, &bootD);
    for (i = 1; n < MC_MAX_SOURCES - 1; i++) {
        HParamBlockRec pb;
        Str255 name;
        memset(&pb, 0, sizeof pb);
        pb.volumeParam.ioNamePtr = name;
        pb.volumeParam.ioVolIndex = (short)i;
        if (PBHGetVInfoSync(&pb)) break;
        if (pb.volumeParam.ioVRefNum == bootV) continue;
        if (!(pb.volumeParam.ioVAtrb & 0x8080)) continue;     /* hardware or software locked */
        mc_source *src = &st.sources[n];
        memset(src, 0, sizeof *src);
        src->kind = MC_SRC_DRIVE;
        src->has_disc = 1;
        CStrFromP(src->name, sizeof src->name, name);
        snprintf(src->path, sizeof src->path, "drive %d %d", pb.volumeParam.ioVDrvInfo, pb.volumeParam.ioVDRefNum);
        src->stamp = (uint16_t)pb.volumeParam.ioVRefNum;
        for (k = 0; k < oldN; k++)
            if (old[k].kind == MC_SRC_DRIVE && !strcmp(old[k].path, src->path) && old[k].stamp == src->stamp) {
                src->checked = old[k].checked;
                src->disc = old[k].disc;
            }
        if (!src->checked) CheckDrive(src);
        /* only Mac OS discs are offered: a locked data disk is not a source */
        if (src->disc.status == MC_DISC_OK || src->disc.status == MC_DISC_OLD_VERSION ||
            src->disc.status == MC_DISC_NO_ROM || src->disc.status == MC_DISC_DAMAGED) n++;
    }
    if (gHaveFile) st.sources[n++] = gFileSource;
    st.source_count = n;
    st.source_sel = -1;
    for (i = 0; i < n; i++) if (!strcmp(st.sources[i].path, selPath)) st.source_sel = i;
    if (st.source_sel < 0 || st.sources[st.source_sel].disc.status != MC_DISC_OK)
        for (i = 0; i < n; i++)
            if (st.sources[i].kind == MC_SRC_DRIVE && st.sources[i].disc.status == MC_DISC_OK) { st.source_sel = i; break; }
    if (st.source_sel < 0 && n) st.source_sel = n - 1;
    if (st.source_sel >= 0) mc_select_source(&st, st.source_sel);
    else st.disc_checked = 0;
}

static const mc_source *Chosen(void)
{
    return st.source_sel >= 0 && st.source_sel < st.source_count ? &st.sources[st.source_sel] : NULL;
}

static int CDIndex(void)
{
    int i;
    for (i = 0; i < st.source_count; i++) if (st.sources[i].kind == MC_SRC_DRIVE) return i;
    return -1;
}

/* ---- drawing ---- */

static void DrawCString(const char *s) { DrawText((Ptr)s, 0, (short)strlen(s)); }

/* the core writes '\n'; TextEdit wants '\r' */
static void DrawPara(const char *text, Rect *r)
{
    static char buf[1200];
    size_t n = strlen(text);
    if (n >= sizeof buf) n = sizeof buf - 1;
    for (size_t i = 0; i < n; i++) buf[i] = text[i] == '\n' ? '\r' : text[i];
    TextFont(1);
    TextSize(12);
    TextFace(0);
    TETextBox(buf, (long)n, r, teFlushDefault);
}

/* an original CD icon, 32 x 32 */
static void DrawDiscIcon(short left, short top)
{
    RGBColor face = { 0xE8E8, 0xE8E8, 0xF0F0 }, ring = { 0xAAAA, 0xAAAA, 0xCCCC },
             black = { 0, 0, 0 }, white = { 0xFFFF, 0xFFFF, 0xFFFF };
    Rect r;
    SetRect(&r, left + 2, top + 2, left + 30, top + 30);
    RGBForeColor(&face); PaintOval(&r);
    RGBForeColor(&black); FrameOval(&r);
    InsetRect(&r, 5, 5);
    RGBForeColor(&ring); FrameOval(&r);
    InsetRect(&r, 6, 6);
    RGBForeColor(&white); PaintOval(&r);
    RGBForeColor(&black); FrameOval(&r);
}

static void DrawPane(void)
{
    static char body[1024], line[256];
    Rect title, r = gContent;

    SetPort(gWin);
    EraseRect(&gWin->portRect);
    TextFont(0);
    TextSize(12);
    TextFace(bold);
    MoveTo(gContent.left, gContent.top + 12);
    DrawCString(mc_title_for(&st));
    TextFace(0);
    SetRect(&title, gContent.left, gContent.top + 20, gContent.right, gContent.top + 22);
    DrawThemeSeparator(&title, kThemeStateActive);

    r.top += 34;
    mc_body(&st, body, sizeof body);
    if (st.pane == MC_DEST) {
        r.bottom = r.top + 70;
        DrawPara("Click Continue to choose where to save the EncoreOS install image (ISO image "
                 "file). Burn it to a DVD, start a virtual machine from it, or write it to a USB "
                 "stick with the Media Creator on Windows, Mac OS X or Linux.", &r);
    } else {
        if (st.pane == MC_DISC) r.bottom = r.top + 66;          /* up to four lines */
        else if (st.pane == MC_CREATING) r.bottom = r.top + 36;
        DrawPara(body, &r);
    }

    if (st.pane == MC_DISC) {
        RGBColor white = { 0xFFFF, 0xFFFF, 0xFFFF }, black = { 0, 0, 0 }, red = { 0xAAAA, 0, 0 };
        Rect box;
        SetRect(&box, gContent.left + 2, gContent.top + 104, gContent.right - 2, gContent.top + 148);
        Rect fr = box;
        InsetRect(&fr, -1, -1);
        DrawThemeListBoxFrame(&fr, kThemeStateActive);
        RGBForeColor(&white); PaintRect(&box); RGBForeColor(&black);
        DrawDiscIcon(box.left + 8, box.top + 6);
        mc_disc_line(&st, line, sizeof line);
        TextFont(0); TextSize(12);
        if (st.disc_checked) TextFace(bold);
        MoveTo(box.left + 50, box.top + 20);
        DrawCString(line);
        TextFace(0);
        if (Chosen()) {
            RGBColor grey = { 0x4444, 0x4444, 0x4444 };
            TextFont(1); TextSize(10);
            RGBForeColor(&grey);
            MoveTo(box.left + 50, box.top + 35);
            DrawCString(Chosen()->kind == MC_SRC_DRIVE ? "The CD in the CD drive" : "Disc image file");
            RGBForeColor(&black);
            TextFont(0); TextSize(12);
        }
        const char *problem = mc_disc_problem(&st);
        if (problem && st.disc_checked) {
            Rect pr;
            SetRect(&pr, gContent.left, box.bottom + 12, gContent.right, box.bottom + 60);
            RGBForeColor(&red);
            DrawPara(problem, &pr);
            RGBForeColor(&black);
        }
    }
    if (st.pane == MC_CREATING) {
        TextFont(1); TextSize(12);
        MoveTo(gContent.left, gContent.top + 132);
        DrawCString(st.status);
    }
    DrawControls(gWin);
}

static void SetTitleC(ControlHandle c, const char *s)
{
    Str255 p;
    size_t n = strlen(s);
    p[0] = (unsigned char)n;
    memcpy(p + 1, s, n);
    SetControlTitle(c, p);
}

static void ShowPane(void)
{
    if (mc_can_go_back(st.pane)) ShowControl(gBack); else HideControl(gBack);
    if (st.pane == MC_DISC) ShowControl(gChoose); else HideControl(gChoose);
    if (st.pane == MC_DISC && CDIndex() >= 0 && Chosen() && Chosen()->kind == MC_SRC_FILE) ShowControl(gUseCD);
    else HideControl(gUseCD);
    if (st.pane == MC_CREATING) ShowControl(gProgress); else HideControl(gProgress);
    SetTitleC(gContinue, mc_continue_label(st.pane));
    HiliteControl(gContinue, mc_can_continue(&st) ? 0 : 255);
    SetPort(gWin);
    InvalRect(&gWin->portRect);
}

/* ---- actions ---- */

static void ChooseDisc(void)
{
    StandardFileReply reply;
    StandardGetFile(NULL, -1, NULL, &reply);
    if (!reply.sfGood) return;
    gDiscSpec = reply.sfFile;
    memset(&gFileSource, 0, sizeof gFileSource);
    gFileSource.kind = MC_SRC_FILE;
    CStrFromP(gFileSource.name, sizeof gFileSource.name, gDiscSpec.name);
    snprintf(gFileSource.path, sizeof gFileSource.path, "file %s", gFileSource.name);
    short ref;
    if (FSpOpenDF(&gDiscSpec, fsRdPerm, &ref) == noErr) {
        mfile f = { ref, gDiscSpec.vRefNum };
        mc_disc_check((mc_read_fn)m_read, &f, &gFileSource.disc);
        FSClose(ref);
    } else {
        gFileSource.disc.status = MC_DISC_UNREADABLE;
    }
    gFileSource.checked = 1;
    gHaveFile = true;
    ScanCDs();
    {
        int i;
        for (i = 0; i < st.source_count; i++)
            if (st.sources[i].kind == MC_SRC_FILE) mc_select_source(&st, i);
    }
    ShowPane();
}

static void UseCD(void)
{
    int i = CDIndex();
    if (i >= 0) mc_select_source(&st, i);
    ShowPane();
}

static Boolean ChooseDest(void)
{
    StandardFileReply reply;
    StandardPutFile("\pSave install image as:", "\pEncoreOS Install.iso", &reply);
    if (!reply.sfGood) return false;
    gDestSpec = reply.sfFile;
    gHaveDest = true;
    st.dest_count = 1;
    st.dest_sel = 0;
    char name[64];
    CStrFromP(name, sizeof name, gDestSpec.name);
    snprintf(st.dests[0].name, sizeof st.dests[0].name, "%s", name);
    snprintf(st.dests[0].path, sizeof st.dests[0].path, "%s", name);
    st.dests[0].is_device = 0;
    return true;
}

static Boolean FindBase(void)
{
    if (FSMakeFSSpec(0, 0, "\pencoreos-base.img", &gBaseSpec) == noErr) return true;
    {
        AlertStdAlertParamRec p;
        SInt16 item = 0;
        memset(&p, 0, sizeof p);
        p.movable = true;
        p.defaultText = (ConstStringPtr)"\pLocate...";
        p.cancelText = (ConstStringPtr)"\pCancel";
        p.defaultButton = kAlertStdAlertOKButton;
        p.cancelButton = kAlertStdAlertCancelButton;
        p.position = kWindowDefaultPosition;
        StandardAlert(kAlertNoteAlert,
            "\pWhere is the EncoreOS base image?",
            "\pThe file \322encoreos-base.img\323 comes with the Media Creator. Click Locate to find it.",
            &p, &item);
        if (item != kAlertStdAlertOKButton) return false;
    }
    StandardFileReply reply;
    StandardGetFile(NULL, -1, NULL, &reply);   /* "where is encoreos-base.img?" */
    if (!reply.sfGood) return false;
    gBaseSpec = reply.sfFile;
    return true;
}

static mc_job job;
static uint8_t *gBuf;
static long gChunk;

/* the copy buffer: 1 MB of temporary memory (outside the application's
 * small partition), else 128 KB of its own */
static Boolean GetBuffer(void)
{
    OSErr err;
    Handle h;
    if (gBuf) return true;
    h = TempNewHandle(1L << 20, &err);
    if (h && !err) {
        HLock(h);
        gBuf = (uint8_t *)*h;
        gChunk = 1L << 20;
        return true;
    }
    gBuf = (uint8_t *)NewPtr(128L << 10);
    gChunk = 128L << 10;
    return gBuf != NULL;
}

static void Fail(const char *why)
{
    st.failed = 1;
    snprintf(st.error, sizeof st.error, "%s", why);
    if (fBase.ref) FSClose(fBase.ref);
    if (fDisc.ref) FSClose(fDisc.ref);
    if (fDest.ref) FSClose(fDest.ref);
    fBase.ref = fDisc.ref = fDest.ref = 0;
    CloseDrive();
    st.pane = MC_DONE;
    ShowPane();
}

static void StartCreate(void)
{
    if (!GetBuffer()) { Fail("There is not enough memory. Give the Media Creator more memory in its Get Info window."); return; }
    if (!FindBase()) { Fail("The EncoreOS base image (encoreos-base.img) is needed next to the Media Creator."); return; }
    if (FSpOpenDF(&gBaseSpec, fsRdPerm, &fBase.ref)) { Fail("The EncoreOS base image could not be opened."); return; }
    fBase.vref = gBaseSpec.vRefNum;
    uint64_t discSize = 0;
    const mc_source *src = Chosen();
    if (!src) { Fail("No Mac OS disc is chosen."); return; }
    if (src->kind == MC_SRC_DRIVE) {
        if (!OpenDrive(src, &discSize)) { Fail("The Mac OS CD could not be read. Is it still in the drive?"); return; }
    } else {
        if (FSpOpenDF(&gDiscSpec, fsRdPerm, &fDisc.ref)) { Fail("The Mac OS disc image could not be opened."); return; }
        fDisc.vref = gDiscSpec.vRefNum;
        discSize = (uint64_t)FileSize(fDisc.ref);
    }
    FSpDelete(&gDestSpec);
    if (FSpCreate(&gDestSpec, 'EnMC', 'rodh', smSystemScript) ||
        FSpOpenDF(&gDestSpec, fsRdWrPerm, &fDest.ref)) {
        Fail("The ISO image file could not be created.");
        return;
    }
    fDest.vref = gDestSpec.vRefNum;
    if (mc_job_start(&job, &kMacIO, &fBase, (uint64_t)FileSize(fBase.ref),
                     gCDOpen ? (void *)&gCDBlock : (void *)&fDisc, discSize, &fDest, 1)) {
        Fail(job.error);
        return;
    }
    if (gCDOpen) job.disc_io = &mc_block_io;
    SetControlValue(gProgress, 0);
}

static void StepCreate(void)
{
    unsigned long until = TickCount() + 6;     /* about 0.1 s, then events again */
    while (job.phase < MC_JOB_DONE && TickCount() < until) mc_job_step(&job, gBuf, (uint32_t)gChunk);
    st.progress = mc_job_permille(&job);
    SetControlValue(gProgress, st.progress);
    snprintf(st.status, sizeof st.status,
             job.phase == MC_JOB_VERIFYING ? "Verifying..." : "Writing EncoreOS and \xD2%s\xD3...",
             st.disc.volume);
    if (job.phase == MC_JOB_FAILED) { Fail(job.error); return; }
    if (job.phase == MC_JOB_DONE) {
        FSClose(fBase.ref); if (fDisc.ref) FSClose(fDisc.ref); FSClose(fDest.ref);
        fBase.ref = fDisc.ref = fDest.ref = 0;
        CloseDrive();
        st.pane = MC_DONE;
        ShowPane();
        return;
    }
    Rect r;
    SetRect(&r, gContent.left, gContent.top + 118, gContent.right, gContent.top + 140);
    SetPort(gWin);
    InvalRect(&r);
}

static void Continue(void)
{
    if (!mc_can_continue(&st)) return;
    switch (st.pane) {
    case MC_DISC:
        /* one destination, chosen with the Save dialog on Continue */
        st.dest_count = 1;
        st.dest_sel = 0;
        snprintf(st.dests[0].name, sizeof st.dests[0].name, "ISO image file");
        st.dests[0].is_device = 0;
        st.pane = MC_DEST;
        break;
    case MC_DEST:
        if (!ChooseDest()) return;
        st.pane = MC_READY;
        break;
    case MC_READY:
        st.pane = MC_CREATING;
        ShowPane();
        StartCreate();
        break;
    case MC_CREATING:
        Fail("Creating the install image was stopped. The file is incomplete.");
        return;
    case MC_DONE:
        gQuit = true;
        return;
    default:
        mc_next(&st);
        if (st.pane == MC_DISC) ScanCDs();
    }
    ShowPane();
}

static void SetupWindow(void)
{
    Rect r, b;
    short w = 560, h = 400;
    Rect screen = qd.screenBits.bounds;

    SetRect(&r, 0, 0, w, h);
    OffsetRect(&r, (screen.right - w) / 2, (screen.bottom - h) / 2 + 10);
    gWin = NewCWindow(NULL, &r, "\pEncoreOS Media Creator", true, kWindowMovableModalDialogProc,
                      (WindowPtr)-1, false, 0);
    SetPort(gWin);
    SetThemeWindowBackground(gWin, kThemeBrushDialogBackgroundActive, false);
    SetRect(&gContent, 24, 16, w - 24, h - 60);

    SetRect(&b, w - 24 - 90, h - 40, w - 24, h - 20);
    gContinue = NewControl(gWin, &b, "\pContinue", true, 0, 0, 1, kProcPushButton, 0);
    {
        Boolean yes = true;
        SetControlData(gContinue, kControlEntireControl, kControlPushButtonDefaultTag, sizeof yes, &yes);
    }
    OffsetRect(&b, -102, 0);
    gBack = NewControl(gWin, &b, "\pGo Back", false, 0, 0, 1, kProcPushButton, 0);
    SetRect(&b, 24, h - 40, 24 + 90, h - 20);
    gChoose = NewControl(gWin, &b, "\pChoose...", false, 0, 0, 1, kProcPushButton, 0);
    OffsetRect(&b, 102, 0);
    gUseCD = NewControl(gWin, &b, "\pUse the CD", false, 0, 0, 1, kProcPushButton, 0);
    SetRect(&b, gContent.left, gContent.top + 96, gContent.right, gContent.top + 112);
    gProgress = NewControl(gWin, &b, "\p", false, 0, 0, 1000, kProcProgressBar, 0);
}

static void SetupMenus(void)
{
    MenuHandle apple = NewMenu(128, "\p\x14"), file = NewMenu(129, "\pFile");
    AppendMenu(apple, "\pAbout EncoreOS Media Creator...");
    AppendResMenu(apple, 'DRVR');
    AppendMenu(file, "\pQuit/Q");
    InsertMenu(apple, 0);
    InsertMenu(file, 0);
    DrawMenuBar();
}

int main(void)
{
    EventRecord ev;

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    RegisterAppearanceClient();
    SetupMenus();
    SetupWindow();
    ShowPane();

    while (!gQuit) {
        Boolean busy = st.pane == MC_CREATING && job.phase < MC_JOB_DONE;
        if (!WaitNextEvent(everyEvent, &ev, busy ? 0 : 30, NULL)) {
            if (busy) StepCreate();
            else if (st.pane == MC_DISC && TickCount() >= gNextScan) {
                /* a CD put in or ejected while the pane is up */
                int before = st.source_count, sel = st.source_sel;
                ScanCDs();
                if (st.source_count != before || st.source_sel != sel) ShowPane();
                gNextScan = TickCount() + 120;
            }
            continue;
        }
        switch (ev.what) {
        case updateEvt:
            BeginUpdate((WindowPtr)ev.message);
            DrawPane();
            EndUpdate((WindowPtr)ev.message);
            break;
        case mouseDown: {
            WindowPtr w;
            short part = FindWindow(ev.where, &w);
            if (part == inMenuBar) {
                long m = MenuSelect(ev.where);
                if ((m >> 16) == 129 && st.pane != MC_CREATING) gQuit = true;
                else if ((m >> 16) == 128 && (m & 0xFFFF) > 1) {
                    Str255 name;
                    GetMenuItemText(GetMenuHandle(128), m & 0xFFFF, name);
                    OpenDeskAcc(name);
                }
                HiliteMenu(0);
            } else if (part == inDrag) {
                DragWindow(w, ev.where, &qd.screenBits.bounds);
            } else if (part == inContent && w == gWin) {
                ControlHandle c;
                Point p = ev.where;
                SetPort(gWin);
                GlobalToLocal(&p);
                if (FindControl(p, gWin, &c) && TrackControl(c, p, NULL)) {
                    if (c == gContinue) Continue();
                    else if (c == gBack) { mc_back(&st); if (st.pane == MC_DISC) ScanCDs(); ShowPane(); }
                    else if (c == gChoose) ChooseDisc();
                    else if (c == gUseCD) UseCD();
                }
            }
            break;
        }
        case keyDown: {
            char ch = ev.message & charCodeMask;
            if (ch == '\r' || ch == 3) Continue();
            else if ((ev.modifiers & cmdKey) && (ch == 'q' || ch == 'Q') && st.pane != MC_CREATING) gQuit = true;
            else if (ch == 27 || ((ev.modifiers & cmdKey) && ch == '.')) {
                if (st.pane == MC_CREATING) Continue();
            }
            break;
        }
        default:
            break;
        }
        if (st.pane == MC_CREATING && job.phase < MC_JOB_DONE) StepCreate();
    }
    return 0;
}
