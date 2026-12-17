/*
 * EncoreOS clean-room compatibility declarations for building the
 * classicvirtio PowerPC drivers against Retro68's Multiversal interfaces.
 *
 * Written by Techniix from Apple's published documentation: "Designing
 * PCI Cards and Drivers for Power Macintosh Computers" (Driver Services
 * Library, Name Registry, native driver families) and "Inside Macintosh"
 * (low-memory globals). Not derived from Apple's Universal Interfaces
 * header files. Only what the drivers EncoreOS builds need is declared.
 * The functions are in DriverServicesLib / NameRegistryLib, whose PEF
 * import stubs Retro68 already ships.
 */
#ifndef ENCORE_CLASSICVIRTIO_COMPAT_H
#define ENCORE_CLASSICVIRTIO_COMPAT_H

#include <MacTypes.h>
#include <Devices.h>
#include <NameRegistry.h>

/* ---- Native driver I/O entry point (Driver Services) ---- */
typedef SInt16 DriverRefNum;
typedef struct OpaqueIOCommandID *IOCommandID;
typedef UInt32 IOCommandCode;
enum {
    kOpenCommand = 0, kCloseCommand = 1, kReadCommand = 2, kWriteCommand = 3,
    kControlCommand = 4, kStatusCommand = 5, kKillIOCommand = 6,
    kInitializeCommand = 7, kFinalizeCommand = 8, kReplaceCommand = 9,
    kSupersededCommand = 10, kSuspendCommand = 11, kResumeCommand = 12
};
typedef UInt32 IOCommandKind;
enum {
    kSynchronousIOCommandKind = 0x00000001,
    kAsynchronousIOCommandKind = 0x00000002,
    kImmediateIOCommandKind = 0x00000004
};

/* Native driver service type for drivers outside the standard families */
enum { kNdrvTypeIsGeneric = 'genr' };

typedef struct EncoreDriverInitInfo {
    DriverRefNum refNum;
    RegEntryID deviceEntry;
} EncoreDriverInitInfo;

typedef union IOCommandContents {
    ParmBlkPtr pb;
    EncoreDriverInitInfo *initialInfo;
    void *finalInfo;
    void *replaceInfo;
    void *supersededInfo;
} IOCommandContents;

#ifdef __cplusplus
extern "C" {
#endif
OSErr IOCommandIsComplete(IOCommandID theID, OSErr theResult);

/* ---- Driver information (Device Manager, native drivers) ---- */
typedef UInt16 UnitNumber;
typedef UInt32 DriverOpenCount;
typedef UInt16 DriverFlags;
typedef OSStatus (*DriverEntryPointPtr)(AddressSpaceID spaceID, IOCommandID cmdID,
                                        IOCommandContents contents,
                                        IOCommandCode code, IOCommandKind kind);
OSErr GetDriverInformation(DriverRefNum refNum, UnitNumber *unitNum,
                           DriverFlags *flags, DriverOpenCount *count,
                           StringPtr name, RegEntryID *driverEntry,
                           CFragSystem7Locator *driverLoadLocation,
                           CFragConnectionID *fragmentConnID,
                           DriverEntryPointPtr *fragmentMain,
                           DriverDescription *driverDesc);

/* ---- Name Registry search ---- */
enum { kRegIterSubTrees = 5 };   /* RegEntryIterationOp: whole subtree */
OSStatus RegistryEntrySearch(RegEntryIter *cookie,
                             RegEntryIterationOp relationship,
                             RegEntryID *foundEntry, Boolean *done,
                             const RegPropertyName *propertyName,
                             const void *propertyValue,
                             RegPropertyValueSize propertySize);
#ifdef __cplusplus
}
#endif

/* ---- Low-memory globals (Inside Macintosh: Imaging With QuickDraw,
 *      cursor and mouse globals). Written directly at their documented
 *      addresses. ---- */
#define ENCORE_LM(type, addr) (*(volatile type *)(addr))
static inline void LMSetMouseTemp(Point p)          { ENCORE_LM(Point, 0x828) = p; }
static inline void LMSetRawMouseLocation(Point p)   { ENCORE_LM(Point, 0x82C) = p; }
static inline void LMSetCursorNew(UInt8 v)          { ENCORE_LM(UInt8, 0x8CE) = v; }
static inline void LMSetMouseButtonState(UInt8 v)   { ENCORE_LM(UInt8, 0x172) = v; }

#endif
