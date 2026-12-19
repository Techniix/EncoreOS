/* SPDX-License-Identifier: MIT */
/* EncoreOS hypercall availability and lookup (see encore_hcall.h). */
#include <MacTypes.h>
#include <NameRegistry.h>
#include "encore_hcall.h"

/* not in the multiversal NameRegistry.h (Apple's NameRegistry, CFM) */
extern pascal OSStatus RegistryEntryIDInit(RegEntryID *id);
extern pascal OSStatus RegistryCStrEntryLookup(const RegEntryID *searchPointRef,
                                               const char *pathName, RegEntryID *foundEntry);

int EncoreHCallAvailable(void)
{
    static int known = -1;
    RegEntryID root;
    UInt32 v = 0;
    RegPropertyValueSize len = sizeof v;

    if (known >= 0) return known;
    known = 0;
    RegistryEntryIDInit(&root);
    if (RegistryCStrEntryLookup(NULL, "Devices:device-tree", &root) != noErr)
        return known;
    if (RegistryPropertyGet(&root, "encoreos,hypercall", &v, &len) == noErr &&
        len == 4 && v >= 1)
        known = 1;
    RegistryEntryIDDispose(&root);
    return known;
}

long EncoreHCallLookup(const char *name)
{
    uint32_t svc;
    int32_t st = EncoreHCall(kEncoreHCallLookup, (uint32_t)name, 0, 0, 0, &svc, NULL);
    return st < 0 ? st : (long)svc;
}
