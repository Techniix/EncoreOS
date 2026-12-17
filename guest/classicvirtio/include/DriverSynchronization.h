/*
 * EncoreOS clean-room declarations (Techniix), written from Apple's
 * published documentation ("Designing PCI Cards and Drivers for Power
 * Macintosh Computers", Driver Services Library). Not Apple's header.
 * The functions live in DriverServicesLib; Retro68 ships its import stub.
 */
#ifndef ENCORE_DRIVERSYNCHRONIZATION_H
#define ENCORE_DRIVERSYNCHRONIZATION_H
#include <MacTypes.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Make all preceding loads and stores to I/O complete before later ones. */
void SynchronizeIO(void);
#ifdef __cplusplus
}
#endif
#endif
