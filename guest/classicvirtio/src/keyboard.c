/*
 * EncoreOS keyboard support for the virtio-input NDRV.
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 * (MIT like the classicvirtio driver it is linked into.)
 *
 * Turns virtio-input EV_KEY events (Linux input key codes) into Mac OS
 * keyboard state and events, written from Apple's published
 * documentation ("Inside Macintosh: Macintosh Toolbox Essentials", Event
 * Manager; "Inside Macintosh: Text", Script Manager and KeyTranslate,
 * and the virtual key code table of the Apple Extended Keyboard):
 *
 *  - the KeyMap low-memory global ($174, 128 bits, one per virtual key
 *    code, bit n%8 of byte n/8) tracks which keys are down, so GetKeys
 *    and modifier checks work;
 *  - non-modifier key presses post keyDown and releases post keyUp, with
 *    message = virtual key code << 8 | character code; the character
 *    comes from the current keyboard layout ('KCHR') via KeyTranslate,
 *    and the event's modifiers from the modifier keys held.
 *
 *  - held keys repeat through the Event Manager's own autoKey mechanism
 *    (KeyLast/KeyTime), at the rate set in the Keyboard control panel;
 *    the host's own repeats (value 2) are ignored;
 *  - dead keys compose across events (Option-E, E gives an e with acute).
 *
 *  - startup keys: the EncoreOS firmware can name keys to hold while Mac
 *    OS starts (/chosen "encoreos,startup-keys", e.g. "shift" to turn
 *    extensions off), because keys held on the host before the driver
 *    starts never reach it (virtio-input reports changes, not state).
 *    They are set in KeyMap when the driver starts and set again every
 *    100 ms (the Event Manager clears KeyMap when it starts, after this
 *    driver), until the first key or mouse-button event from the host or
 *    15 seconds after the driver started.
 *
 *  - Power, Mute, Volume Down and Volume Up post no events: Mac OS 9 has
 *    no use for them from this driver (tried on 9.2.2: keyDown with 0x7F
 *    in several forms went to the front program as typing). They only
 *    show in KeyMap, at least kLatchMs long so that a quick tap is seen
 *    by a program that looks a few times a second. EncoreOS Disks does
 *    (os/pcdisks): it sets the volume and brings up the shut-down alert.
 *
 * Not done yet: the keypad/function keys' special cases beyond what
 * KeyTranslate gives.
 */

#include <Events.h>
#include <OSUtils.h>
#include <NameRegistry.h>
#include <DriverServices.h>
#include <stdint.h>

/* Script Manager (Inside Macintosh: Text): Multiversal has no Script.h.
 * GetScriptManagerVariable is in InterfaceLib; selector 38 (smKCHRCache)
 * returns a pointer to the current 'KCHR' keyboard layout. */
long GetScriptManagerVariable(short selector);
#define ENCORE_smKCHRCache 38

#include "keyboard.h"
#include "printf.h"

/* Linux input key code -> Mac virtual key code (Apple Extended Keyboard,
 * US layout positions). 0xFF = no Mac key. */
static const uint8_t linux_to_mac[256] = {
    [0 ... 255] = 0xFF,
    [1] = 0x35,                                   /* Esc */
    [2] = 0x12, [3] = 0x13, [4] = 0x14, [5] = 0x15, [6] = 0x17,
    [7] = 0x16, [8] = 0x1A, [9] = 0x1C, [10] = 0x19, [11] = 0x1D,
    [12] = 0x1B, [13] = 0x18,                     /* - = */
    [14] = 0x33,                                  /* Backspace = Delete */
    [15] = 0x30,                                  /* Tab */
    [16] = 0x0C, [17] = 0x0D, [18] = 0x0E, [19] = 0x0F, [20] = 0x11,
    [21] = 0x10, [22] = 0x20, [23] = 0x22, [24] = 0x1F, [25] = 0x23,
    [26] = 0x21, [27] = 0x1E,                     /* [ ] */
    [28] = 0x24,                                  /* Return */
    [29] = 0x3B,                                  /* Left Control */
    [30] = 0x00, [31] = 0x01, [32] = 0x02, [33] = 0x03, [34] = 0x05,
    [35] = 0x04, [36] = 0x26, [37] = 0x28, [38] = 0x25,
    [39] = 0x29, [40] = 0x27, [41] = 0x32,        /* ; ' ` */
    [42] = 0x38,                                  /* Left Shift */
    [43] = 0x2A,                                  /* \ */
    [44] = 0x06, [45] = 0x07, [46] = 0x08, [47] = 0x09, [48] = 0x0B,
    [49] = 0x2D, [50] = 0x2E, [51] = 0x2B, [52] = 0x2F, [53] = 0x2C,
    [54] = 0x38,                                  /* Right Shift */
    [55] = 0x43,                                  /* keypad * */
    [56] = 0x3A,                                  /* Left Alt = Option */
    [57] = 0x31,                                  /* Space */
    [58] = 0x39,                                  /* Caps Lock */
    [59] = 0x7A, [60] = 0x78, [61] = 0x63, [62] = 0x76, [63] = 0x60,
    [64] = 0x61, [65] = 0x62, [66] = 0x64, [67] = 0x65, [68] = 0x6D,
    [69] = 0x47,                                  /* Num Lock = Clear */
    [71] = 0x59, [72] = 0x5B, [73] = 0x5C, [74] = 0x4E,
    [75] = 0x56, [76] = 0x57, [77] = 0x58, [78] = 0x45,
    [79] = 0x53, [80] = 0x54, [81] = 0x55, [82] = 0x52, [83] = 0x41,
    [87] = 0x67, [88] = 0x6F,                     /* F11 F12 */
    [96] = 0x4C,                                  /* keypad Enter */
    [97] = 0x3B,                                  /* Right Control */
    [98] = 0x4B,                                  /* keypad / */
    [100] = 0x3A,                                 /* Right Alt = Option */
    [102] = 0x73, [103] = 0x7E, [104] = 0x74,     /* Home Up PageUp */
    [105] = 0x7B, [106] = 0x7C,                   /* Left Right */
    [107] = 0x77, [108] = 0x7D, [109] = 0x79,     /* End Down PageDown */
    [110] = 0x72,                                 /* Insert = Help */
    [111] = 0x75,                                 /* Delete = Del (forward) */
    [113] = 0x4A, [114] = 0x49, [115] = 0x48,     /* Mute, Volume Down, Up */
    [116] = 0x7F,                                 /* Power */
    [117] = 0x51,                                 /* keypad = */
    [125] = 0x37, [126] = 0x37,                   /* Meta = Command */
    [183] = 0x69, [184] = 0x6B, [185] = 0x71,     /* F13 F14 F15 */
};

/* Event-record modifier bits (Inside Macintosh: Toolbox Essentials) */
enum {
    kModCmd = 0x0100, kModShift = 0x0200, kModAlphaLock = 0x0400,
    kModOption = 0x0800, kModControl = 0x1000
};

enum {
    kVKCommand = 0x37, kVKShift = 0x38, kVKCapsLock = 0x39,
    kVKOption = 0x3A, kVKControl = 0x3B
};

/* KeyMap low-memory global */
#define KEYMAP ((volatile uint8_t *)0x174)

static uint16_t modifiers;    /* event-record modifier bits held */
static uint32_t dead_state;   /* KeyTranslate dead-key state */

static int is_down(int vk) { return (KEYMAP[vk >> 3] >> (vk & 7)) & 1; }

static void set_key(int vk, int down)
{
    if (down)
        KEYMAP[vk >> 3] |= (uint8_t)(1 << (vk & 7));
    else
        KEYMAP[vk >> 3] &= (uint8_t)~(1 << (vk & 7));
}

static uint16_t modifier_bit(int vk)
{
    switch (vk) {
    case kVKCommand:  return kModCmd;
    case kVKShift:    return kModShift;
    case kVKCapsLock: return kModAlphaLock;
    case kVKOption:   return kModOption;
    case kVKControl:  return kModControl;
    }
    return 0;
}

/*
 * Auto-repeat. The Event Manager makes autoKey events itself when the
 * key that posted the last keyDown is still held: it compares Ticks
 * with KeyTime against KeyThresh/KeyRepThresh (Keyboard control panel)
 * and repeats KeyLast. A keyboard driver only has to record the key in
 * KeyLast and the time in KeyTime on keyDown and clear KeyLast when
 * that key goes up (Inside Macintosh: Macintosh Toolbox Essentials,
 * Event Manager; low-memory globals KeyLast $184 word, KeyTime $186
 * long, Ticks $16A long).
 */
#define LM_TICKS    (*(volatile uint32_t *)0x16A)
#define LM_KEYLAST  (*(volatile uint16_t *)0x184)
#define LM_KEYTIME  (*(volatile uint32_t *)0x186)

static int repeat_vk = -1;   /* key whose message is in KeyLast */

/*
 * Translate a key with the current 'KCHR'. Key-down uses the persistent
 * dead-key state so that accents compose (Option-E then E gives é); key-up
 * uses a scratch state so releasing a key never disturbs a pending accent.
 * Returns KeyTranslate's result: up to two characters, low byte last.
 */
static UInt32 translate(int vk, int up)
{
    Ptr kchr = (Ptr)GetScriptManagerVariable(ENCORE_smKCHRCache);
    UInt32 scratch = 0;

    if (kchr == NULL)
        return 0;
    return KeyTranslate(kchr, (UInt16)((modifiers & 0xFF00) | (up ? 0x80 : 0) | vk),
                        up ? &scratch : &dead_state);
}

static void post_key(short what, int vk, uint8_t ch)
{
    EvQEl *q = NULL;
    long message = ((long)vk << 8) | ch;

    PPostEvent(what, message, &q);
    if (q)
        q->evtQModifiers = modifiers;
    if (what == keyDown) {
        LM_KEYLAST = (uint16_t)message;
        LM_KEYTIME = LM_TICKS;
        repeat_vk = vk;
    }
}

/* ---- startup keys ---- */

/* Name Registry (Inside Macintosh: Designing PCI Cards and Drivers for
 * Power Macintosh Computers), in NameRegistryLib */
OSStatus RegistryCStrEntryLookup(const RegEntryID *searchPointID,
                                 const char *pathName, RegEntryID *foundEntry);
OSStatus RegistryPropertyGetSize(const RegEntryID *entryID,
                                 const char *propertyName,
                                 RegPropertyValueSize *propertySize);

static const struct { const char *name; uint8_t vk; } startup_names[] = {
    {"shift", kVKShift}, {"command", kVKCommand}, {"option", kVKOption},
    {"control", kVKControl}, {"space", 0x31},
    {"c", 0x08}, {"d", 0x02}, {"n", 0x2D}, {"p", 0x23}, {"r", 0x0F},
    {"t", 0x11}, {"v", 0x09}, {"x", 0x07}, {"z", 0x06},
};
static uint8_t startup_held[8];
static int startup_count;
static AbsoluteTime startup_deadline;

static void startup_assert(void)
{
    int i;
    for (i = 0; i < startup_count; i++) {
        set_key(startup_held[i], 1);
        modifiers |= modifier_bit(startup_held[i]);
    }
}

static int abs_before(AbsoluteTime a, AbsoluteTime b)
{
    return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo);
}

/* secondary interrupt: hold the keys again, re-arm until released */
static OSStatus startup_timer(void *p1, void *p2)
{
    TimerID id;
    AbsoluteTime next;
    (void)p1; (void)p2;
    if (!startup_count) return noErr;
    if (!abs_before(UpTime(), startup_deadline)) {
        KeyStartupRelease();
        return noErr;
    }
    startup_assert();
    next = AddAbsoluteToAbsolute(UpTime(), DurationToAbsolute(100));
    SetInterruptTimer(&next, startup_timer, NULL, &id);
    return noErr;
}

static int name_eq(const char *a, int alen, const char *b)
{
    int i;
    for (i = 0; i < alen && b[i]; i++) {
        char c = a[i];
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c != b[i]) return 0;
    }
    return i == alen && b[i] == 0;
}

void KeyStartupInit(void)
{
    RegEntryID chosen;
    char keys[64];
    RegPropertyValueSize size = 0;
    int i, j;

    OSStatus err = RegistryCStrEntryLookup(NULL, "Devices:device-tree:chosen", &chosen);
    printf("Startup keys: chosen lookup %d\n", (int)err);
    if (err != noErr)
        return;
    err = RegistryPropertyGetSize(&chosen, "encoreos,startup-keys", &size);
    printf("Startup keys: property %d size %d\n", (int)err, (int)size);
    if (err == noErr &&
            size > 0 && size < sizeof keys &&
            RegistryPropertyGet(&chosen, "encoreos,startup-keys", keys, &size) == noErr) {
        keys[size] = 0;
        for (i = 0; keys[i]; ) {
            while (keys[i] == ' ' || keys[i] == ',') i++;
            j = i;
            while (keys[j] && keys[j] != ' ' && keys[j] != ',') j++;
            if (j > i) {
                unsigned k;
                for (k = 0; k < sizeof startup_names / sizeof startup_names[0]; k++) {
                    if (!name_eq(keys + i, j - i, startup_names[k].name)) continue;
                    if (startup_count < (int)sizeof startup_held) {
                        int vk = startup_names[k].vk;
                        startup_held[startup_count++] = (uint8_t)vk;
                        set_key(vk, 1);
                        modifiers |= modifier_bit(vk);
                    }
                    break;
                }
            }
            i = j;
        }
    }
    RegistryEntryIDDispose(&chosen);
    if (startup_count) {
        TimerID id;
        AbsoluteTime next = AddAbsoluteToAbsolute(UpTime(), DurationToAbsolute(100));
        startup_deadline = AddAbsoluteToAbsolute(UpTime(), DurationToAbsolute(15000));
        SetInterruptTimer(&next, startup_timer, NULL, &id);
    }
}

void KeyStartupRelease(void)
{
    int i;
    for (i = 0; i < startup_count; i++) {
        int vk = startup_held[i];
        set_key(vk, 0);
        modifiers &= (uint16_t)~modifier_bit(vk);
    }
    startup_count = 0;
}

/* ---- keys that only show in KeyMap ---- */

enum { kLatchMs = 260 };

static int is_latched_key(int vk) { return vk == 0x7F || (vk >= 0x48 && vk <= 0x4A); }

static uint32_t latch_serial[128];   /* counts presses, so that a timer from an
                                        earlier tap leaves a newer press alone */
static uint8_t latch_down[128];

/* secondary interrupt, kLatchMs after the press; p1 is the press's number
   (25 bits) and the key (7 bits) */
static OSStatus latch_timer(void *p1, void *p2)
{
    int vk = (int)((uint32_t)p1 & 127);
    (void)p2;
    if ((latch_serial[vk] << 7) == ((uint32_t)p1 & ~127UL)) {
        latch_serial[vk]++;                     /* the time is over */
        if (!latch_down[vk]) set_key(vk, 0);
    }
    return noErr;
}

static void latched_key(int vk, int down)
{
    latch_down[vk] = (uint8_t)down;
    if (down) {
        TimerID id;
        AbsoluteTime when = AddAbsoluteToAbsolute(UpTime(), DurationToAbsolute(kLatchMs));
        uint32_t serial = latch_serial[vk] = (latch_serial[vk] | 1) + 2;    /* odd: running */
        set_key(vk, 1);
        if (SetInterruptTimer(&when, latch_timer, (void *)(serial << 7 | (uint32_t)vk), &id) != noErr)
            latch_serial[vk]++;
    } else if (!(latch_serial[vk] & 1)) {
        set_key(vk, 0);                         /* held longer than kLatchMs */
    }                                           /* else the timer clears it */
}

void KeyEvent(int code, int value)
{
    int vk, up;
    uint16_t bit;

    if (startup_count) KeyStartupRelease();

    if (code < 0 || code > 255 || value == 2)  /* 2 = host auto-repeat */
        return;
    vk = linux_to_mac[code];
    if (vk == 0xFF)
        return;
    up = (value == 0);

    if (is_latched_key(vk)) {
        latched_key(vk, !up);
        return;
    }

    bit = modifier_bit(vk);
    if (bit) {
        if (vk == kVKCapsLock) {
            /* Caps Lock locks: toggle on press, as the Mac key does. */
            if (!up) {
                modifiers ^= kModAlphaLock;
                set_key(vk, (modifiers & kModAlphaLock) != 0);
            }
        } else {
            set_key(vk, !up);
            if (up) modifiers &= (uint16_t)~bit; else modifiers |= bit;
        }
        return;    /* modifier keys alone post no events */
    }

    if (up && !is_down(vk))
        return;
    set_key(vk, !up);

    if (up) {
        if (vk == repeat_vk) {      /* stop the Event Manager repeating it */
            LM_KEYLAST = 0;
            repeat_vk = -1;
        }
        post_key(keyUp, vk, (uint8_t)translate(vk, 1));
        return;
    }

    {
        UInt32 r = translate(vk, 0);
        uint8_t first = (uint8_t)(r >> 16), last = (uint8_t)r;

        /*
         * A dead key (Option-E, Option-U, ...) gives no character: post
         * nothing, KeyTranslate keeps the accent in dead_state. A key that
         * cannot take the accent gives two characters (the accent, then the
         * key); post both so no keystroke is lost.
         */
        if (last == 0 && dead_state != 0)
            return;
        if (first)
            post_key(keyDown, vk, first);
        post_key(keyDown, vk, last);
    }
}
