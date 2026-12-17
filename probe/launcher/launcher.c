/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * EncoreOS Launcher: lets the oracle VM run test apps without rebooting.
 *
 * It sits in Startup Items of the oracle boot image when the booted
 * snapshot is taken (`encoreos oracle snapshot`). Each run restores that
 * snapshot and hot-plugs a USB volume named "Results"; the launcher sees
 * it mount, runs every application in its "Run" folder one at a time in
 * name order (waiting for each to quit), writes "launcher.log" with what
 * it did, and finally "launcher.done". Results the apps write go to the
 * same volume, which the host reads after the run.
 *
 * It keeps calling WaitNextEvent, so the Finder and the launched apps get
 * time as on any cooperative Mac OS system.
 *
 * Written for EncoreOS by Techniix. Classic PowerPC (Retro68).
 */
#include <Multiverse.h>
#include <stdio.h>
#include <string.h>

#define MAX_APPS 64
#define APP_TIMEOUT_TICKS (300L * 60)   /* 5 minutes per app */

/* Inside Macintosh: Processes, 2-15. Missing from Multiversal (to be
 * contributed upstream). */
#ifndef launchNoFileFlags
#define launchNoFileFlags 0x0800
#endif

typedef struct {
    Str63 name;
} AppName;

static Boolean pstr_eq(ConstStringPtr a, const char *b)
{
    size_t n = strlen(b);
    return a[0] == n && memcmp(a + 1, b, n) == 0;
}

static void yield_ticks(long ticks)
{
    EventRecord ev;
    unsigned long until = TickCount() + ticks;
    do {
        WaitNextEvent(everyEvent, &ev, 6, NULL);
        if (ev.what == kHighLevelEvent) {
            AEProcessAppleEvent(&ev);
        }
    } while (TickCount() < until);
}

/* Find a mounted volume called "Results"; return its vRefNum or 0. */
static short find_results(void)
{
    HParamBlockRec pb;
    Str255 name;
    short i;
    for (i = 1; i < 64; i++) {
        memset(&pb, 0, sizeof(pb));
        pb.volumeParam.ioNamePtr = name;
        pb.volumeParam.ioVolIndex = i;
        if (PBHGetVInfoSync(&pb) != noErr) {
            break;
        }
        if (pstr_eq(name, "Results")) {
            return pb.volumeParam.ioVRefNum;
        }
    }
    return 0;
}

/* Directory ID of "Run" on the volume, or 0. */
static long run_folder(short vref)
{
    CInfoPBRec pb;
    Str255 name = "\pRun";
    memset(&pb, 0, sizeof(pb));
    pb.dirInfo.ioNamePtr = name;
    pb.dirInfo.ioVRefNum = vref;
    pb.dirInfo.ioDrDirID = 2;   /* root */
    pb.dirInfo.ioFDirIndex = 0;
    if (PBGetCatInfoSync(&pb) != noErr || !(pb.dirInfo.ioFlAttrib & 0x10)) {
        return 0;
    }
    return pb.dirInfo.ioDrDirID;
}

static int list_apps(short vref, long dir, AppName *apps)
{
    CInfoPBRec pb;
    Str255 name;
    int n = 0, i, j;
    short idx;
    for (idx = 1; n < MAX_APPS; idx++) {
        memset(&pb, 0, sizeof(pb));
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioVRefNum = vref;
        pb.hFileInfo.ioDirID = dir;
        pb.hFileInfo.ioFDirIndex = idx;
        if (PBGetCatInfoSync(&pb) != noErr) {
            break;
        }
        if (!(pb.hFileInfo.ioFlAttrib & 0x10) &&
            pb.hFileInfo.ioFlFndrInfo.fdType == 'APPL') {
            memcpy(apps[n].name, name, name[0] + 1);
            n++;
        }
    }
    /* name order (catalog order is already sorted, but be explicit) */
    for (i = 1; i < n; i++) {
        for (j = i; j > 0 && memcmp(apps[j - 1].name + 1, apps[j].name + 1,
                                    apps[j].name[0] < apps[j - 1].name[0] ?
                                    apps[j].name[0] : apps[j - 1].name[0]) > 0; j--) {
            AppName t = apps[j];
            apps[j] = apps[j - 1];
            apps[j - 1] = t;
        }
    }
    return n;
}

static Boolean process_alive(ProcessSerialNumber *psn)
{
    ProcessInfoRec info;
    memset(&info, 0, sizeof(info));
    info.processInfoLength = sizeof(info);
    return GetProcessInformation(psn, &info) == noErr;
}

static void run_all(short vref, long dir)
{
    static AppName apps[MAX_APPS];
    FILE *log = fopen("Results:launcher.log", "w");
    int n = list_apps(vref, dir, apps), i;

    if (log) {
        fprintf(log, "apps %d\n", n);
        fflush(log);
    }
    for (i = 0; i < n; i++) {
        FSSpec spec;
        LaunchParamBlockRec lp;
        OSErr err = FSMakeFSSpec(vref, dir, apps[i].name, &spec);
        unsigned long t0 = TickCount();

        if (err == noErr) {
            memset(&lp, 0, sizeof(lp));
            lp.launchBlockID = extendedBlock;
            lp.launchEPBLength = extendedBlockLen;
            lp.launchControlFlags = launchContinue | launchNoFileFlags;
            lp.launchAppSpec = &spec;
            err = LaunchApplication(&lp);
        }
        if (log) {
            fprintf(log, "launch %.*s err %d\n", apps[i].name[0], apps[i].name + 1, err);
            fflush(log);
        }
        if (err == noErr) {
            /* wait for it to quit, at most APP_TIMEOUT_TICKS */
            while (process_alive(&lp.launchProcessSN) &&
                   TickCount() - t0 < APP_TIMEOUT_TICKS) {
                yield_ticks(30);
            }
        }
        if (log) {
            fprintf(log, "%s %.*s after %lu ticks\n",
                    process_alive(&lp.launchProcessSN) ? "timeout" : "exit",
                    apps[i].name[0], apps[i].name + 1, TickCount() - t0);
            fflush(log);
        }
    }
    if (log) {
        fclose(log);
    }
    {
        FILE *done = fopen("Results:launcher.done", "w");
        if (done) {
            fputs("done\n", done);
            fclose(done);
        }
    }
}

int main(void)
{
    short handled = 0;
    for (;;) {
        short vref = find_results();
        if (vref == 0) {
            handled = 0;
        } else if (vref != handled) {
            long dir = run_folder(vref);
            handled = vref;
            if (dir) {
                run_all(vref, dir);
            }
        }
        yield_ticks(30);
    }
    return 0;
}
