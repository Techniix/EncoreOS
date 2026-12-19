/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Web Proxy - points Mac OS's Internet settings at EncoreOS's web
 * gateway at every startup (docs/design/secure-networking.md).
 *
 * The EncoreOS session passes the proxy as an Open Firmware option, which
 * the EncoreOS firmware puts in /options and Mac OS copies into the Name
 * Registry:
 *
 *     -prom-env encoreos-proxy=10.0.2.2:3128   use the gateway
 *     -prom-env encoreos-proxy=off              gateway switched off
 *
 * 10.0.2.2 is the PC itself as macrt's user networking shows it; webgate
 * listens there and sends plain HTTP/FTP to Protoweb or the live web and
 * HTTPS to WebOne, which speaks modern TLS for the Mac.
 *
 * This background-only application sits in the Extensions folder, so the
 * Process Manager starts it at the end of startup. Through Internet Config
 * (the settings behind the Internet control panel, which Mac OS 9's
 * browsers and Internet programs read) it sets the HTTP and FTP proxies to
 * the gateway and turns them on; with "off" it turns them off, but only if
 * they still point at the gateway, so a proxy the user set up themselves
 * is never touched. Then it quits. Without the option it does nothing.
 *
 * Retro68's multiversal interfaces have no InternetConfig.h, so the few
 * calls used are declared here from Apple's Internet Config 2 interface;
 * they link against Retro68's InternetConfigLib stub.
 */
#include <MacTypes.h>
#include <Quickdraw.h>
#include <NameRegistry.h>
#include <string.h>

typedef struct OpaqueICInstance *ICInstance;
typedef UInt32 ICAttr;
enum { icReadWritePerm = 2 };
#define kICAttrNoChange ((ICAttr)0xFFFFFFFF)

extern pascal OSStatus ICStart(ICInstance *inst, OSType signature);
extern pascal OSStatus ICStop(ICInstance inst);
extern pascal OSStatus ICFindConfigFile(ICInstance inst, short count, void *folders);
extern pascal OSStatus ICBegin(ICInstance inst, SInt8 perm);
extern pascal OSStatus ICEnd(ICInstance inst);
extern pascal OSStatus ICGetPref(ICInstance inst, ConstStr255Param key, ICAttr *attr,
                                 void *buf, long *size);
extern pascal OSStatus ICSetPref(ICInstance inst, ConstStr255Param key, ICAttr attr,
                                 const void *buf, long size);

/* not in the multiversal NameRegistry.h (Apple's NameRegistry, CFM) */
extern pascal OSStatus RegistryEntryIDInit(RegEntryID *id);
extern pascal OSStatus RegistryCStrEntryLookup(const RegEntryID *searchPointRef,
                                               const char *pathName, RegEntryID *foundEntry);

#define kOptionsKey "Devices:device-tree:options"

/* the option as a C string, or 0 */
static int read_option(char *out, int size)
{
    RegEntryID options;
    RegPropertyValueSize len = size - 1;
    int ok;

    RegistryEntryIDInit(&options);
    if (RegistryCStrEntryLookup(NULL, kOptionsKey, &options) != noErr)
        return 0;
    ok = RegistryPropertyGet(&options, "encoreos-proxy", out, &len) == noErr && len > 0;
    RegistryEntryIDDispose(&options);
    if (!ok) return 0;
    out[len] = 0;                /* Open Firmware strings may hold their NUL */
    return out[0] != 0;
}

static void pstr(Str255 p, const char *c)
{
    size_t n = strlen(c);
    if (n > 255) n = 255;
    p[0] = (unsigned char)n;
    memcpy(p + 1, c, n);
}

/* "host:port" with a digit after the colon, nothing odd */
static int plausible(const char *s)
{
    const char *colon = strchr(s, ':');
    if (!colon || colon == s || !colon[1] || strlen(s) > 63) return 0;
    for (const char *p = colon + 1; *p; p++)
        if (*p < '0' || *p > '9') return 0;
    return 1;
}

static void set_proxy(ICInstance ic, ConstStr255Param use_key, ConstStr255Param host_key,
                      const char *gateway)
{
    Str255 host, ours;
    long size = sizeof host;
    ICAttr attr;
    Boolean on;

    if (gateway) {
        pstr(host, gateway);
        ICSetPref(ic, host_key, kICAttrNoChange, host, host[0] + 1);
        on = true;
        ICSetPref(ic, use_key, kICAttrNoChange, &on, 1);
        return;
    }
    /* off: only a proxy that is still the gateway's */
    host[0] = 0;
    if (ICGetPref(ic, host_key, &attr, host, &size) != noErr) return;
    pstr(ours, "10.0.2.2:3128");
    if (host[0] == ours[0] && !memcmp(host + 1, ours + 1, ours[0])) {
        on = false;
        ICSetPref(ic, use_key, kICAttrNoChange, &on, 1);
    }
}

int main(void)
{
    char opt[80];
    const char *gateway;
    ICInstance ic;

    InitGraf(&qd.thePort);
    if (!read_option(opt, sizeof opt))
        return 0;
    if (!strcmp(opt, "off")) gateway = NULL;
    else if (plausible(opt)) gateway = opt;
    else return 0;
    if (ICStart(&ic, 'EnWP') != noErr)
        return 0;
    ICFindConfigFile(ic, 0, NULL);
    if (ICBegin(ic, icReadWritePerm) == noErr) {
        set_proxy(ic, (ConstStr255Param)"\pUseHTTPProxy", (ConstStr255Param)"\pHTTPProxyHost", gateway);
        set_proxy(ic, (ConstStr255Param)"\pUseFTPProxy", (ConstStr255Param)"\pFTPProxyHost", gateway);
        ICEnd(ic);
    }
    ICStop(ic);
    return 0;
}
