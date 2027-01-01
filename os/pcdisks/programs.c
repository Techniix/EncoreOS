/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS's own programs on this disk follow the system.
 *
 * EncoreOS Update replaces the PC side; Macintosh HD keeps the Mac
 * programs it was made with. This compares them with the ones the running
 * system ships (encored's programs service) half a minute after start and
 * brings over what changed, a piece at a time between events.
 *
 * What was brought over last is kept in "EncoreOS Programs" in the
 * Preferences folder, one line per program with its checksum. A program
 * whose shipped checksum is the kept one is left alone, wherever the
 * person put it or if they threw it away; so one that is missing though it
 * was here before is not put back. Without a line (a disk from before
 * this, or a program that is new) it is compared, replaced or added.
 * Extensions Manager's disabled folders count as the program's place.
 *
 * A replaced file keeps its place, name and Get Info comments: the new
 * forks are written to a file in "EncoreOS Old Programs" (Preferences) and
 * exchanged with the old ones (PBExchangeFiles), which is one step for the
 * disk and works while the old program is open; it keeps running from its
 * old forks. Those files are deleted at the next start.
 */
#include <Multiverse.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../wifi/core/wifimac.h"
#include "../installer/appearance_compat.h"
#include "appletalk.h"
#include "programs.h"

enum { kMaxPrograms = 96, kStartAfter = 30 * 60, kPiecesAtOnce = 6, kPiece = 4096, kRecordMax = 16384 };

typedef struct {
    char path[100];
    OSType type, creator;
    unsigned short flags;
    long len[2];                /* data, resource */
    unsigned long crc;
    unsigned long kept;         /* checksum brought over last */
    Boolean haveKept;
} Program;

typedef enum { kWait, kList, kNext, kCompare, kCopy, kDone } State;

static Program *gProg;
static short gCount, gAt, gFork, gRef = -1;
static long gPos;
static unsigned long gCrc;
static State gState = kWait;
static FSSpec gTarget, gTemp;
static Boolean gExists;
static short gChanged, gAdded;
static Boolean gRestart;        /* something that is loaded at start changed */
static Boolean gNewDisk;        /* no record yet: EncoreOS's first start from this disk */
static Boolean gIconsRead;      /* the icons of all of them were put in the desktop database once (recorded) */
static char gPiece[kPiece];

static unsigned long Crc(unsigned long crc, const unsigned char *p, long n)
{
    static unsigned long table[256];
    if (!table[1]) {
        unsigned long c;
        short i, k;
        for (i = 0; i < 256; i++) {
            for (c = (unsigned long)i, k = 0; k < 8; k++) c = c & 1 ? (c >> 1) ^ 0xEDB88320UL : c >> 1;
            table[i] = c;
        }
    }
    crc = ~crc;
    while (n-- > 0) crc = table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

/* --- places ------------------------------------------------------------------ */

/* System Folder folders by their Folder Manager types: their names differ
   between languages. The second is Extensions Manager's disabled one. */
static const struct { const char *name; OSType on, off; } kFolders[] = {
    { "Extensions", 'extn', 'extD' },
    { "Control Panels", 'ctrl', 'ctrD' },
    { "Startup Items", 'strt', 'strD' },
    { "Control Strip Modules", 'sdev', 0 },
    { "Apple Menu Items", 'amnu', 0 },
};

static OSErr FolderIn(short vref, long dir, const char *name, size_t len, Boolean make, long *out)
{
    CInfoPBRec pb;
    Str255 s;
    OSErr e;
    s[0] = (unsigned char)(len > 31 ? 31 : len);
    memcpy(s + 1, name, s[0]);
    memset(&pb, 0, sizeof pb);
    pb.dirInfo.ioVRefNum = vref;
    pb.dirInfo.ioDrDirID = dir;
    pb.dirInfo.ioNamePtr = s;
    e = PBGetCatInfoSync(&pb);
    if (e == noErr) {
        *out = pb.dirInfo.ioDrDirID;
        return pb.dirInfo.ioFlAttrib & ioDirMask ? noErr : dupFNErr;
    }
    if (!make || e != fnfErr) return e;
    memset(&pb, 0, sizeof pb);
    pb.dirInfo.ioVRefNum = vref;
    pb.dirInfo.ioDrDirID = dir;
    pb.dirInfo.ioNamePtr = s;
    e = PBDirCreateSync((HParmBlkPtr)&pb);
    *out = pb.dirInfo.ioDrDirID;
    return e;
}

/* Programs that have got another name: one that is there under the old name is
   renamed, and then brought up to date like any other. */
static const struct { const char *was, *is; } kRenamed[] = {
    { "Applications (Mac OS 9):Firmament", "Applications (Mac OS 9):Grace & Dread" },
};

/* The program's place, noErr when it is there, fnfErr when only the place
   is; folders are made when asked for. */
static OSErr Locate(const Program *p, Boolean make, FSSpec *spec)
{
    const char *rest = p->path, *colon;
    short vref, i;
    long dir, sysDir;
    OSErr e;
    Str255 leaf;

    if ((e = FindFolder(kOnSystemDisk, kSystemFolderType, false, &vref, &sysDir)) != noErr) return e;
    dir = 2;                                    /* the disk's top level */
    if (!strncmp(rest, "System Folder:", 14)) {
        rest += 14;
        dir = sysDir;
        for (i = 0; i < (short)(sizeof kFolders / sizeof kFolders[0]); i++) {
            size_t n = strlen(kFolders[i].name);
            if (strncmp(rest, kFolders[i].name, n) || rest[n] != ':') continue;
            wm_pstr(leaf, rest + n + 1);
            if (FindFolder(vref, kFolders[i].on, make, &vref, &dir) != noErr) return dirNFErr;
            if (!strchr(rest + n + 1, ':')) {
                short dv;
                long dd;
                if (FSMakeFSSpec(vref, dir, leaf, spec) == noErr) return noErr;
                if (kFolders[i].off && FindFolder(vref, kFolders[i].off, false, &dv, &dd) == noErr &&
                    FSMakeFSSpec(dv, dd, leaf, spec) == noErr) return noErr;
            }
            rest += n + 1;
            break;
        }
    }
    while ((colon = strchr(rest, ':')) != NULL) {
        if ((e = FolderIn(vref, dir, rest, (size_t)(colon - rest), make, &dir)) != noErr) return e == fnfErr ? dirNFErr : e;
        rest = colon + 1;
    }
    wm_pstr(leaf, rest);
    return FSMakeFSSpec(vref, dir, leaf, spec);
}

static OSErr OldFolder(short *vref, long *dir)
{
    OSErr e = FindFolder(kOnSystemDisk, kPreferencesFolderType, kCreateFolder, vref, dir);
    return e ? e : FolderIn(*vref, *dir, "EncoreOS Old Programs", 21, true, dir);
}

/* The forks replaced last time, unless something still has them open. */
static void EmptyOldFolder(void)
{
    short vref, i = 1;
    long dir;
    if (OldFolder(&vref, &dir) != noErr) return;
    for (;;) {
        CInfoPBRec pb;
        Str255 name;
        memset(&pb, 0, sizeof pb);
        pb.hFileInfo.ioVRefNum = vref;
        pb.hFileInfo.ioDirID = dir;
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioFDirIndex = i;
        if (PBGetCatInfoSync(&pb) != noErr) return;
        if ((pb.hFileInfo.ioFlAttrib & ioDirMask) || HDelete(vref, dir, name) != noErr) i++;
    }
}

/* --- the record --------------------------------------------------------------- */

static OSErr RecordSpec(FSSpec *spec)
{
    short vref;
    long dir;
    OSErr e = FindFolder(kOnSystemDisk, kPreferencesFolderType, kCreateFolder, &vref, &dir);
    return e ? e : FSMakeFSSpec(vref, dir, "\pEncoreOS Programs", spec);
}

static void LoadRecord(void)
{
    FSSpec spec;
    short ref, i;
    long n = kRecordMax - 1;
    char *t, *l, *next, *tab;
    OSErr e = RecordSpec(&spec);
    gNewDisk = e == fnfErr;
    if (e != noErr || FSpOpenDF(&spec, fsRdPerm, &ref) != noErr) return;
    if ((t = NewPtr(kRecordMax)) != NULL) {
        OSErr e = FSRead(ref, &n, t);
        if (e == noErr || e == eofErr) {
            t[n] = 0;
            for (l = t; *l; l = next) {
                next = strchr(l, '\r');
                if (next) *next++ = 0; else next = l + strlen(l);
                if (!(tab = strchr(l, '\t'))) continue;
                *tab = 0;
                if (!strcmp(l, "*icons")) gIconsRead = true;
                for (i = 0; i < (short)(sizeof kRenamed / sizeof kRenamed[0]); i++)
                    if (!strcmp(l, kRenamed[i].was)) l = (char *)kRenamed[i].is;
                for (i = 0; i < gCount; i++)
                    if (!strcmp(gProg[i].path, l)) {
                        gProg[i].kept = strtoul(tab + 1, NULL, 16);
                        gProg[i].haveKept = true;
                    }
            }
        }
        DisposePtr(t);
    }
    FSClose(ref);
}

static void SaveRecord(void)
{
    FSSpec spec;
    short ref, i;
    long n;
    char line[128];
    OSErr e = RecordSpec(&spec);
    if (e == fnfErr) e = FSpCreate(&spec, 'EnDk', 'pref', smSystemScript);
    if (e != noErr || FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr) return;
    SetEOF(ref, 0);
    if (gIconsRead) {
        n = snprintf(line, sizeof line, "*icons\t00000001\r");
        FSWrite(ref, &n, line);
    }
    for (i = 0; i < gCount; i++) {
        if (!gProg[i].haveKept) continue;
        n = snprintf(line, sizeof line, "%s\t%08lx\r", gProg[i].path, gProg[i].kept);
        FSWrite(ref, &n, line);
    }
    FSClose(ref);
}

/* --- the list ------------------------------------------------------------------ */

static void AddLine(void *user, const char *line)
{
    Program *p = &gProg[gCount];
    unsigned long type, creator, crc;
    unsigned flags;
    const char *tab = strchr(line, '\t');
    (void)user;
    if (!tab || gCount >= kMaxPrograms || (size_t)(tab - line) >= sizeof p->path) return;
    memset(p, 0, sizeof *p);
    memcpy(p->path, line, (size_t)(tab - line));
    if (sscanf(tab + 1, "%8lx%8lx %x %ld %ld %lx", &type, &creator, &flags, &p->len[0], &p->len[1], &crc) != 6) return;
    p->type = type;
    p->creator = creator;
    p->flags = (unsigned short)flags;
    p->crc = crc;
    gCount++;
}

static Boolean GetList(wm_bridge *b)
{
    short before = -1;
    if (!gProg && !(gProg = (Program *)NewPtr(kMaxPrograms * (Size)sizeof(Program)))) return false;
    gCount = 0;
    while (gCount != before && gCount < kMaxPrograms) {         /* a page at a time */
        eb_conn *c = wm_conn(b);
        before = gCount;
        if (!c || wm_done(b, eb_programs_list(c, (uint32_t)gCount, AddLine, NULL)) != EB_OK) return false;
    }
    return true;
}

/* --- one program ---------------------------------------------------------------- */

static void CloseFork(void)
{
    if (gRef != -1) FSClose(gRef);
    gRef = -1;
}

static OSErr OpenFork(FSSpec *s, short fork, char perm)
{
    CloseFork();
    gPos = 0;
    return fork ? FSpOpenRF(s, perm, &gRef) : FSpOpenDF(s, perm, &gRef);
}

static long ForkLen(const FSSpec *s, short fork)
{
    CInfoPBRec pb;
    Str255 name;
    memcpy(name, s->name, s->name[0] + 1);
    memset(&pb, 0, sizeof pb);
    pb.hFileInfo.ioVRefNum = s->vRefNum;
    pb.hFileInfo.ioDirID = s->parID;
    pb.hFileInfo.ioNamePtr = name;
    if (PBGetCatInfoSync(&pb) != noErr) return -1;
    return fork ? pb.hFileInfo.ioFlRLgLen : pb.hFileInfo.ioFlLgLen;
}

static void Settled(void)           /* this one is as shipped, or left out on purpose */
{
    gProg[gAt].kept = gProg[gAt].crc;
    gProg[gAt].haveKept = true;
    CloseFork();
    gAt++;
    gState = kNext;
}

static void GiveUp(void)            /* tried again at the next start */
{
    CloseFork();
    gAt++;
    gState = kNext;
}

static void StartCopy(void)
{
    short vref;
    long dir;
    Str255 name;
    char s[16];
    snprintf(s, sizeof s, "New %d", gAt + 1);
    wm_pstr(name, s);
    if (OldFolder(&vref, &dir) != noErr) { GiveUp(); return; }
    HDelete(vref, dir, name);
    FSMakeFSSpec(vref, dir, name, &gTemp);
    if (FSpCreate(&gTemp, gProg[gAt].creator, gProg[gAt].type, smSystemScript) != noErr) { GiveUp(); return; }
    gFork = 0;
    gCrc = 0;
    if (OpenFork(&gTemp, 0, fsRdWrPerm) != noErr) { GiveUp(); return; }
    gState = kCopy;
}

static void NewIcons(FSSpec *app, OSType creator);

static void Look(void)
{
    Program *p = &gProg[gAt];
    OSErr e;
    short i;
    for (i = 0; i < (short)(sizeof kRenamed / sizeof kRenamed[0]); i++)
        if (!strcmp(p->path, kRenamed[i].is) && Locate(p, false, &gTarget) == fnfErr) {
            Program old = *p;
            FSSpec was;
            FInfo info;
            Str255 name;
            strcpy(old.path, kRenamed[i].was);
            wm_pstr(name, strrchr(kRenamed[i].is, ':') + 1);
            if (Locate(&old, false, &was) == noErr && FSpGetFInfo(&was, &info) == noErr && info.fdCreator == p->creator)
                FSpRename(&was, name);
        }
    /* a disk whose programs an older version of this brought over still shows their first icons */
    if (!gIconsRead && (p->flags & 0x2000) && Locate(p, false, &gTarget) == noErr) NewIcons(&gTarget, p->creator);
    if (p->haveKept && p->kept == p->crc) { gAt++; return; }
    e = Locate(p, false, &gTarget);
    gExists = e == noErr;
    if (!gExists) {
        if (p->haveKept) { Settled(); return; }            /* thrown away or moved: the person's choice */
        e = Locate(p, true, &gTarget);
        if (e != fnfErr) { GiveUp(); return; }
        StartCopy();
        return;
    }
    if (ForkLen(&gTarget, 0) != p->len[0] || ForkLen(&gTarget, 1) != p->len[1]) { StartCopy(); return; }
    gFork = 0;
    gCrc = 0;
    if (OpenFork(&gTarget, 0, fsRdPerm) != noErr) { GiveUp(); return; }
    gState = kCompare;
}

static void Compare(void)
{
    Program *p = &gProg[gAt];
    short k;
    for (k = 0; k < kPiecesAtOnce; k++) {
        long n = p->len[gFork] - gPos;
        if (n > kPiece) n = kPiece;
        if (n > 0) {
            if (FSRead(gRef, &n, gPiece) != noErr) { GiveUp(); return; }
            gCrc = Crc(gCrc, (unsigned char *)gPiece, n);
            gPos += n;
        } else if (gFork == 0) {
            gFork = 1;
            if (OpenFork(&gTarget, 1, fsRdPerm) != noErr) { GiveUp(); return; }
        } else {
            CloseFork();
            if (gCrc == p->crc) Settled(); else StartCopy();
            return;
        }
    }
}

/* --- its icons ------------------------------------------------------------------- */

/* The Finder keeps the icons of a program and its documents in the disk's
   desktop database and does not look again when the program is replaced, so
   the new ones are put there here: what the Finder itself would read from
   the program's 'BNDL'. It shows them after the next start. */

static short LocalToId(const unsigned char *b, long len, OSType want, short local)
{
    long at = 8;                                /* after the signature, its ID and the count */
    short types = (short)((b[6] << 8 | b[7]) + 1);
    while (types-- > 0 && at + 6 <= len) {
        OSType t = (OSType)b[at] << 24 | (OSType)b[at + 1] << 16 | (OSType)b[at + 2] << 8 | b[at + 3];
        short n = (short)((b[at + 4] << 8 | b[at + 5]) + 1);
        for (at += 6; n-- > 0 && at + 4 <= len; at += 4)
            if (t == want && (short)(b[at] << 8 | b[at + 1]) == local) return (short)(b[at + 2] << 8 | b[at + 3]);
    }
    return 0;
}

static void PutIcons(short dt, OSType creator, OSType type, short id)
{
    static const struct { OSType res; char kind; } kIcons[] = {
        { 'ICN#', 1 }, { 'icl4', 2 }, { 'icl8', 3 }, { 'ics#', 4 }, { 'ics4', 5 }, { 'ics8', 6 },
        { 'icns', (char)239 },                  /* the whole family, Mac OS 8.5 and later */
    };
    short k;
    for (k = 0; k < (short)(sizeof kIcons / sizeof kIcons[0]); k++) {
        Handle h = Get1Resource(kIcons[k].res, id);
        DTPBRec pb;
        if (!h) continue;
        HLock(h);
        memset(&pb, 0, sizeof pb);
        pb.ioDTRefNum = dt;
        pb.ioDTBuffer = *h;
        pb.ioDTReqCount = GetHandleSize(h);
        pb.ioIconType = kIcons[k].kind;
        pb.ioFileCreator = creator;
        pb.ioFileType = type;
        PBDTAddIconSync(&pb);
        ReleaseResource(h);
    }
}

static void NewIcons(FSSpec *app, OSType creator)
{
    short old = CurResFile(), ref = FSpOpenResFile(app, fsRdPerm), i, n;
    Handle bndl;
    DTPBRec dt;
    if (ref == -1) return;
    UseResFile(ref);
    memset(&dt, 0, sizeof dt);
    dt.ioVRefNum = app->vRefNum;
    if ((bndl = Get1IndResource('BNDL', 1)) != NULL && GetHandleSize(bndl) >= 8 && PBDTGetPath(&dt) == noErr) {
        HLock(bndl);
        n = Count1Resources('FREF');
        for (i = 1; i <= n; i++) {
            Handle f = Get1IndResource('FREF', i);
            const unsigned char *b;
            short id;
            if (!f || GetHandleSize(f) < 6) continue;
            b = (const unsigned char *)*f;
            id = LocalToId((const unsigned char *)*bndl, GetHandleSize(bndl), 'ICN#', (short)(b[4] << 8 | b[5]));
            if (id) PutIcons(dt.ioDTRefNum, creator, (OSType)b[0] << 24 | (OSType)b[1] << 16 | (OSType)b[2] << 8 | b[3], id);
        }
        PBDTFlushSync(&dt);
    }
    CloseResFile(ref);
    UseResFile(old);
}

/* The new file is whole: into its place. */
static void PutInPlace(void)
{
    Program *p = &gProg[gAt];
    FInfo fi;
    CloseFork();
    if (gCrc != p->crc) { FSpDelete(&gTemp); GiveUp(); return; }
    if (gExists) {
        if (FSpExchangeFiles(&gTemp, &gTarget) != noErr) { FSpDelete(&gTemp); GiveUp(); return; }
        FSpDelete(&gTemp);          /* the old forks; when open, at the next start */
        gChanged++;
    } else {
        CMovePBRec mv;
        FSSpec moved;
        memset(&mv, 0, sizeof mv);
        mv.ioVRefNum = gTemp.vRefNum;
        mv.ioDirID = gTemp.parID;
        mv.ioNamePtr = gTemp.name;
        mv.ioNewDirID = gTarget.parID;
        if (PBCatMoveSync(&mv) != noErr) { FSpDelete(&gTemp); GiveUp(); return; }
        moved = gTemp;
        moved.parID = gTarget.parID;
        if (FSpRename(&moved, gTarget.name) != noErr) { FSpDelete(&moved); GiveUp(); return; }
        gAdded++;
    }
    if (FSpGetFInfo(&gTarget, &fi) == noErr) {
        fi.fdType = p->type;
        fi.fdCreator = p->creator;
        /* the shipped bundle, custom icon and invisible bits; label and
           place stay; not "inited", so the Finder reads its icons anew */
        fi.fdFlags = (short)((fi.fdFlags & 0x000E) | (p->flags & 0x7400));
        FSpSetFInfo(&gTarget, &fi);
    }
    if (gExists && (p->flags & 0x2000)) NewIcons(&gTarget, p->creator);     /* it has a bundle */
    if (!strncmp(p->path, "System Folder:", 14)) gRestart = true;
    Settled();
    SaveRecord();
    FlushVol(NULL, gTarget.vRefNum);        /* whole on the disk before the next one */
}

static void Copy(wm_bridge *b)
{
    Program *p = &gProg[gAt];
    short k;
    for (k = 0; k < kPiecesAtOnce; k++) {
        if (gPos < p->len[gFork]) {
            size_t got = 0;
            long n;
            eb_conn *c = wm_conn(b);
            if (!c || wm_done(b, eb_programs_read(c, p->path, (uint32_t)gFork, (uint32_t)gPos, gPiece, sizeof gPiece, &got)) != EB_OK ||
                !got || (n = (long)got, FSWrite(gRef, &n, gPiece)) != noErr) {
                CloseFork();
                FSpDelete(&gTemp);
                GiveUp();
                return;
            }
            gCrc = Crc(gCrc, (unsigned char *)gPiece, n);
            gPos += n;
        } else if (gFork == 0) {
            gFork = 1;
            if (OpenFork(&gTemp, 1, fsRdWrPerm) != noErr) { FSpDelete(&gTemp); GiveUp(); return; }
        } else {
            PutInPlace();
            return;
        }
    }
}

Boolean ProgramsStep(wm_bridge *b, void (*notify)(const char *))
{
    static unsigned long start;
    static short tries;
    if (!start) start = TickCount() + kStartAfter;
    switch (gState) {
    case kWait:
        if (TickCount() < start) return false;
        EmptyOldFolder();
        gState = kList;
        break;
    case kList:
        if (TickCount() < start) return false;
        if (!GetList(b)) {
            start = TickCount() + kStartAfter;
            if (++tries >= 5) gState = kDone;
            break;
        }
        LoadRecord();
        gAt = 0;
        gState = kNext;
        break;
    case kNext:
        if (gAt < gCount) { Look(); break; }
        gIconsRead = true;
        if (gNewDisk) AppleTalkOff();    /* no harm if it fails: Mac OS starts slower, as before */
        SaveRecord();
        if (gProg) DisposePtr((Ptr)gProg);
        gProg = NULL;
        gState = kDone;
        if (gChanged || gAdded)
            notify(gRestart ? "EncoreOS\325s programs on this disk have been brought up to date with this version of "
                              "EncoreOS. Restart Mac OS to use the new ones."
                            : "EncoreOS\325s programs on this disk have been brought up to date with this version of EncoreOS.");
        break;
    case kCompare:
        Compare();
        break;
    case kCopy:
        Copy(b);
        break;
    case kDone:
        break;
    }
    return gState == kNext || gState == kCompare || gState == kCopy;
}
