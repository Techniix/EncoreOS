/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The PC's printer on Mac OS's desktop, without anyone typing an address.
 *
 * Apple's LaserWriter 8 prints on an "LPR" printer at 10.0.2.2, the PC
 * (host/encored/src/lpd.rs, which hands jobs to CUPS). Its desktop printer
 * is what Desktop Printer Utility makes: a folder on the desktop with
 *
 *   Configuration            'dtpc'/'dcdc', invisible; resources only: the
 *                            driver's name ('cnfg'), the printer's address
 *                            ('PAPA', a name with tags behind it), its names
 *                            again ('STR#'), icons
 *   Desktop Printer Spooler  a copy of the one in the Extensions folder
 *   Icon\r                   the folder's icon
 *
 * found by looking at one made on Mac OS 9.2.2. The icon here is EncoreOS's
 * own (os/icons/make_icons.py).
 *
 * It is made once for a printer, and only while there is no desktop printer
 * at all: whoever set printers up keeps theirs, and a printer thrown away
 * does not come back. The name of the last one made is in "EncoreOS
 * Desktop Printer" (Preferences). The Finder takes notice at once; printing
 * works from the next start on.
 */
#include <Multiverse.h>
#include <stdio.h>
#include <string.h>

#include "../installer/appearance_compat.h"
#include "printer.h"

enum { kIconRes = 300, kMaxName = 31 };
#define kInvisible 0x4000
#define kCustomIcon 0x0400
#define kInited 0x0100

static Boolean HasPrinter(short vref, long desk)
{
    CInfoPBRec pb;
    Str63 name;
    short i;
    for (i = 1; ; i++) {
        memset(&pb, 0, sizeof pb);
        pb.dirInfo.ioVRefNum = vref;
        pb.dirInfo.ioDrDirID = desk;
        pb.dirInfo.ioNamePtr = name;
        pb.dirInfo.ioFDirIndex = i;
        if (PBGetCatInfoSync(&pb) != noErr) return false;
        if (pb.dirInfo.ioFlAttrib & 0x10) {
            FSSpec conf;
            FInfo fi;
            if (FSMakeFSSpec(vref, pb.dirInfo.ioDrDirID, "\pConfiguration", &conf) == noErr &&
                FSpGetFInfo(&conf, &fi) == noErr && fi.fdType == 'dtpc')
                return true;
        }
    }
}

static OSErr CopyFork(FSSpec *from, FSSpec *to, Boolean res)
{
    static char piece[8192];
    short in, out;
    OSErr e = res ? FSpOpenRF(from, fsRdPerm, &in) : FSpOpenDF(from, fsRdPerm, &in);
    if (e != noErr) return e;
    e = res ? FSpOpenRF(to, fsRdWrPerm, &out) : FSpOpenDF(to, fsRdWrPerm, &out);
    if (e == noErr) {
        for (;;) {
            long n = sizeof piece;
            OSErr r = FSRead(in, &n, piece);
            if (n && (e = FSWrite(out, &n, piece)) != noErr) break;
            if (r != noErr) { if (r != eofErr) e = r; break; }
        }
        FSClose(out);
    }
    FSClose(in);
    return e;
}

static OSErr Hide(FSSpec *f)
{
    FInfo fi;
    OSErr e = FSpGetFInfo(f, &fi);
    if (e != noErr) return e;
    fi.fdFlags |= kInvisible;
    return FSpSetFInfo(f, &fi);
}

/* Puts a resource into the file open now. */
static void Put(OSType type, short id, const void *p, long n)
{
    Handle h;
    if (PtrToHand((Ptr)p, &h, n) == noErr) AddResource(h, type, id, "\p");
}

static void PutIcons(short app, short file, const short *ids, short count)
{
    static const OSType types[6] = { 'ICN#', 'icl4', 'icl8', 'ics#', 'ics4', 'ics8' };
    short i, k;
    for (i = 0; i < 6; i++) {
        Handle h;
        UseResFile(app);
        h = Get1Resource(types[i], kIconRes);
        UseResFile(file);
        if (!h) continue;
        HLock(h);
        for (k = 0; k < count; k++) Put(types[i], ids[k], *h, GetHandleSize(h));
        HUnlock(h);
    }
}

static unsigned char *Tag(unsigned char *p, const char *tag, const unsigned char *s, short n)
{
    memcpy(p, tag, 4);
    p[4] = 0;
    p[5] = (unsigned char)n;
    memcpy(p + 6, s, n);
    return p + 6 + n + (n & 1);
}

/* Chooses it, as the Chooser does, on a Mac where no printer ever was: the
 * driver's name and an alias to it in the System file ('STR ' and 'alis'
 * -8192), the printer's address in the driver ('PAPA' -8192). */
static void Choose(FSSpec *driver, const void *papa)
{
    short was = CurResFile(), ref;
    AliasHandle alias = NULL;
    Handle h;
    char str[32];

    UseResFile(0);                                  /* the System file */
    SetResLoad(false);
    h = Get1Resource('STR ', -8192);
    SetResLoad(true);
    if (h || (ref = FSpOpenResFile(driver, fsRdWrPerm)) == -1) { UseResFile(was); return; }
    h = Get1Resource('PAPA', -8192);
    if (h && GetHandleSize(h) == 1024) {
        memcpy(*h, papa, 1024);
        ChangedResource(h);
        CloseResFile(ref);
        UseResFile(0);
        memset(str, 0, sizeof str);
        memcpy(str, driver->name, driver->name[0] + 1);
        Put('STR ', -8192, str, sizeof str);
        if (NewAlias(NULL, driver, &alias) == noErr && alias) AddResource((Handle)alias, 'alis', -8192, "\p");
        UpdateResFile(0);
    } else {
        CloseResFile(ref);
    }
    UseResFile(was);
}

/* name: as shown; queue: what CUPS calls it */
static OSErr MakePrinter(short vref, long desk, ConstStr255Param name, ConstStr255Param queue)
{
    static const unsigned char kDriver[] = "\pLaserWriter 8", kLPR[] = "\p=LPR", kKind[] = "\pLaserWriter";
    static const short kInConf[2] = { 8192, -28672 }, kInFolder[1] = { -16455 };
    static const unsigned char kSize[10] = { 0x5C, 0xC0, 0, 5, 0x78, 0, 0, 3, 0xE8, 0 };
    static unsigned char papa[1024];
    unsigned char b[128], *p;
    FSSpec folder, conf, icon, spool, from, driver;
    CInfoPBRec pb;
    short evref, app = CurResFile(), ref;
    long edir, id;
    OSErr e;

    if ((e = FindFolder(kOnSystemDisk, kExtensionFolderType, false, &evref, &edir)) != noErr ||
        (e = FSMakeFSSpec(evref, edir, "\pDesktop Printer Spooler", &from)) != noErr)
        return e;                                   /* Apple's desktop printing is not here */
    if (FSMakeFSSpec(evref, edir, "\pLaserWriter 8", &driver) != noErr) return fnfErr;
    if ((e = FSMakeFSSpec(vref, desk, name, &folder)) != fnfErr) return e == noErr ? dupFNErr : e;
    if ((e = FSpDirCreate(&folder, smSystemScript, &id)) != noErr) return e;

    FSMakeFSSpec(vref, id, "\pConfiguration", &conf);
    FSpCreateResFile(&conf, 'dcdc', 'dtpc', smSystemScript);
    if ((ref = FSpOpenResFile(&conf, fsRdWrPerm)) == -1) return ResError();
    /* the address: the printer's name, kind and "=LPR" one after the other,
       and from byte 104 the queue, the PC and the protocol */
    memset(papa, 0, sizeof papa);
    p = papa;
    memcpy(p, name, name[0] + 1); p += name[0] + 1;
    memcpy(p, kKind, kKind[0] + 1); p += kKind[0] + 1;
    memcpy(p, kLPR, kLPR[0] + 1);
    memcpy(papa + 104, "TAGS\0\2\0\4", 8);
    p = Tag(papa + 112, "Q   ", queue + 1, queue[0]);
    p = Tag(p, "TCP ", (const unsigned char *)"10.0.2.2", 8);
    Tag(p, "TYPE", kLPR + 1, 4);
    Put('PAPA', -8192, papa, sizeof papa);
    Put('PORT', 128, "\377", 1);
    Put('SIZE', -1, kSize, sizeof kSize);
    b[0] = 0; b[1] = 3;
    p = b + 2;
    memcpy(p, kLPR, kLPR[0] + 1); p += kLPR[0] + 1;
    memcpy(p, name, name[0] + 1); p += name[0] + 1;
    memcpy(p, kKind, kKind[0] + 1); p += kKind[0] + 1;
    Put('STR#', 128, b, p - b);
    memset(b, 0, 40);
    memcpy(b, "nlprNLPR", 8);
    memcpy(b + 8, kDriver, kDriver[0] + 1);
    Put('cnfg', 1, b, 40);
    Put('stop', 0, "\0\1", 2);
    PutIcons(app, ref, kInConf, 2);
    CloseResFile(ref);
    UseResFile(app);
    Hide(&conf);

    FSMakeFSSpec(vref, id, "\pDesktop Printer Spooler", &spool);
    if ((e = FSpCreate(&spool, 'dtps', 'appe', smSystemScript)) == noErr &&
        (e = CopyFork(&from, &spool, false)) == noErr) e = CopyFork(&from, &spool, true);
    if (e != noErr) return e;
    Hide(&spool);

    FSMakeFSSpec(vref, id, "\pIcon\r", &icon);
    FSpCreateResFile(&icon, 'MACS', 'icon', smSystemScript);
    if ((ref = FSpOpenResFile(&icon, fsRdWrPerm)) != -1) {
        PutIcons(app, ref, kInFolder, 1);
        CloseResFile(ref);
        UseResFile(app);
        Hide(&icon);
    }
    memset(&pb, 0, sizeof pb);
    pb.dirInfo.ioVRefNum = vref;
    pb.dirInfo.ioDrDirID = id;
    pb.dirInfo.ioFDirIndex = -1;
    pb.dirInfo.ioNamePtr = folder.name;
    if ((e = PBGetCatInfoSync(&pb)) == noErr) {
        pb.dirInfo.ioDrUsrWds.frFlags = (pb.dirInfo.ioDrUsrWds.frFlags | kCustomIcon) & ~kInited;
        /* DXInfo.frXFlags: kExtendedFlagHasRoutingInfo. This is what makes
           the Finder take the folder for a printer */
        ((unsigned char *)&pb.dirInfo.ioDrFndrInfo)[9] |= 0x04;
        pb.dirInfo.ioDrDirID = desk;
        pb.dirInfo.ioFDirIndex = 0;
        e = PBSetCatInfoSync(&pb);
    }
    if (e == noErr) Choose(&driver, papa);
    FlushVol(NULL, vref);
    return e;
}

void DesktopPrinter(wm_bridge *bridge, void (*notify)(const char *))
{
    static Boolean done;
    char utf8[160] = "", mac[128];
    Str255 queue;
    Str63 name, last = "\p";
    short vref, pvref, ref, i;
    long desk, pdir, n;
    FSSpec mark;
    eb_conn *c;

    if (done || !(c = wm_conn(bridge))) return;
    if (FindFolder(kOnSystemDisk, kDesktopFolderType, false, &vref, &desk) != noErr) return;
    if (HasPrinter(vref, desk)) { done = true; return; }
    if (wm_done(bridge, eb_print_printer(c, utf8, sizeof utf8)) != EB_OK || !utf8[0]) return;
    wc_utf8_to_mac(utf8, mac, sizeof mac);
    n = (long)strlen(mac);
    queue[0] = (unsigned char)n;
    memcpy(queue + 1, mac, n);
    /* CUPS writes "HP_LaserJet_M404dn_4B2F" */
    if (n > kMaxName) n = kMaxName;
    for (i = 0; i < n; i++) name[i + 1] = mac[i] == ':' ? '-' : mac[i] == '_' ? ' ' : (unsigned char)mac[i];
    while (n > 0 && name[n] == ' ') n--;
    if (!n) return;
    name[0] = (unsigned char)n;

    if (FindFolder(kOnSystemDisk, kPreferencesFolderType, kCreateFolder, &pvref, &pdir) != noErr) return;
    if (FSMakeFSSpec(pvref, pdir, "\pEncoreOS Desktop Printer", &mark) == noErr &&
        FSpOpenDF(&mark, fsRdPerm, &ref) == noErr) {
        n = kMaxName;
        FSRead(ref, &n, last + 1);
        last[0] = (unsigned char)n;
        FSClose(ref);
    }
    done = true;                                    /* one try each time Mac OS starts */
    if (EqualString(name, last, false, true)) return;
    if (MakePrinter(vref, desk, name, queue) != noErr) return;
    FSpCreate(&mark, 'EnDk', 'pref', smSystemScript);
    if (FSpOpenDF(&mark, fsRdWrPerm, &ref) == noErr) {
        n = name[0];
        SetEOF(ref, 0);
        FSWrite(ref, &n, name + 1);
        FSClose(ref);
    }
    /* before that, LaserWriter 8 does not find a library of its own (error
       -2804, seen on 9.2.2) */
    snprintf(utf8, sizeof utf8, "The printer \322%.*s\323 is now on the desktop. "
             "Restart Mac OS before you print for the first time.", (int)name[0], (char *)name + 1);
    notify(utf8);
}
