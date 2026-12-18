/*
 * EncoreOS virtio-net Open Transport driver: module description and entry
 * points. Structure follows SheepShaver's guest-side Ethernet driver stub
 * (SheepShaver/src/EthernetDriver/Ethernet.cpp, (C) 1997-2008 Christian
 * Bauer and Marc Hellwig, GPL-2.0-or-later); entry points rewritten for
 * a real virtio-net device.
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "sysdeps.h"
#include "cpu_emulation.h"
/* ether.h declares SheepShaver's InitStreamModule/TerminateStreamModule,
 * which build.sh renames; the exported entry points below are ours. */
#define InitStreamModule SheepInitStreamModule
#define TerminateStreamModule SheepTerminateStreamModule
#include "ether.h"
#undef InitStreamModule
#undef TerminateStreamModule
#include "ether_defs.h"
#include "debug.h"

/* virtio-net.c (C) */
extern "C" {
bool NetDeviceInit(void *regEntry);
void NetDeviceStop(void);
void net_get_ethernet_address(uint32 addr);
void net_enable_multicast(uint32 addr);
void net_disable_multicast(uint32 addr);
void net_transmit_packet(uint32 mp);
}

/* SheepShaver's "add-on" hooks (C++ linkage, declared in ether.h) */
void AO_get_ethernet_address(uint32 addr) { net_get_ethernet_address(addr); }
void AO_enable_multicast(uint32 addr) { net_enable_multicast(addr); }
void AO_disable_multicast(uint32 addr) { net_disable_multicast(addr); }
void AO_transmit_packet(uint32 mp) { net_transmit_packet(mp); }

/* C entry points into the DLPI code, for virtio-net.c */
extern "C" {
void glue_dispatch_packet(uint32 p, uint32 size) { ether_dispatch_packet(p, size); }
void glue_ot_enter_interrupt(void) { OTEnterInterrupt(); }
void glue_ot_leave_interrupt(void) { OTLeaveInterrupt(); }
}

/* Driver description: an Open Transport ('otan') Ethernet DLPI driver for
 * the virtio-net PCI function. The name must match the device-tree node
 * name, which the EncoreOS loader uses to attach drivers. */
struct OTDriverDescription {
	uint32 driverDescSignature;
	uint32 driverDescVersion;
	char nameInfoStr[32];
	uint32 version;
	uint32 driverRuntime;
	char driverName[32];
	uint32 driverDescReserved[8];
	uint32 nServices;
	uint32 serviceCategory;
	uint32 serviceType;
	uint32 serviceVersion;
};

extern "C" OTDriverDescription TheDriverDescription;
OTDriverDescription TheDriverDescription = {
	0x6d74656a,                 /* 'mtej' */
	0,
	"\x0cpci1af4,1000",
	0x00108000,                 /* 0.1.0 final */
	4,                          /* kDriverIsUnderExpertControl */
	"\x04" "enet",
	{0, 0, 0, 0, 0, 0, 0, 0},
	1,
	0x6f74616e,                 /* 'otan' */
	0x000a0b01,                 /* Ethernet; Ethernet, IPX and 802.2 framing; DLPI */
	0x00108000,
};

struct ot_module_info {
	uint16 mi_idnum;
	const char *mi_idname;
	int32 mi_minpsz;
	int32 mi_maxpsz;
	uint32 mi_hiwat;
	uint32 mi_lowat;
};

/* The module name must equal the port's fModuleName, or Open Transport's
 * TCP/IP configurator gives up on the port (it checks this; AppleTalk does
 * not; Apple Technical Q&A NW49). For this PCI device the port name is
 * "pci1af4,1000": the driver's match name (nameInfoStr above), which is
 * also the node's "compatible" entry (the node's "name" is "virtio-net").
 * With another module name AppleTalk worked but TCP/IP opened the port,
 * probed it and closed it again. */
static ot_module_info module_information = {
	kEnetModuleID, "pci1af4,1000", 0, kEnetTSDU, 6000, 5000
};

typedef int (*putp_t)(queue_t *, mblk_t *);
typedef int (*srvp_t)(queue_t *);
typedef int (*openp_t)(queue_t *, void *, int, int, void *);
typedef int (*closep_t)(queue_t *, int, void *);

struct qinit {
	putp_t qi_putp;
	srvp_t qi_srvp;
	openp_t qi_qopen;
	closep_t qi_qclose;
	void *qi_qadmin;
	ot_module_info *qi_minfo;
	void *qi_mstat;
};

static qinit read_side = { NULL, ether_rsrv, ether_open, ether_close, NULL, &module_information, NULL };
static qinit write_side = { ether_wput, NULL, ether_open, ether_close, NULL, &module_information, NULL };

struct streamtab {
	qinit *st_rdinit, *st_wrinit, *st_muxrinit, *st_muxwinit;
};
static streamtab the_streamtab = { &read_side, &write_side, NULL, NULL };

struct install_info {
	streamtab *install_str;
	uint32 install_flags;
	uint32 install_sqlvl;
	char *install_buddy;
	void *ref_load;
	uint32 ref_count;
};

enum { kOTModIsDriver = 0x00000001, SQLVL_MODULE = 3 };

static install_info the_install_info = {
	&the_streamtab, kOTModIsDriver, SQLVL_MODULE, NULL, NULL, 0
};

extern "C" {
uint32 ValidateHardware(void *theID);
install_info *GetOTInstallInfo(void);
uint8 InitStreamModule(void *theID);
void TerminateStreamModule(void);
}

uint32 ValidateHardware(void *theID)
{
	return 0;                   /* the device is there: OT matched us to it */
}

install_info *GetOTInstallInfo(void)
{
	return &the_install_info;
}

/* theID is the Name Registry entry of our PCI function. Start the virtio
 * device first, so the DLPI layer can read the MAC address from it. */
uint8 InitStreamModule(void *theID)
{
	if (!NetDeviceInit(theID))
		return false;
	if (!SheepInitStreamModule(theID)) {
		NetDeviceStop();
		return false;
	}
	return true;
}

void TerminateStreamModule(void)
{
	SheepTerminateStreamModule();
	NetDeviceStop();
}
