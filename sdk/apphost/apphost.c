/*
 * The EncoreOS app host (docs/design/native-apps.md): the PowerPC program
 * at the heart of every native application file. It is the Mac process
 * the person sees (Application menu, heap, resources, events); the
 * application's own code is the x86-64 program in resource 'ELF ' 128,
 * which it starts on the PC through macrt's encore.app module and then
 * serves: each Toolbox call the program makes arrives as a record, is
 * made here for real, and its result goes back.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "apphost.h"
#include "encore_hcall.h"
#include "../generated/callbacks.h"

#include <stdio.h>

/* Virtual memory (documented Memory Manager calls; not in Retro68's
   interfaces) */
extern pascal OSErr HoldMemory(void *address, unsigned long count);
extern pascal OSErr UnholdMemory(void *address, unsigned long count);

enum {
    kHeader = 12, kCalls = 1, kCallsReply = 2, kResult = 3, kCallback = 4, kCallbackResult = 5,
    kHello = 6, kABI = 1
};

static long gStart, gRecv, gSend;
static uint8_t *gIn, *gOut;
static uint32_t gInCap = 160 * 1024;     /* frames are at most 128 KB (libencore) */
static const uint32_t gOutCap = 160 * 1024;
static uint32_t gSeq;

/*
 * A call that hands the PC a buffer. The PC's side finds Mac memory through
 * the processor's page table, where a page no program has touched yet (or
 * whose entry was thrown out) is missing; the call then fails with -3 and
 * has done nothing. Looking at every page once puts the entries there.
 */
static int32_t CallWith(long service, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *buffer,
                        unsigned long size, uint32_t *r0, uint32_t *r1)
{
    int32_t st = 0;
    int n;
    for (n = 0; n < 4; n++) {
        const volatile uint8_t *p = (const volatile uint8_t *)buffer;
        unsigned long k;
        st = EncoreHCall((uint32_t)service, a0, a1, a2, a3, r0, r1);
        if (st != -3 || !size)
            break;
        for (k = 0; k < size; k += 4096)
            (void)p[k];
        (void)p[size - 1];
    }
    return st;
}

/*
 * Callbacks nest: while the program's callback runs, the Toolbox call that
 * caused it (ModalDialog, say) is still in progress here, with its record
 * and its result in gIn and gOut. So each level of callback gets its own
 * pair of buffers, made the first time that depth is reached and kept.
 */
enum { kMaxDepth = 4 };
static struct { uint8_t *in, *out; uint32_t inCap; } gLevel[kMaxDepth + 1];
static int gDepth;

/* Appearance Manager (Mac OS 8+, documented; not in Retro68's interfaces) */
extern pascal OSErr StandardAlert(short alertType, ConstStr255Param error, ConstStr255Param explanation,
                                  const void *param, short *outItemHit);

static long gClose;
static uint32_t gChannel;

/* ending the application: its program ends with it (macrt frees the
   channel and stops the process), whichever way the app host goes */
static void CloseProgram(void)
{
    if (gChannel && gClose > 0) {
        EncoreHCall((uint32_t)gClose, gChannel, 0, 0, 0, NULL, NULL);
        gChannel = 0;
    }
}

static void Fail(const char *msg)
{
    Str255 s;
    short hit;
    size_t n = strlen(msg);
    if (n > 255) n = 255;
    s[0] = (unsigned char)n;
    memcpy(s + 1, msg, n);
    StandardAlert(0 /* stop */, s, NULL, NULL, &hit);
    CloseProgram();
    ExitToShell();
}

/* --- Apple events (the program asks with EncoreQuitRequested) --- */

Boolean gQuitRequested;

short gStartupKind;              /* EncoreStartupKind: 0, 1 open, 2 documents */

static pascal OSErr OnOpenApp(const AppleEvent *e, AppleEvent *r, long ref)
{
    (void)e; (void)r; (void)ref;
    if (!gStartupKind)
        gStartupKind = 1;
    return noErr;
}

static pascal OSErr OnQuit(const AppleEvent *e, AppleEvent *r, long ref)
{
    (void)e; (void)r; (void)ref;
    gQuitRequested = true;
    return noErr;
}

/*
 * Open and print documents: the files wait here until the program takes
 * them with EncoreNextDocument (pseudo.c), one at a time, after its
 * WaitNextEvent returned the kHighLevelEvent.
 */
enum { kMaxDocs = 64 };
static struct { FSSpec spec; Boolean print; } gDocs[kMaxDocs];
static short gDocCount;

static pascal OSErr OnDocs(const AppleEvent *e, AppleEvent *r, long ref)
{
    AEDescList list;
    long count, i;
    (void)r;
    if (AEGetParamDesc((AppleEvent *)e, keyDirectObject, typeAEList, &list) != noErr)
        return errAEEventNotHandled;
    if (AECountItems(&list, &count) == noErr)
        for (i = 1; i <= count && gDocCount < kMaxDocs; i++) {
            AEKeyword kw;
            DescType type;
            Size size;
            if (AEGetNthPtr(&list, i, typeFSS, &kw, &type, &gDocs[gDocCount].spec,
                            sizeof(FSSpec), &size) == noErr) {
                gDocs[gDocCount].print = ref != 0;
                gDocCount++;
                if (!gStartupKind)
                    gStartupKind = 2;
            }
        }
    AEDisposeDesc(&list);
    return noErr;
}

Boolean ah_next_document(FSSpec *spec, Boolean *print)
{
    if (gDocCount == 0)
        return false;
    *spec = gDocs[0].spec;
    *print = gDocs[0].print;
    gDocCount--;
    memmove(&gDocs[0], &gDocs[1], gDocCount * sizeof gDocs[0]);
    return true;
}

/* --- the default menu bar (until the program makes its own) --- */

enum { kAppleID = 32000, kFileID = 32001 };
static MenuHandle gAppleMenu, gFileMenu;
static Boolean gDefaultMenus;
static char gName[32];

static void InstallDefaultMenus(void)
{
    Str255 s;
    size_t n = strlen(gName);
    gAppleMenu = NewMenu(kAppleID, "\p\024");
    s[0] = (unsigned char)(6 + n + 3);
    memcpy(s + 1, "About ", 6);
    memcpy(s + 7, gName, n);
    memcpy(s + 7 + n, "...", 3);
    AppendMenu(gAppleMenu, "\pAbout");
    SetMenuItemText(gAppleMenu, 1, s);
    AppendMenu(gAppleMenu, "\p(-");
    AppendResMenu(gAppleMenu, 'DRVR');
    gFileMenu = NewMenu(kFileID, "\pFile");
    AppendMenu(gFileMenu, "\pQuit/Q");
    InsertMenu(gAppleMenu, 0);
    InsertMenu(gFileMenu, 0);
    DrawMenuBar();
    gDefaultMenus = true;
}

static void RemoveDefaultMenus(void)
{
    DeleteMenu(kAppleID);
    DeleteMenu(kFileID);
    DisposeMenu(gAppleMenu);
    DisposeMenu(gFileMenu);
    gDefaultMenus = false;
    InvalMenuBar();
}

static void QuitNow(void);

/* a choice from the default menus; true if the event is used up */
static Boolean DefaultMenuChoice(long choice)
{
    short menu = (short)(choice >> 16), item = (short)choice;
    if (menu == kAppleID) {
        if (item == 1) {
            Str255 t, x;
            short hit;
            size_t n = strlen(gName);
            t[0] = (unsigned char)n;
            memcpy(t + 1, gName, n);
            memcpy(x + 1, "An EncoreOS native application: its program runs on the PC's processor.", 72);
            x[0] = 72;
            StandardAlert(1 /* note */, t, x, NULL, &hit);
        } else {
            Str255 da;
            GetMenuItemText(gAppleMenu, item, da);
            OpenDeskAcc(da);
        }
    } else if (menu == kFileID) {
        QuitNow();
    }
    HiliteMenu(0);
    return menu == kAppleID || menu == kFileID;
}

void ah_event_hook(EventRecord *ev)
{
    if (ev->what == kHighLevelEvent)
        AEProcessAppleEvent(ev);
    if (!gDefaultMenus)
        return;
    /* the program has no menus of its own: the app host's take menu
       clicks and Command keys, and the program sees a null event */
    if (ev->what == mouseDown) {
        WindowPtr w;
        if (FindWindow(ev->where, &w) == inMenuBar && DefaultMenuChoice(MenuSelect(ev->where)))
            ev->what = nullEvent;
        else if (FindWindow(ev->where, &w) == inMenuBar)
            ev->what = nullEvent;
    } else if (ev->what == keyDown && (ev->modifiers & cmdKey)) {
        if (DefaultMenuChoice(MenuKey((char)(ev->message & charCodeMask))))
            ev->what = nullEvent;
    }
}

static void Put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static uint32_t Get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

static void SendFrame(int kind, uint32_t len)
{
    gOut[0] = 'E';
    gOut[1] = 'N';
    gOut[2] = (uint8_t)kind;
    gOut[3] = kABI;
    Put32(gOut + 4, ++gSeq);
    Put32(gOut + 8, len);
    if (CallWith(gSend, gChannel, (uint32_t)gOut, kHeader + len, 0, gOut, kHeader + len, NULL, NULL) == -4) {
        CloseProgram();
        ExitToShell();
    }
}

/* Run every record of a CALLS frame; answer the last one if asked. */
static void Serve(uint32_t len, int reply)
{
    const uint8_t *p = gIn + kHeader, *end = gIn + kHeader + len;
    while (p + 8 <= end) {
        uint32_t fn = Get32(p), alen = Get32(p + 4);
        AHIn in;
        AHOut out;
        int st;
        const uint8_t *next = p + 8 + alen;
        if (next > end) break;
        in.p = p + 8;
        in.end = next;
        in.bad = 0;
        out.p = gOut + kHeader + 4;
        out.end = gOut + gOutCap;
        out.bad = 0;
        if (gDefaultMenus && ah_changes_menu_bar(fn))
            RemoveDefaultMenus();
        st = fn < 256 ? ah_dispatch_pseudo(fn, &in, &out) : ah_dispatch_generated(fn, &in, &out);
        if (next == end && reply) {
            if (out.bad) st = -2;
            Put32(gOut + kHeader, (uint32_t)st);
            SendFrame(kResult, st ? 4 : (uint32_t)(out.p - (gOut + kHeader)));
        }
        p = next;
    }
}

/*
 * Take frames from the program and serve them. At the top level this runs
 * until the program ends; inside a callback (forCallback) it returns the
 * body length of the CALLBACK_RESULT that ends the callback.
 */
static uint32_t Pump(int forCallback)
{
    uint32_t res0, res1;
    int32_t st;
    int idle = 0, spin = 0;
    EventRecord ev;

    for (;;) {
        st = CallWith(gRecv, gChannel, (uint32_t)gIn, gInCap, 0, gIn, gInCap, &res0, &res1);
        if (st == -4) {                     /* the program ended */
            if (!forCallback)
                return 0;
            /* in the middle of a Toolbox call that needs it: nothing sane
               is left to return to that call */
            CloseProgram();
            ExitToShell();
        }
        if (st == -5) {                     /* a frame larger than the buffer */
            uint8_t *bigger = (uint8_t *)NewPtr(res1 + 1024);
            if (!bigger)
                Fail("There is not enough memory for this application. Give it more in Get Info.");
            DisposePtr((Ptr)gIn);
            gIn = bigger;
            gInCap = res1 + 1024;
            HoldMemory(gIn, gInCap);
            continue;
        }
        if (st)
            Fail("The connection to this application's program failed.");
        if (res0 == 0) {
            /*
             * Nothing from the program yet. Right after a call it is usually
             * about to send the next one, so look again a few hundred times
             * (each look is a hypercall, about a microsecond) before giving
             * time to other programs; those yields take no event (mask 0),
             * quickly at first, then a tick at a time while the program
             * computes for longer. Inside a callback the Toolbox is in the
             * middle of a call, so no time is given away there.
             */
            if (forCallback || spin++ < 400)
                continue;
            spin = 0;
            WaitNextEvent(0, &ev, idle > 200 ? 1 : 0, NULL);
            idle++;
            continue;
        }
        spin = 0;
        idle = 0;
        /* a frame must hold what its header says: never serve old bytes */
        if (res0 < kHeader || gIn[0] != 'E' || gIn[1] != 'N' || Get32(gIn + 8) > res0 - kHeader)
            continue;
        switch (gIn[2]) {
        case kHello:
            /* the program's highest call number: an app host built with an
               older SDK than the program cannot make the newer calls */
            if (Get32(gIn + 8) >= 8 && Get32(gIn + kHeader + 4) > ENCORE_CALL_MAX)
                Fail("This application's parts come from different versions of the EncoreOS SDK. "
                     "Rebuild it with one SDK.");
            Put32(gOut + kHeader, kABI);
            Put32(gOut + kHeader + 4, ENCORE_CALL_MAX);
            SendFrame(kHello, 8);
            break;
        case kCalls:
        case kCallsReply:
            Serve(Get32(gIn + 8), gIn[2] == kCallsReply);
            break;
        case kCallbackResult:
            if (forCallback)
                return Get32(gIn + 8);
            break;
        }
    }
}

/* --- callbacks (the generated trampolines in dispatch.c call these) --- */

void ah_cb_begin(AHOut *o, uint32_t type, uint32_t id)
{
    if (gDepth >= kMaxDepth)
        Fail("This application's callbacks are nested too deeply.");
    gLevel[gDepth].in = gIn;
    gLevel[gDepth].out = gOut;
    gLevel[gDepth].inCap = gInCap;
    gDepth++;
    if (!gLevel[gDepth].in) {
        gLevel[gDepth].in = (uint8_t *)NewPtr(gOutCap);
        gLevel[gDepth].out = (uint8_t *)NewPtr(gOutCap);
        gLevel[gDepth].inCap = gOutCap;
        if (!gLevel[gDepth].in || !gLevel[gDepth].out)
            Fail("There is not enough memory for this application. Give it more in Get Info.");
        HoldMemory(gLevel[gDepth].in, gOutCap);
        HoldMemory(gLevel[gDepth].out, gOutCap);
    }
    gIn = gLevel[gDepth].in;
    gOut = gLevel[gDepth].out;
    gInCap = gLevel[gDepth].inCap;
    o->p = gOut + kHeader;
    o->end = gOut + gOutCap;
    o->bad = 0;
    ah_put32(o, type);
    ah_put32(o, id);
}

void ah_cb_call(AHOut *o, AHIn *r)
{
    uint32_t len;
    if (o->bad)
        Fail("A callback's arguments did not fit.");
    SendFrame(kCallback, (uint32_t)(o->p - (gOut + kHeader)));
    len = Pump(1);
    if (len < 4 || (int32_t)Get32(gIn + kHeader) != 0)
        Fail("This application's program could not run one of its callbacks.");
    r->p = gIn + kHeader + 4;
    r->end = gIn + kHeader + len;
    r->bad = 0;
}

void ah_cb_end(void)
{
    /* a level's input buffer may have grown: keep the bigger one */
    gLevel[gDepth].in = gIn;
    gLevel[gDepth].inCap = gInCap;
    gDepth--;
    gIn = gLevel[gDepth].in;
    gOut = gLevel[gDepth].out;
    gInCap = gLevel[gDepth].inCap;
}

void ah_cb_full(const char *type)
{
    (void)type;
    Fail("This application uses more different callbacks than EncoreOS supports.");
}

/* File > Quit with the program's own menus absent: end the program the
   way the Finder's Quit would end a classic application */
static void QuitNow(void)
{
    gQuitRequested = true;
    CloseProgram();
    ExitToShell();
}

static void ProgramName(char *name, size_t cap)
{
    ProcessSerialNumber psn = { 0, kCurrentProcess };
    ProcessInfoRec info;
    Str31 pname;
    memset(&info, 0, sizeof info);
    info.processInfoLength = sizeof info;
    info.processName = pname;
    name[0] = 0;
    if (GetProcessInformation(&psn, &info) == noErr) {
        size_t n = pname[0] < cap - 1 ? pname[0] : cap - 1;
        memcpy(name, pname + 1, n);
        name[n] = 0;
    }
}

/*
 * The program, whole, in temporary memory: it is needed only until it has
 * been handed to the PC, and it can be larger than this application's own
 * partition (which is for windows and the like). The partition is the
 * second choice. NULL: the resource is missing, or *room is 0.
 */
static Handle LoadProgram(Boolean *room)
{
    Handle res, h;
    long size;
    OSErr e;
    *room = true;
    SetResLoad(false);
    res = Get1Resource('ELF ', 128);
    SetResLoad(true);
    if (!res)
        return NULL;
    size = GetResourceSizeOnDisk(res);
    h = TempNewHandle(size, &e);
    if (!h || e != noErr)
        h = NewHandle(size);
    if (!h) {
        *room = false;
        return NULL;
    }
    HLock(h);
    ReadPartialResource(res, 0, *h, size);
    e = ResError();
    ReleaseResource(res);
    if (e != noErr) {
        DisposeHandle(h);
        return NULL;
    }
    return h;
}

int main(void)
{
    Handle elf;
    char name[32];
    uint32_t res0, res1;
    int32_t st;
    Boolean room;

    MaxApplZone();
    MoreMasters();
    MoreMasters();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    FlushEvents(everyEvent, 0);
    AEInstallEventHandler(kCoreEventClass, kAEOpenApplication, NewAEEventHandlerUPP(OnOpenApp), 0, false);
    AEInstallEventHandler(kCoreEventClass, 'rapp' /* reopen */, NewAEEventHandlerUPP(OnOpenApp), 0, false);
    AEInstallEventHandler(kCoreEventClass, kAEOpenDocuments, NewAEEventHandlerUPP(OnDocs), 0, false);
    AEInstallEventHandler(kCoreEventClass, kAEPrintDocuments, NewAEEventHandlerUPP(OnDocs), 1, false);
    AEInstallEventHandler(kCoreEventClass, kAEQuitApplication, NewAEEventHandlerUPP(OnQuit), 0, false);

    if (!EncoreHCallAvailable() || (gStart = EncoreHCallLookup("app.start")) < 0 ||
        (gRecv = EncoreHCallLookup("app.recv")) < 0 || (gSend = EncoreHCallLookup("app.send")) < 0 ||
        (gClose = EncoreHCallLookup("app.close")) < 0)
        Fail("This application runs only on EncoreOS: its program is for the PC's processor.");
    elf = LoadProgram(&room);
    if (!elf && !room)
        Fail("There is not enough memory to open this application.");
    if (!elf)
        Fail("This application is damaged: its program (resource 'ELF ' 128) is missing.");
    HoldMemory(*elf, (unsigned long)GetHandleSize(elf));
    gIn = (uint8_t *)NewPtr(gInCap);
    gOut = (uint8_t *)NewPtr(gOutCap);
    if (!gIn || !gOut)
        Fail("There is not enough memory to open this application.");
    HoldMemory(gIn, gInCap);
    HoldMemory(gOut, gOutCap);
    ProgramName(name, sizeof name);
    memcpy(gName, name, sizeof gName);
    InstallDefaultMenus();
    st = CallWith(gStart, (uint32_t)*elf, (uint32_t)GetHandleSize(elf), (uint32_t)name, (uint32_t)strlen(name), *elf,
                  (unsigned long)GetHandleSize(elf), &res0, &res1);
    if (st)
        Fail("EncoreOS could not start this application's program.");
    gChannel = res0;
    /* the program is running on the PC now; its copy here is not needed */
    UnholdMemory(*elf, (unsigned long)GetHandleSize(elf));
    DisposeHandle(elf);

    Pump(0);
    CloseProgram();
    return 0;
}
