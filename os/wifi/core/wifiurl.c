/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Wi-Fi: open a web address in the user's browser (the captive
 * portal sign-in page). Its own file, so only the programs that use it
 * link InternetConfigLib (wifimac.c goes into many more).
 */
#include <Multiverse.h>
#include <string.h>

#include "wifimac.h"

/* Internet Config (InternetConfigLib; not in the multiversal headers) */
typedef struct OpaqueICInstance *ICInstance;
extern pascal OSStatus ICStart(ICInstance *inst, OSType signature);
extern pascal OSStatus ICStop(ICInstance inst);
extern pascal OSStatus ICFindConfigFile(ICInstance inst, short count, void *folders);
extern pascal OSStatus ICLaunchURL(ICInstance inst, ConstStr255Param hint, const void *data, long len,
                                   long *selStart, long *selEnd);

/* The start of an ICMapEntry, a line of File Mapping in the Internet
   control panel; names of up to 255 characters follow. */
typedef struct __attribute__((packed)) {
    short totalLength, fixedLength, version;
    OSType fileType, fileCreator, postCreator;
    long flags;
    char names[5 * 256];
} MapEntry;
extern pascal OSStatus ICMapFilename(ICInstance inst, ConstStr255Param name, MapEntry *entry);

Boolean wm_kind_for(ConstStr255Param name, OSType *type, OSType *creator)
{
    static MapEntry m;
    ICInstance ic;
    OSStatus err = ICStart(&ic, 'EnWF');
    if (err != noErr) return false;
    err = ICFindConfigFile(ic, 0, NULL);
    if (err == noErr) err = ICMapFilename(ic, name, &m);
    ICStop(ic);
    if (err != noErr) return false;
    *type = m.fileType;
    *creator = m.fileCreator;
    return true;
}

OSStatus wm_open_url(const char *url)
{
    ICInstance ic;
    long a = 0, b = (long)strlen(url);
    OSStatus err = ICStart(&ic, 'EnWF');
    if (err != noErr) return err;
    /* the user's Internet Preferences: needed before other calls
       (ICLaunchURL alone returned -37, bdNamErr) */
    err = ICFindConfigFile(ic, 0, NULL);
    if (err == noErr) err = ICLaunchURL(ic, "\phttp", url, b, &a, &b);   /* hint: the scheme */
    ICStop(ic);
    return err;
}
