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
 * Not done yet: auto-repeat (held keys post one keyDown), dead keys
 * across events, and the keypad/function keys' special cases beyond
 * what KeyTranslate gives.
 */

#include <Events.h>
#include <OSUtils.h>
#include <stdint.h>

/* Script Manager (Inside Macintosh: Text): Multiversal has no Script.h.
 * GetScriptManagerVariable is in InterfaceLib; selector 38 (smKCHRCache)
 * returns a pointer to the current 'KCHR' keyboard layout. */
long GetScriptManagerVariable(short selector);
#define ENCORE_smKCHRCache 38

#include "keyboard.h"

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

static uint8_t translate(int vk, int up)
{
    Ptr kchr = (Ptr)GetScriptManagerVariable(ENCORE_smKCHRCache);
    UInt32 r;

    if (kchr == NULL)
        return 0;
    r = KeyTranslate(kchr, (UInt16)((modifiers & 0xFF00) | (up ? 0x80 : 0) | vk),
                     &dead_state);
    return (uint8_t)(r & 0xFF);
}

void KeyEvent(int code, int value)
{
    int vk, up;
    uint16_t bit;
    EvQEl *q = NULL;

    if (code < 0 || code > 255 || value == 2)  /* 2 = host auto-repeat */
        return;
    vk = linux_to_mac[code];
    if (vk == 0xFF)
        return;
    up = (value == 0);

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
    {
        long message = ((long)vk << 8) | translate(vk, up);
        PPostEvent(up ? keyUp : keyDown, message, &q);
        if (q)
            q->evtQModifiers = modifiers;
    }
}
