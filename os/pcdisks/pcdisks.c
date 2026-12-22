/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Disks: the PC's own disks on the Mac OS desktop.
 *
 * A background-only program in the Extensions folder. Every few seconds
 * it asks EncoreOS which of the PC's disks it serves (disks.pc over the
 * Encore Bridge; the PC mounts them and serves them with netatalk, see
 * host/encored/src/pcdisks.rs) and keeps Mac OS in step:
 *
 *   - a disk the PC offers that is not on the desktop is mounted as an
 *     AppleShare volume from 10.0.2.2 (the PC, through macrt's network),
 *     as a guest, without any dialog;
 *   - a disk the user puts away (drags to the Trash) stays away until the
 *     PC stops offering it and offers it again (a stick pulled and put
 *     back), or until Mac OS restarts;
 *   - a disk the PC no longer offers (unplugged, or "Show the PC's disks"
 *     turned off) is taken off the desktop.
 *
 * Mounting waits until TCP/IP is up; failures are retried with a pause so
 * a missing network costs nothing.
 *
 * Once per Macintosh HD it puts an alias of the "EncoreOS" folder (EncoreOS's
 * own programs, at the top of the disk) in the Apple menu, so they stay one
 * menu away (MakeAppleMenuAlias). An alias the person throws away is not
 * made again. EncoreOS's programs that an older EncoreOS put in the Apple
 * menu or at the top of the disk are moved into that folder at every start
 * (TidyOldPrograms); where the folder already has a newer copy, the old one
 * goes to the Trash rather than being deleted.
 *
 * It also keeps Mac OS's clock and the PC's in step: the time every 20
 * seconds (FollowPCClock), and the time zone both ways (FollowZone):
 * Mac OS learns the PC's zone at start (WriteLocation: its city's place
 * and offset, so Date & Time shows it), and a city chosen in Date & Time
 * ("Set Time Zone...") becomes the PC's zone (system.set_location).
 *
 * And it acts on the PC's volume, mute and power keys (SpecialKeys), which
 * EncoreOS's keyboard driver shows in KeyMap only: the volume keys move
 * Mac OS's own output volume by a sixteenth, the power key opens "EncoreOS
 * Power Key", which asks whether to shut down.
 *
 * EncoreOS's own programs on this disk are kept up to date with the
 * system (programs.c).
 *
 * It carries out what is set in Apple's Energy Saver and Special > Sleep
 * (EnergySaver): the PC's sleep, a laptop panel's light.
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>

#include "../wifi/core/wifimac.h"
#include "core/afpmount.h"
#include "programs.h"
#include "../installer/appearance_compat.h"   /* Folder Manager constants */

pascal OSErr PBVolumeMount(ParmBlkPtr paramBlock);
/* Process Manager, not in Retro68's interfaces; from the documented API */
pascal OSErr GetFrontProcess(ProcessSerialNumber *psn);

#define kMax       16
#define kEvery     180          /* ticks between checks: 3 s */
#define kRetry     (20 * 60)    /* after a failed mount: 20 s */

typedef struct {
    Boolean used;
    char name[32];             /* Mac OS Roman */
    short vRefNum;             /* 0: not mounted by us */
    Boolean putAway;           /* the user took it off the desktop */
    Boolean seen;              /* offered in this round */
    Boolean removable;         /* a USB stick or card: put away = eject */
    unsigned long retryAt;
} Disk;

static wm_bridge gBridge;
static char gIhdState[24];      /* Infinite HD's last state, to notice changes */
static NMRec gNm;
static Str255 gNmText;
static Boolean gNmUp;
static uint8_t gBuf[8192];
static Disk gDisks[kMax];

static Disk *Find(const char *name)
{
    int i;
    for (i = 0; i < kMax; i++)
        if (gDisks[i].used && !strcmp(gDisks[i].name, name)) return &gDisks[i];
    return NULL;
}

static Boolean StillMounted(short vRefNum)
{
    HParamBlockRec pb;
    memset(&pb, 0, sizeof pb);
    pb.volumeParam.ioVRefNum = vRefNum;
    return PBHGetVInfoSync(&pb) == noErr;
}

static OSErr Mount(Disk *d)
{
    static const uint8_t ip[4] = { 10, 0, 2, 2 };
    uint8_t info[256];
    ParamBlockRec pb;
    OSErr err;
    if (!afp_mount_info(info, sizeof info, "EncoreOS PC", ip, 548, d->name)) return paramErr;
    memset(&pb, 0, sizeof pb);
    pb.ioParam.ioBuffer = (Ptr)info;
    err = PBVolumeMount(&pb);
    if (err == noErr) d->vRefNum = pb.ioParam.ioVRefNum;
    return err;
}

static void Offered(void *user, const char *line)
{
    char utf8[96], mac[64];
    const char *tab = strchr(line, '\t');
    size_t n;
    Disk *d;
    int i;
    (void)user;
    if (!tab) return;
    n = (size_t)(tab - line);
    if (n >= sizeof utf8) return;
    memcpy(utf8, line, n);
    utf8[n] = 0;
    wc_utf8_to_mac(utf8, mac, sizeof mac);
    if (!mac[0] || strlen(mac) > 27) return;
    if (!(d = Find(mac))) {
        for (i = 0; i < kMax && gDisks[i].used; i++)
            ;
        if (i == kMax) return;
        d = &gDisks[i];
        memset(d, 0, sizeof *d);
        d->used = true;
        strcpy(d->name, mac);
    }
    d->seen = true;
    {
        /* "name TAB read-only TAB removable" */
        const char *t2 = strchr(tab + 1, '\t');
        d->removable = t2 && t2[1] == '1';
    }
}

static void Notify(const char *msg);

static void EjectDisk(Disk *d)
{
    eb_conn *c;
    char disk[16], utf8[96], msg[160];
    wc_mac_to_utf8(d->name, strlen(d->name), utf8, sizeof utf8);
    if ((c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_disks_eject(c, utf8, disk, sizeof disk)) == EB_OK) {
        snprintf(msg, sizeof msg, "You can now remove the disk \322%s\323.", d->name);
        Notify(msg);
    }
}

static void Check(void)
{
    eb_conn *c;
    int i;
    if (!(c = wm_conn(&gBridge))) return;
    for (i = 0; i < kMax; i++) gDisks[i].seen = false;
    if (wm_done(&gBridge, eb_disks_pc(c, Offered, NULL)) != EB_OK) return;
    /* If every disk we had mounted went at once, the PC's file server
       restarted (Mac OS has already said so); that is not the user
       putting them away, so they are mounted again. */
    {
        int had = 0, gone = 0;
        for (i = 0; i < kMax; i++)
            if (gDisks[i].used && gDisks[i].vRefNum) {
                had++;
                if (!StillMounted(gDisks[i].vRefNum)) gone++;
            }
        if (had > 1 && gone == had)
            for (i = 0; i < kMax; i++)
                if (gDisks[i].used && gDisks[i].vRefNum) gDisks[i].vRefNum = 0;
    }
    for (i = 0; i < kMax; i++) {
        Disk *d = &gDisks[i];
        if (!d->used) continue;
        if (!d->seen) {
            /* gone from the PC: off the desktop too, and forgotten, so it
               comes back if it is offered again */
            if (d->vRefNum && StillMounted(d->vRefNum)) UnmountVol(NULL, d->vRefNum);
            memset(d, 0, sizeof *d);
            continue;
        }
        if (d->vRefNum && !StillMounted(d->vRefNum)) {
            d->vRefNum = 0;
            d->putAway = true;
            /* a USB stick or card put away is ejected, as on a Mac: the PC
               lets go of it and powers it down */
            if (d->removable) EjectDisk(d);
        }
        if (!d->vRefNum && !d->putAway && TickCount() >= d->retryAt) {
            if (Mount(d) != noErr) d->retryAt = TickCount() + kRetry;
        }
    }
}

static void Notify(const char *msg)
{
    size_t n = strlen(msg);
    if (n > 255) n = 255;
    if (gNmUp) NMRemove(&gNm);
    gNmText[0] = (unsigned char)n;
    memcpy(gNmText + 1, msg, n);
    memset(&gNm, 0, sizeof gNm);
    gNm.qType = 8;                              /* nmType */
    gNm.nmStr = gNmText;
    gNm.nmResp = (ProcPtr)-1;                   /* removes itself when dismissed */
    gNmUp = NMInstall(&gNm) == noErr;
}

/* Infinite HD downloads in the background on the PC once turned on in the
 * EncoreOS control panel; say when it is ready (or why not), once. */
static void CheckInfiniteHD(void)
{
    char state[24] = "", msg[200] = "", mac[200];
    uint32_t pct = 0;
    eb_conn *c;
    if (!(c = wm_conn(&gBridge))) return;
    if (wm_done(&gBridge, eb_disks_infinite_hd(c, state, sizeof state, &pct, msg, sizeof msg)) != EB_OK) return;
    if (!gIhdState[0]) {             /* first look since Mac OS started */
        strcpy(gIhdState, state);
        return;
    }
    if (strcmp(state, gIhdState)) {
        if (!strcmp(state, "ready"))
            Notify("Infinite HD has finished downloading. It appears on the desktop the next time Mac OS starts "
                   "(choose Restart from the Special menu). Infinite HD is from Infinite Mac by Mihai Parparita, "
                   "infinitemac.org.");
        else if (!strcmp(state, "failed") || !strcmp(state, "needs-install") || !strcmp(state, "no-space")) {
            wc_utf8_to_mac(msg, mac, sizeof mac);
            Notify(mac);
        }
        strcpy(gIhdState, state);
    }
}

/* Mac OS keeps its own clock from the PC's at start; while the PC sleeps
 * it stops, so afterwards Mac OS is behind. Follow the PC's clock (local
 * time, system.time) when they differ by more than a few seconds. */
/* Location Manager (Inside Macintosh: Operating System Utilities); not in
   Retro68's interfaces, declared from the documented API (InterfaceLib).
   gmtDelta's high byte is dlsDelta. */
typedef struct { long latitude, longitude, gmtDelta; } EnMachineLocation;
extern pascal void ReadLocation(EnMachineLocation *loc);
extern pascal void WriteLocation(const EnMachineLocation *loc);

static EnMachineLocation gLoc;     /* what Mac OS had at the last look */
static Boolean gLocKnown;

static void FollowPCClock(void);
static unsigned long gClockMac, gClockTick;   /* the Mac clock at the last look */

/* Date & Time's preferences, or -1: made when the panel is first used. */
static short OpenTimePrefs(char perm)
{
    short vref;
    long dir;
    FSSpec spec;
    if (FindFolder(kOnSystemDisk, kPreferencesFolderType, false, &vref, &dir) != noErr ||
        FSMakeFSSpec(vref, dir, "\pDate & Time Preferences", &spec) != noErr)
        return -1;
    return FSpOpenResFile(&spec, perm);
}

static void FollowZone(void)
{
    eb_conn *c;
    EnMachineLocation now;
    char zone[64];
    if (!gLocKnown) {
        uint32_t lat, lon, gmt;
        if (!(c = wm_conn(&gBridge)) ||
            wm_done(&gBridge, eb_system_location(c, zone, sizeof zone, &lat, &lon, &gmt)) != EB_OK)
            return;
        gLoc.latitude = (long)lat;
        gLoc.longitude = (long)lon;
        gLoc.gmtDelta = (long)gmt;
        WriteLocation(&gLoc);
        ReadLocation(&gLoc);       /* as Mac OS keeps it */
        gLocKnown = true;
        return;
    }
    ReadLocation(&now);
    if (!memcmp(&now, &gLoc, sizeof now)) return;
    gLoc = now;                    /* Date & Time changed it */
    gClockTick = 0;                /* and moved the clock with it: not a hand-set time */
    {
        uint32_t real;
        if ((c = wm_conn(&gBridge)) &&
            wm_done(&gBridge, eb_system_set_location(c, (uint32_t)now.latitude, (uint32_t)now.longitude,
                                                     (uint32_t)now.gmtDelta, zone, sizeof zone, &real)) == EB_OK) {
            /* the zone's offset today (Mac OS 9's city list is from 2001) */
            if ((long)real != now.gmtDelta) {
                gLoc.gmtDelta = (long)real;
                WriteLocation(&gLoc);
                ReadLocation(&gLoc);
            }
            FollowPCClock();       /* the PC's local time in the new zone */
        }
    }
}

/* Date & Time's "Use a Network Time Server" is the PC's setting (encored's
 * time-network): the PC keeps the time, Mac OS follows it, and the
 * checkbox shows and changes what the PC does. The panel keeps it in "Date
 * & Time Preferences", 'pref' 1998 (seen by comparing the file with the
 * box on and off, and with "manually" chosen in Server Options): a long, 1
 * for on, then a short, -1 for "automatically", 1 for "manually". It is
 * kept at "manually", so that Mac OS's own time client does not set the
 * clock as well; at start it would only complain about the time zone,
 * which Mac OS does not know yet by then. The panel writes the file when
 * it quits and is left alone while it is open. */
enum { kTimeUnknown = -1 };
static short gNetPC = kTimeUnknown;        /* what both had at the last look */

static void NetTimeSetting(void *user, const char *key, const char *value)
{
    if (!strcmp(key, "time-network")) *(short *)user = strcmp(value, "0") != 0;
}

static Boolean Running(OSType signature)
{
    ProcessSerialNumber psn = { 0, kNoProcess };
    ProcessInfoRec info;
    while (GetNextProcess(&psn) == noErr) {
        memset(&info, 0, sizeof info);
        info.processInfoLength = sizeof info;
        if (GetProcessInformation(&psn, &info) == noErr && info.processSignature == signature) return true;
    }
    return false;
}

static void FollowNetTime(void)
{
    eb_conn *c;
    short pc = 1, mac, ref, saved = CurResFile();           /* on unless set to 0 */
    Handle h;

    if (Running('tim2') || !(c = wm_conn(&gBridge)) ||
        wm_done(&gBridge, eb_prefs_get(c, NetTimeSetting, &pc)) != EB_OK)
        return;
    ref = OpenTimePrefs(fsRdPerm);
    if (ref == -1) return;
    h = Get1Resource('pref', 1998);
    if (h && GetHandleSize(h) >= 6) {
        long on = ((long *)*h)[0];
        short how = ((short *)*h)[2];
        mac = on != 0;
        CloseResFile(ref);
        ref = -1;
        if (gNetPC != kTimeUnknown && mac != gNetPC && pc == gNetPC) {
            /* changed in Date & Time */
            const char *key = "time-network", *value = mac ? "1" : "0";
            if (wm_done(&gBridge, eb_prefs_set(c, &key, &value, 1, NULL, NULL, NULL, NULL)) != EB_OK) {
                UseResFile(saved);
                return;                     /* again at the next look */
            }
            pc = mac;
        }
        if ((mac != pc || (pc && how != 1)) && (ref = OpenTimePrefs(fsRdWrPerm)) != -1) {
            if ((h = Get1Resource('pref', 1998)) != NULL && GetHandleSize(h) >= 6) {
                ((long *)*h)[0] = pc;
                ((short *)*h)[2] = 1;
                ChangedResource(h);
            }
        }
        gNetPC = pc;
    }
    if (ref != -1) CloseResFile(ref);
    UseResFile(saved);
}

/* Mac OS keeps the PC's time. Every 20 seconds: when the Mac clock moved
 * apart from its own tick count since the last look, the person set it in
 * Date & Time, and the PC takes that time (network time goes off, so it
 * stays); otherwise a Mac clock more than 5 s from the PC's (behind after
 * the PC slept, or a new time zone) is set to the PC's. */
static void FollowPCClock(void)
{
    eb_conn *c;
    uint32_t pc = 0;
    unsigned long mac, ticks = TickCount();
    /* GetDateTime reads the Time low-memory global; GCC takes the fixed
       address for an empty array */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Warray-bounds"
    GetDateTime(&mac);
#pragma GCC diagnostic pop
    if (gClockTick) {
        long expected = (long)(gClockMac + (ticks - gClockTick) / 60);
        long moved = (long)mac - expected;
        if ((moved > 10 || moved < -10) && (c = wm_conn(&gBridge)) &&
            wm_done(&gBridge, eb_system_set_time(c, (uint32_t)mac)) == EB_OK) {
            gClockMac = mac;
            gClockTick = ticks;
            return;
        }
    }
    if ((c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_system_time(c, &pc)) == EB_OK && pc) {
        if ((mac > pc ? mac - pc : pc - mac) > 5) {
            SetDateTime(pc);
            mac = pc;
        }
        gClockMac = mac;
        gClockTick = ticks;
    }
}

/*
 * The program in front, for game controllers (host/encored/src/pads.rs):
 * the keyboard keys a controller sends depend on it, and so do Mac OS
 * games seeing the pads while a Linux app is in front. A Mac program is
 * "mac:" and its creator in hex; a Linux app's own process (its stub, from
 * Linux Windows) is "linux:" and the app's desktop ID kept in the stub's
 * 'STR ' 128; Linux Windows itself is "linux:windows". Reported when it
 * changes, looked at twice a second.
 */
/* The Sound control panel's main volume and mute count for Linux and
 * native applications, too: encored gives them the same volume. Looked at
 * twice a second and sent when it has settled (an alert plays at its own
 * volume for a moment), and again every 20 seconds, for a sound device that
 * was plugged in meanwhile. */
extern pascal OSErr GetSoundOutputInfo(Component outputDevice, OSType selector, void *infoPtr);

static void FollowVolume(void)
{
    static long last = -1, sent = -1;
    static unsigned long again;
    LONGINT both = 0;
    long vol, left, right;
    short mute = 0;
    eb_conn *c;
    if (GetDefaultOutputVolume(&both) != noErr) return;
    left = (both >> 16) & 0xFFFF;
    right = both & 0xFFFF;
    vol = left > right ? left : right;
    if (vol > 256) vol = 256;
    if (GetSoundOutputInfo(NULL, 'hmut', &mute) == noErr && mute) vol = 0;
    if (vol != last) { last = vol; return; }
    if (vol == sent && TickCount() < again) return;
    if ((c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_sound_volume(c, (uint32_t)vol)) == EB_OK) {
        sent = vol;
        again = TickCount() + 20 * 60;
    }
}

static void FollowFront(void)
{
    static char last[80];
    ProcessSerialNumber psn;
    ProcessInfoRec info;
    FSSpec spec;
    char app[80];
    eb_conn *c;

    if (GetFrontProcess(&psn) != noErr) return;
    memset(&info, 0, sizeof info);
    info.processInfoLength = sizeof info;
    info.processAppSpec = &spec;
    if (GetProcessInformation(&psn, &info) != noErr) return;
    if (info.processSignature == 'EnLA') {
        short ref, cur = CurResFile();
        Handle h;
        strcpy(app, "linux:windows");
        SetResLoad(true);
        ref = FSpOpenResFile(&spec, fsRdPerm);
        if (ref != -1) {
            if ((h = Get1Resource('STR ', 128)) != NULL) {
                unsigned char n = (unsigned char)(*h)[0];
                int i, k = 6;
                if (n > 60) n = 60;
                for (i = 0; i < n; i++) {
                    char ch = (*h)[1 + i];
                    /* the grammar encored accepts */
                    if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
                        ch == '.' || ch == '-' || ch == '_' || ch == '+')
                        app[k++] = ch;
                }
                app[k] = 0;
                if (k == 6) strcpy(app, "linux:windows");
            }
            CloseResFile(ref);
        }
        UseResFile(cur);
    } else if (info.processSignature == 'EnLW') {
        strcpy(app, "linux:windows");
    } else {
        snprintf(app, sizeof app, "mac:%08lx", (unsigned long)info.processSignature);
    }
    if (!strcmp(app, last)) return;
    if ((c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_pads_front(c, app)) == EB_OK)
        strcpy(last, app);
}

/* --- volume, mute and power keys ------------------------------------------- */

/* Virtual key codes (guest/classicvirtio/src/keyboard.c) */
enum { kVKVolumeUp = 0x48, kVKVolumeDown = 0x49, kVKMute = 0x4A, kVKPower = 0x7F };
#define kFullVolume  256         /* one channel at full, Sound Manager */
#define kVolumeStep  16

static void OpenPowerAlert(void)
{
    ProcessSerialNumber psn;
    ProcessInfoRec info;
    LaunchParamBlockRec lp;
    FSSpec spec;
    short vref;
    long dir;

    /* already asking? */
    psn.highLongOfPSN = 0; psn.lowLongOfPSN = 0;
    while (GetNextProcess(&psn) == noErr) {
        memset(&info, 0, sizeof info);
        info.processInfoLength = sizeof info;
        if (GetProcessInformation(&psn, &info) == noErr && info.processSignature == 'EnPK') return;
    }
    if (FindFolder(kOnSystemDisk, 'extn', false, &vref, &dir) != noErr ||
        FSMakeFSSpec(vref, dir, "\pEncoreOS Power Key", &spec) != noErr) return;
    memset(&lp, 0, sizeof lp);
    lp.launchBlockID = extendedBlock;
    lp.launchEPBLength = extendedBlockLen;
    lp.launchControlFlags = launchContinue | 0x0800;     /* launchNoFileFlags */
    lp.launchAppSpec = &spec;
    LaunchApplication(&lp);
}

/* Looked at five times a second. The driver keeps a tapped key in KeyMap
 * for a quarter of a second, so each tap is seen once or twice; a volume
 * key acts on the first look and, held, on every look after the third. */
static void SpecialKeys(void)
{
    static short held;              /* looks the current key has been down */
    static short lastKey;
    static LONGINT unmuted;         /* the volume Mute took away */
    uint8_t keys[16];
    short key = 0;
    LONGINT vol;
    short left, right;

    GetKeys(keys);
#define DOWN(vk) (keys[(vk) >> 3] >> ((vk) & 7) & 1)
    if (DOWN(kVKPower)) key = kVKPower;
    else if (DOWN(kVKMute)) key = kVKMute;
    else if (DOWN(kVKVolumeUp)) key = kVKVolumeUp;
    else if (DOWN(kVKVolumeDown)) key = kVKVolumeDown;
#undef DOWN
    if (key != lastKey) held = 0;
    lastKey = key;
    if (!key) return;
    held++;
    if (held != 1 && (key == kVKPower || key == kVKMute || held < 4)) return;
    if (key == kVKPower) { OpenPowerAlert(); return; }

    if (GetDefaultOutputVolume(&vol) != noErr) return;
    if (key == kVKMute) {
        if (vol) { unmuted = vol; vol = 0; }
        else vol = unmuted ? unmuted : (LONGINT)(kFullVolume / 2) << 16 | kFullVolume / 2;
        SetDefaultOutputVolume(vol);
        return;
    }
    if (!vol && unmuted) vol = unmuted;             /* a volume key ends Mute */
    unmuted = 0;
    left = (short)(vol >> 16);                      /* balance is kept */
    right = (short)(vol & 0xFFFF);
    {
        short top = left > right ? left : right, to;
        to = (short)((top + (key == kVKVolumeUp ? kVolumeStep : -1)) / kVolumeStep * kVolumeStep);
        if (to > kFullVolume) to = kFullVolume;
        if (to < 0) to = 0;
        if (top) { left = (short)((long)left * to / top); right = (short)((long)right * to / top); }
        else left = right = to;
    }
    SetDefaultOutputVolume((LONGINT)left << 16 | (unsigned short)right);
    if (held == 1) SysBeep(1);                      /* hear the new volume, as on a Mac */
}

/* --- Energy Saver ----------------------------------------------------------- */

/* Power Manager (PowerMgrLib; Inside Macintosh: Devices, and Technote 1190):
 * what the person set in Energy Saver. Timeouts count in 15 seconds. */
extern unsigned char GetSleepTimeout(void);
extern unsigned char GetDimmingTimeout(void);
#define kTimeoutTicks (15L * 60)

/* Ticks at the last keyDown (low memory KeyTime, $186); the address goes
 * through a register so that GCC does not take it for a null pointer. */
static unsigned long KeyTime(void)
{
    unsigned long at = 0x186;
    __asm__("" : "+r"(at));
    return *(volatile unsigned long *)at;
}

/* Energy Saver keeps its settings where the Power Manager's calls read
 * them, but on this machine nothing acts on them, so this does: after the
 * sleep time without a key, a click or a mouse movement the PC goes to
 * sleep (not while a sound plays: encored looks), after the display's time
 * a laptop's panel goes dark. (Its Schedule tab's startup time cannot be
 * read: without Apple's hardware GetStartupTimer always says none.) Special > Sleep reaches us through the "EncoreOS
 * Sleep" extension (os/power/sleep), which counts requests. */
static void EnergySaver(void)
{
    static long *requests;
    static long seenRequests;
    static Boolean looked, dark;
    static Point lastMouse;
    static unsigned long lastKey, active;
    unsigned long now = TickCount(), idle;
    unsigned char keys[16], sleep, dim;
    Boolean used = false;
    Point m;
    eb_conn *c;
    uint32_t r;
    int i;

    if (!looked) {
        looked = true;
        if (Gestalt('EnSl', (long *)&requests) != noErr) requests = NULL;
        if (requests) seenRequests = *requests;
        active = now;
    }
    GetMouse(&m);
    LocalToGlobal(&m);
    if (m.h != lastMouse.h || m.v != lastMouse.v || Button()) used = true;
    if (KeyTime() != lastKey) used = true;     /* KeyTime: the last keyDown */
    GetKeys(keys);
    for (i = 0; i < 16; i++) if (keys[i] && i != 7) used = true;       /* 7: Caps Lock may stay down */
    lastMouse = m;
    lastKey = KeyTime();

    if (used) {
        active = now;
        if (dark && (c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_power_display(c, 1, &r)) == EB_OK) dark = false;
    }
    if (requests && *requests != seenRequests) {
        seenRequests = *requests;
        if ((c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_power_sleep(c)) != EB_OK) SysBeep(1);
        active = TickCount();
        return;
    }
    idle = now - active;
    sleep = GetSleepTimeout();                      /* 0: never */
    dim = GetDimmingTimeout();
    if (sleep && idle >= sleep * kTimeoutTicks) {
        /* returns after waking up, or at once when a sound is playing;
           either way the time starts again */
        if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_power_idle_sleep(c, &r));
        active = TickCount();
        return;
    }
    if (!dark && dim && idle >= dim * kTimeoutTicks && idle < dim * kTimeoutTicks + 60) {
        if ((c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_power_display(c, 0, &r)) == EB_OK && r) dark = true;
    }
}

/* --- the EncoreOS folder in the Apple menu --------------------------------- */

/* Finder flag and file type of a folder alias (Inside Macintosh: Macintosh
   Toolbox Essentials, 7-48; Finder Interface: 'fdrp' is a folder alias) */
#define kIsAliasFlag 0x8000
#define kFolderAliasType 'fdrp'
#define kFinderCreator   'MACS'

static void MakeAppleMenuAlias(void)
{
    short vref, mvref;
    long dir, mdir;
    FSSpec target, alias, flag;
    AliasHandle h = NULL;
    FInfo fi;
    OSErr e;

    if (FindFolder(kOnSystemDisk, kPreferencesFolderType, kCreateFolder, &vref, &dir) != noErr)
        return;
    /* made once: a marker in the Preferences folder */
    if (FSMakeFSSpec(vref, dir, "\pEncoreOS Apple Menu Alias", &flag) == noErr) return;
    /* the "EncoreOS" folder at the top of the startup disk */
    if (FSMakeFSSpec(vref, 2, "\pEncoreOS", &target) != noErr) return;
    if (FindFolder(kOnSystemDisk, kAppleMenuFolderType, kCreateFolder, &mvref, &mdir) != noErr)
        return;
    e = FSMakeFSSpec(mvref, mdir, "\pEncoreOS", &alias);
    if (e == fnfErr && NewAlias(NULL, &target, &h) == noErr && h) {
        FSpCreateResFile(&alias, kFinderCreator, kFolderAliasType, smSystemScript);
        if (ResError() == noErr) {
            short ref = FSpOpenResFile(&alias, fsRdWrPerm);
            if (ref != -1) {
                AddResource((Handle)h, 'alis', 0, "\p");
                if (ResError() == noErr) h = NULL;     /* the resource map owns it now */
                CloseResFile(ref);
            }
            if (FSpGetFInfo(&alias, &fi) == noErr) {
                fi.fdFlags |= kIsAliasFlag;
                FSpSetFInfo(&alias, &fi);
            }
        }
    }
    if (h) DisposeHandle((Handle)h);
    /* remember, whether it was made now or was there already */
    FSpCreate(&flag, 'EnDk', 'pref', smSystemScript);
}

/* EncoreOS's programs that now live in the EncoreOS folder, by creator.
   About EncoreOS stays in the Apple menu; Startup System, control panels
   and extensions stay where Mac OS needs them. */
static const OSType kMovedCreators[] = { 'EnPM', 'EnNS', 'EnSL', 'EnUp', 'EnWB' };

static Boolean IsMovedProgram(const FInfo *fi)
{
    unsigned i;
    if (fi->fdType != 'APPL') return false;
    for (i = 0; i < sizeof kMovedCreators / sizeof kMovedCreators[0]; i++)
        if (fi->fdCreator == kMovedCreators[i]) return true;
    return false;
}

/* move the programs found directly in folder dirID of volume vref */
static void TidyFolder(short vref, long dirID, long encoreDir, long trashDir)
{
    CInfoPBRec pb;
    Str255 name;
    short i;
    for (i = 1; ; i++) {
        FSSpec there;
        memset(&pb, 0, sizeof pb);
        pb.hFileInfo.ioVRefNum = vref;
        pb.hFileInfo.ioDirID = dirID;
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioFDirIndex = i;
        if (PBGetCatInfoSync(&pb) != noErr) break;
        if (pb.hFileInfo.ioFlAttrib & ioDirMask) continue;
        if (!IsMovedProgram(&pb.hFileInfo.ioFlFndrInfo)) continue;
        /* a newer copy in the folder wins; the old one goes to the Trash */
        long to = FSMakeFSSpec(vref, encoreDir, name, &there) == noErr ? trashDir : encoreDir;
        if (to) {
            CMovePBRec mv;
            memset(&mv, 0, sizeof mv);
            mv.ioVRefNum = vref;
            mv.ioDirID = dirID;
            mv.ioNamePtr = name;
            mv.ioNewDirID = to;
            if (PBCatMoveSync(&mv) == noErr) i--;   /* the next one moved up */
        }
    }
}

static void TidyOldPrograms(void)
{
    short vref, mvref, tvref;
    long dir, mdir, tdir = 0;
    CInfoPBRec pb;
    FSSpec folder;
    if (FindFolder(kOnSystemDisk, kAppleMenuFolderType, kCreateFolder, &mvref, &mdir) != noErr) return;
    vref = mvref;
    if (FSMakeFSSpec(vref, 2, "\pEncoreOS", &folder) != noErr) return;
    memset(&pb, 0, sizeof pb);
    pb.dirInfo.ioVRefNum = vref;
    pb.dirInfo.ioDrDirID = folder.parID;
    pb.dirInfo.ioNamePtr = folder.name;
    if (PBGetCatInfoSync(&pb) != noErr || !(pb.dirInfo.ioFlAttrib & ioDirMask)) return;
    dir = pb.dirInfo.ioDrDirID;
    if (FindFolder(vref, kTrashFolderType, kCreateFolder, &tvref, &tdir) != noErr || tvref != vref) tdir = 0;
    TidyFolder(vref, mdir, dir, tdir);
    TidyFolder(vref, 2, dir, tdir);
}

int main(void)
{
    EventRecord ev;
    unsigned long next = 0, nextClock = 0, nextFront = 0;
    Boolean busy;
    wm_bridge_init(&gBridge, gBuf, sizeof gBuf);
    TidyOldPrograms();
    MakeAppleMenuAlias();
    for (;;) {
        if (TickCount() >= next) {
            Check();
            CheckInfiniteHD();
            next = TickCount() + kEvery;
        }
        if (TickCount() >= nextClock) {
            FollowZone();
            FollowPCClock();
            FollowNetTime();
            nextClock = TickCount() + 20 * 60;      /* every 20 seconds */
        }
        if (TickCount() >= nextFront) {
            FollowFront();
            FollowVolume();
            nextFront = TickCount() + 30;
        }
        SpecialKeys();
        EnergySaver();
        busy = ProgramsStep(&gBridge, Notify);
        if (WaitNextEvent(everyEvent, &ev, busy ? 1 : 12, NULL) && ev.what == kHighLevelEvent)
            AEProcessAppleEvent(&ev);
    }
    return 0;
}
