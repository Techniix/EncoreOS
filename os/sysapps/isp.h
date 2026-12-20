/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * InputSprocket (Apple Game Sprockets), the low-level device calls that
 * Game Controllers uses. Retro68's interfaces have no InputSprocket header;
 * these are declared from the documented API (Apple Game Sprockets Guide,
 * "InputSprocket Reference") and linked from InputSprocketLib.
 */
#ifndef ENCOREOS_ISP_H
#define ENCOREOS_ISP_H

#include <Multiverse.h>

typedef struct OpaqueISpDeviceReference *ISpDeviceReference;
typedef struct OpaqueISpElementReference *ISpElementReference;
typedef struct OpaqueISpElementListReference *ISpElementListReference;
typedef OSType ISpDeviceClass;
typedef OSType ISpElementKind;
typedef OSType ISpElementLabel;

typedef struct {
    Str63 deviceName;
    Str63 theManufacturer;
    NumVersion versNumber;
    OSType creator;
    ISpDeviceClass theDeviceClass;
    OSType theDeviceIdentifier;
    UInt32 permanentID;
    UInt32 flags;
    UInt32 permanentIDExtend;
    UInt32 reserved2, reserved3;
} ISpDeviceDefinition;

typedef struct {
    ISpElementLabel theLabel;
    ISpElementKind theKind;
    Str63 theString;
    UInt32 reserved1, reserved2;
} ISpElementInfo;

enum {
    /* element kinds */
    kISpElementKind_Button = 'butn',
    kISpElementKind_DPad = 'dpad',
    kISpElementKind_Axis = 'axis',
    kISpElementKind_Delta = 'dlta',
    /* device classes */
    kISpDeviceClass_Joystick = 'joys',
    kISpDeviceClass_Gamepad = 'gmpd',
    kISpDeviceClass_Keyboard = 'keyd',
    kISpDeviceClass_Mouse = 'mous',
    /* d-pad states */
    kISpPadIdle = 0, kISpPadLeft, kISpPadUpLeft, kISpPadUp, kISpPadUpRight,
    kISpPadRight, kISpPadDownRight, kISpPadDown, kISpPadDownLeft
};

/* an axis is 0 .. 0xFFFFFFFF, centre 0x7FFFFFFF */
#define kISpAxisMinimum 0x00000000UL
#define kISpAxisMiddle 0x7FFFFFFFUL
#define kISpAxisMaximum 0xFFFFFFFFUL

extern NumVersion ISpGetVersion(void);
extern OSStatus ISpStartup(void);
extern OSStatus ISpShutdown(void);
extern OSStatus ISpTickle(void);
extern OSStatus ISpDevices_Extract(UInt32 inBufferCount, UInt32 *outCount, ISpDeviceReference *buffer);
extern OSStatus ISpDevices_Activate(UInt32 inDeviceCount, ISpDeviceReference *inDevices);
extern OSStatus ISpDevice_GetDefinition(ISpDeviceReference inDevice, UInt32 inBuflen,
                                        ISpDeviceDefinition *outStruct);
extern OSStatus ISpDevice_GetElementList(ISpDeviceReference inDevice, ISpElementListReference *outList);
extern OSStatus ISpElementList_Extract(ISpElementListReference inList, UInt32 inBufferCount,
                                       UInt32 *outCount, ISpElementReference *buffer);
extern OSStatus ISpElement_GetInfo(ISpElementReference inElement, ISpElementInfo *outInfo);
extern OSStatus ISpElement_GetSimpleState(ISpElementReference inElement, UInt32 *outState);

#endif
