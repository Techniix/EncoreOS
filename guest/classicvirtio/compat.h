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

/* Universal Interfaces' name for "compiling for the PowerPC runtime";
 * EncoreOS builds these drivers for PowerPC only. */
#ifndef GENERATINGCFM
#define GENERATINGCFM 1
#endif
#ifndef GENERATINGPOWERPC
#define GENERATINGPOWERPC 1
#endif

#include <Devices.h>
#include <MixedMode.h>

/* ---- Mixed Mode procedure-information macros ("Inside Macintosh:
 *      PowerPC System Software", Mixed Mode Manager). Field positions:
 *      calling convention bits 0-3, result size bits 4-5, stack
 *      parameters from bit 6 in 2-bit fields; register-based routines put
 *      the result register at bit 6 (5 bits) and parameters from bit 11
 *      in 5-bit fields (size in bits 0-1, register in bits 2-4). ---- */
#ifndef SIZE_CODE
#define SIZE_CODE(size) \
    (((size) == 4) ? 3 : (((size) == 2) ? 2 : (((size) == 1) ? 1 : 0)))
#endif
#ifndef RESULT_SIZE
#define RESULT_SIZE(sizeCode) ((ProcInfoType)(sizeCode) << 4)
#endif
#ifndef REGISTER_RESULT_LOCATION
#define REGISTER_RESULT_LOCATION(whichReg) ((ProcInfoType)(whichReg) << 6)
#endif
/* A routine descriptor for a native (PowerPC) procedure, callable from
 * 68k code through the Mixed Mode trap $AAFE: descriptor version 7, one
 * routine record, ISA PowerPC (1), flags "use native ISA" (4). */
#ifndef BUILD_ROUTINE_DESCRIPTOR
#define BUILD_ROUTINE_DESCRIPTOR(procInfo, procedure) {                \
    .goMixedModeTrap = 0xAAFE, .version = 7,                           \
    .routineDescriptorFlags = 0, .reserved1 = 0, .reserved2 = 0,       \
    .selectorInfo = 0, .routineCount = 0,                              \
    .routineRecords = { { .procInfo = (procInfo), .reserved1 = 0,      \
        .ISA = 1, .routineFlags = 4,                                   \
        .procDescriptor = (ProcPtr)(procedure),                        \
        .reserved2 = 0, .selector = 0 } } }
#endif
#ifndef REGISTER_ROUTINE_PARAMETER
#define REGISTER_ROUTINE_PARAMETER(whichParam, whichReg, sizeCode) \
    ((((ProcInfoType)(sizeCode)) | ((ProcInfoType)(whichReg) << 2)) \
     << (((whichParam) - 1) * 5 + 11))
#endif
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

/* ---- Code Fragment Manager types used by GetDriverInformation
 *      ("Mac OS Runtime Architectures", CFM locators) ---- */
typedef struct OpaqueCFragConnectionID *CFragConnectionID;
typedef struct CFragSystem7DiskFlatLocator {
    FSSpec *fileSpec; UInt32 offset; UInt32 length;
} CFragSystem7DiskFlatLocator;
typedef struct CFragSystem7MemoryLocator {
    LogicalAddress address; UInt32 length; Boolean inPlace;
    UInt8 reservedA; UInt16 reservedB;
} CFragSystem7MemoryLocator;
typedef struct CFragSystem7SegmentedLocator {
    FSSpec *fileSpec; OSType rsrcType; SInt16 rsrcID; UInt16 reservedA;
} CFragSystem7SegmentedLocator;
typedef struct CFragSystem7Locator {
    SInt32 where;
    UInt32 reserved;
    union {
        CFragSystem7DiskFlatLocator onDisk;
        CFragSystem7MemoryLocator inMemory;
        CFragSystem7SegmentedLocator inSegs;
    } u;
} CFragSystem7Locator;

/* ---- Driver Services memory calls (Designing PCI Cards and Drivers,
 *      "Memory Management Services") ---- */
typedef struct MemoryBlock {
    void *address;
    ByteCount count;
} MemoryBlock;
OSStatus LockMemory(void *address, ByteCount count);
OSStatus UnlockMemory(void *address, ByteCount count);
/* addresses: a logical range followed by room for the physical ranges */
OSStatus GetPhysical(void *addresses, unsigned long *physicalEntryCount);

/* ---- File System Manager (Inside Macintosh: Files, "File System
 *      Manager"; FCB flags byte and the HFS utility trap) ---- */
enum {
    fcbWriteMask = 0x01,        /* file open for writing */
    fcbResourceMask = 0x02,     /* this FCB is a resource fork */
    fcbWriteLockedMask = 0x04,
    fcbSharedWriteMask = 0x10,
    fcbFileLockedMask = 0x20,
    fcbOwnClumpMask = 0x40,
    fcbModifiedMask = 0x80
};
#ifndef _HFSUtilDispatch
#define _HFSUtilDispatch 0xA824 /* UTLocateFCB, UTIndexFCB, ... selectors */
#endif

/* File Manager result code (Inside Macintosh: Files) */
#ifndef notAFileErr
enum { notAFileErr = -1302 };
#endif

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
#pragma GCC diagnostic push
/* GCC can't tell a fixed low-memory address from an out-of-bounds pointer */
#pragma GCC diagnostic ignored "-Warray-bounds"
#define ENCORE_LM(type, addr) (*(volatile type *)(addr))
static inline void LMSetMouseTemp(Point p)          { ENCORE_LM(Point, 0x828) = p; }
static inline void LMSetRawMouseLocation(Point p)   { ENCORE_LM(Point, 0x82C) = p; }
static inline void LMSetCursorNew(UInt8 v)          { ENCORE_LM(UInt8, 0x8CE) = v; }
static inline void LMSetMouseButtonState(UInt8 v)   { ENCORE_LM(UInt8, 0x172) = v; }
#pragma GCC diagnostic pop

#endif
