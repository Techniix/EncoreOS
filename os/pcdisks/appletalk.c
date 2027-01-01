/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AppleTalk off on a newly installed Mac OS.
 *
 * Mac OS 9 comes with AppleTalk active. At every start it then looks for an
 * address (ten probes, 0.2 s apart), for a router (six requests, 0.5 s
 * apart) and registers its name (four rounds, 0.8 s apart), and the whole
 * start waits for it. EncoreOS's network carries TCP/IP only, so nobody can
 * ever answer: 10 of the 29 seconds to the desktop were spent on that.
 * File servers, printers and the PC's disks work over TCP/IP. Programs that
 * do need AppleTalk ask for it: File Sharing offers to turn it on, and the
 * Chooser and the AppleTalk control panel have the switch.
 *
 * Only called on a disk EncoreOS has not been on before, so a choice made by
 * the person is never undone (programs.c).
 *
 * Through Network Setup, Mac OS 8.5's documented configuration database
 * (library CfgOpenTpt; NetworkSetup.h in Apple's Universal Interfaces). Retro68 has no interfaces for it: what is used is
 * declared here from the documentation, and looked up when needed, so that
 * EncoreOS Disks also runs where the library is missing.
 */
#include "appletalk.h"

#include "../wifi/core/wifimac.h"
#include <string.h>

typedef struct OpaqueDb *DbRef;
typedef struct { UInt32 area, reserved; Str255 id; } EntityRef;
typedef struct { OSType cls, type; Str255 name; FSSpec file; SInt16 resID; } EntityInfo;

enum {
    kClassConnection = 'otnc', kTypeAppleTalk = 'atlk', kPrefGeneral = 'atpf',
    kMaxConnections = 8, kMaxPref = 1024,
    /* the 'atpf' preference: a header, then a part for each protocol, each
       starting with version and size; AARP's comes first, then DDP's, which
       has the switch after version, size and a long */
    kHeader = 44, kLoadType = 8, kInactive = 0
};

static OSErr Find(CFragConnection *conn, const unsigned char *name, void *fn)
{
    SymClass cls;
    return FindSymbol(conn, name, (Ptr *)fn, &cls);
}

static unsigned Be16(const unsigned char *p) { return p[0] << 8 | p[1]; }

/* where the switch is in the preference, or 0 if it does not look as documented */
static long SwitchAt(const unsigned char *p, ByteCount n)
{
    long ddp;
    if (n < kHeader + 4 || Be16(p) != 0 || Be16(p + kHeader) != 1) return 0;
    ddp = kHeader + (long)Be16(p + kHeader + 2);
    if (ddp + kLoadType >= (long)n || Be16(p + ddp) != 1) return 0;
    return ddp + kLoadType;
}

OSStatus AppleTalkOff(void)
{
    static EntityRef refs[kMaxConnections];          /* 2 KB each way: not on the stack */
    static EntityInfo infos[kMaxConnections];
    static unsigned char pref[kMaxPref];
    OSStatus (*openDb)(DbRef *), (*closeDb)(DbRef *);
    OSStatus (*currentArea)(DbRef, UInt32 *);
    OSStatus (*begin)(DbRef, UInt32, UInt32 *), (*commit)(DbRef, UInt32, UInt32), (*abandon)(DbRef, UInt32);
    OSStatus (*list)(DbRef, UInt32, OSType, OSType, ItemCount *, EntityRef *, EntityInfo *);
    OSStatus (*openPrefs)(DbRef, const EntityRef *, Boolean, void **), (*closePrefs)(void *);
    OSStatus (*prefSize)(void *, OSType, ByteCount *);
    OSStatus (*getPref)(void *, OSType, void *, ByteCount), (*setPref)(void *, OSType, const void *, ByteCount);
    CFragConnection *conn;
    Ptr mainAddr;
    Str255 msg;
    DbRef db = NULL;
    UInt32 area = 0, draft = 0;
    ItemCount n = kMaxConnections, i;
    Boolean changed = false;
    OSStatus e;

    e = GetSharedLibrary("\pCfgOpenTpt", kPowerPCArch, kReferenceCFrag, &conn, &mainAddr, msg);
    if (e != noErr) return e;
    if ((e = Find(conn, "\pOTCfgOpenDatabase", &openDb)) != noErr ||
        (e = Find(conn, "\pOTCfgCloseDatabase", &closeDb)) != noErr ||
        (e = Find(conn, "\pOTCfgGetCurrentArea", &currentArea)) != noErr ||
        (e = Find(conn, "\pOTCfgBeginAreaModifications", &begin)) != noErr ||
        (e = Find(conn, "\pOTCfgCommitAreaModifications", &commit)) != noErr ||
        (e = Find(conn, "\pOTCfgAbortAreaModifications", &abandon)) != noErr ||
        (e = Find(conn, "\pOTCfgGetEntitiesList", &list)) != noErr ||
        (e = Find(conn, "\pOTCfgOpenPrefs", &openPrefs)) != noErr ||
        (e = Find(conn, "\pOTCfgClosePrefs", &closePrefs)) != noErr ||
        (e = Find(conn, "\pOTCfgGetPrefsSize", &prefSize)) != noErr ||
        (e = Find(conn, "\pOTCfgGetPrefs", &getPref)) != noErr ||
        (e = Find(conn, "\pOTCfgSetPrefs", &setPref)) != noErr) return e;

    if ((e = openDb(&db)) != noErr) return e;
    if ((e = currentArea(db, &area)) == noErr && (e = begin(db, area, &draft)) == noErr) {
        e = list(db, draft, kClassConnection, kTypeAppleTalk, &n, refs, infos);
        for (i = 0; e == noErr && i < n && i < kMaxConnections; i++) {
            void *p = NULL;
            ByteCount size = 0;
            long at;
            if ((e = openPrefs(db, &refs[i], true, &p)) != noErr) break;
            e = prefSize(p, kPrefGeneral, &size);
            if (e == noErr && size <= sizeof pref && (e = getPref(p, kPrefGeneral, pref, size)) == noErr &&
                    (at = SwitchAt(pref, size)) != 0 && pref[at] != kInactive) {
                pref[at] = kInactive;
                e = setPref(p, kPrefGeneral, pref, size);
                if (e == noErr) changed = true;
            }
            closePrefs(p);
        }
        if (e == noErr && changed) e = commit(db, area, draft);
        else abandon(db, area);
    }
    closeDb(&db);
    return e;
}
