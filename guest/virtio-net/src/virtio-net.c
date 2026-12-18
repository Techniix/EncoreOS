/*
 * EncoreOS virtio-net Open Transport driver: the virtio device side.
 *
 * The DLPI/STREAMS side is SheepShaver's Ethernet driver
 * (sheepshaver/ether.cpp), which expects a few "add-on" hooks to reach the
 * network: AO_get_ethernet_address, AO_transmit_packet,
 * AO_enable/disable_multicast, and ether_dispatch_packet for received
 * frames. This file provides them on top of classicvirtio's PCI transport
 * and virtqueue code (MIT, Elliot Nunn).
 *
 * Virtio-net (virtio 1.0 spec, section 5.1): queue 0 receives, queue 1
 * transmits. Every buffer starts with a 12-byte struct virtio_net_hdr
 * (VERSION_1 always includes num_buffers). We negotiate only MAC and
 * VERSION_1: no checksum offload, no TSO, no mergeable buffers, so every
 * frame fits one 2 KiB buffer. Multicast filtering is left to the DLPI
 * layer: without the control queue the device passes all multicast.
 *
 * Received frames are handed to Open Transport from a secondary interrupt
 * handler (the virtio interrupt runs at primary interrupt level, where
 * STREAMS calls are not allowed), bracketed by OTEnterInterrupt and
 * OTLeaveInterrupt as Open Transport requires for interrupt-time callers.
 *
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <CodeFragments.h>
#include <DriverServices.h>
#include <MacMemory.h>
#include <NameRegistry.h>

#include "allocator.h"
#include "cleanup.h"
#include "device.h"
#include "interruptmask.h"
#include "log.h"
#include "printf.h"
#include "transport.h"
#include "virtqueue.h"

#define RXQ 0
#define TXQ 1
#define BUFSIZE 2048
#define HDRLEN 12
#define NRX 32          /* receive buffers (16 pages) */
#define NTX 32          /* transmit buffers (16 pages) */
#define MAXFRAME 1514   /* Ethernet frame without FCS */

#define VIRTIO_NET_F_MAC 5

/* glue.cpp: C entry points into the C++ DLPI code */
void glue_dispatch_packet(uint32_t p, uint32_t size);
void glue_ot_enter_interrupt(void);
void glue_ot_leave_interrupt(void);

static bool up;
static uint8_t mac[6];

static uint8_t *rxbuf, *txbuf;
static uint32_t rxphys[NRX * BUFSIZE / 4096], txphys[NTX * BUFSIZE / 4096];
static volatile uint32_t rxlen[NRX], txlen[NTX];
static int nrx, ntx;              /* buffers actually usable (queue sizes) */

static volatile uint32_t txfree;  /* bit i set: transmit buffer i is free */

/* Received buffers waiting for the secondary handler: a ring of indexes. */
static volatile uint8_t pending[NRX];
static volatile uint32_t pend_head, pend_tail;
static volatile bool secondary_queued;

int32_t num_tx_dropped_full;      /* statistics, readable in a debugger */

static uint32_t phys_of(uint32_t *phys, int i)
{
	return phys[(i * BUFSIZE) / 4096] + (i * BUFSIZE) % 4096;
}

static void rx_queue(int i)
{
	QSend(RXQ, 0, 1,
		(uint32_t []){phys_of(rxphys, i)},
		(uint32_t []){BUFSIZE},
		&rxlen[i], false);
}

static OSStatus rx_secondary(void *p1, void *p2)
{
	secondary_queued = false;
	glue_ot_enter_interrupt();
	while (pend_tail != pend_head) {
		int i = pending[pend_tail % NRX];
		uint32_t len = rxlen[i];
		pend_tail++;
		if (len > HDRLEN && len - HDRLEN <= MAXFRAME)
			glue_dispatch_packet((uint32_t)(rxbuf + i * BUFSIZE + HDRLEN), len - HDRLEN);
		rx_queue(i);
	}
	glue_ot_leave_interrupt();
	return noErr;
}

/* Primary interrupt level (classicvirtio transport) */
void DNotified(uint16_t q, volatile uint32_t *retlen)
{
	if (q == RXQ) {
		int i = retlen - rxlen;
		pending[pend_head % NRX] = (uint8_t)i;
		pend_head++;
		if (!secondary_queued) {
			secondary_queued = true;
			QueueSecondaryInterruptHandler(rx_secondary, NULL, NULL, NULL);
		}
	} else if (q == TXQ) {
		int i = retlen - txlen;
		txfree |= 1u << i;
	}
}

void DConfigChange(void)
{
}

bool NetDeviceInit(void *regEntry)
{
	if (up) return true;

	InitLog();
	sprintf(LogPrefix, "Net ");

	if (!VInitEntry((const RegEntryID *)regEntry)) {
		printf("Transport layer failure\n");
		return false;
	}

	if (VGetDevFeature(VIRTIO_NET_F_MAC))
		VSetFeature(VIRTIO_NET_F_MAC, true);

	if (!VFeaturesOK()) {
		printf("Feature negotiation failure\n");
		goto fail;
	}

	rxbuf = AllocPages(NRX * BUFSIZE / 4096, rxphys);
	txbuf = AllocPages(NTX * BUFSIZE / 4096, txphys);
	if (rxbuf == NULL || txbuf == NULL) {
		printf("Memory allocation failure\n");
		goto fail;
	}
	RegisterCleanupVoidPtr(FreePages, rxbuf);
	RegisterCleanupVoidPtr(FreePages, txbuf);
	memset(txbuf, 0, NTX * BUFSIZE);   /* all-zero virtio_net_hdr in each */

	if (VGetDevFeature(VIRTIO_NET_F_MAC)) {
		memcpy(mac, VConfig, 6);
	} else {
		/* locally administered address; should not happen with QEMU */
		static const uint8_t fallback[6] = {0x02, 0x00, 0x45, 0x4e, 0x43, 0x01};
		memcpy(mac, fallback, 6);
	}

	VDriverOK();

	nrx = QInit(RXQ, NRX);
	ntx = QInit(TXQ, NTX);
	if (nrx == 0 || ntx == 0) {
		printf("Virtqueue layer failure\n");
		goto fail;
	}
	if (nrx > NRX) nrx = NRX;
	if (ntx > NTX) ntx = NTX;
	txfree = (ntx == 32) ? 0xffffffffu : ((1u << ntx) - 1);

	for (int i = 0; i < nrx; i++)
		rx_queue(i);

	printf("Ready, MAC %02x:%02x:%02x:%02x:%02x:%02x, %d rx and %d tx buffers\n",
		mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], nrx, ntx);
	up = true;
	return true;
fail:
	VFail();
	Cleanup();
	return false;
}

void NetDeviceStop(void)
{
	if (!up) return;
	up = false;
	Cleanup();          /* resets the device, removes the interrupt, frees memory */
}

/* ---- hooks for the SheepShaver DLPI code (via glue.cpp) ---- */

void net_get_ethernet_address(uint32_t addr)
{
	memcpy((void *)addr, mac, 6);
}

void net_enable_multicast(uint32_t addr)
{
}

void net_disable_multicast(uint32_t addr)
{
}

/* mp is an mblk_t chain: b_next at +0, b_cont at +8, b_rptr at +12,
 * b_wptr at +16 (the layout ether.h's ether_msgb_to_buffer uses). */
void net_transmit_packet(uint32_t mp)
{
	int i;
	uint8_t *p;
	uint32_t len = 0;
	short sr;

	if (!up) return;
	sr = DisableInterrupts();   /* txfree is also changed at interrupt time */
	if (txfree == 0) {
		ReenableInterrupts(sr);
		num_tx_dropped_full++;
		return;
	}
	i = __builtin_ctz(txfree);
	txfree &= ~(1u << i);
	ReenableInterrupts(sr);

	p = txbuf + i * BUFSIZE + HDRLEN;
	while (mp) {
		uint32_t rptr = *(uint32_t *)(mp + 12), wptr = *(uint32_t *)(mp + 16);
		uint32_t n = wptr - rptr;
		if (len + n > MAXFRAME) n = MAXFRAME - len;
		memcpy(p + len, (void *)rptr, n);
		len += n;
		mp = *(uint32_t *)(mp + 8);
	}
	if (len < 60) {     /* pad to the Ethernet minimum */
		memset(p + len, 0, 60 - len);
		len = 60;
	}

	QSend(TXQ, 1, 0,
		(uint32_t []){phys_of(txphys, i)},
		(uint32_t []){HDRLEN + len},
		&txlen[i], false);
}

/* ---- Mac OS helpers for the DLPI code ---- */

uint32_t FindLibSymbol(const char *lib, const char *sym)
{
	CFragConnectionID conn = 0;
	Ptr main_addr = NULL, sym_addr = NULL;
	Str255 err;
	CFragSymbolClass cls;

	if (GetSharedLibrary((ConstStr63Param)lib, kPowerPCCFragArch, kReferenceCFrag,
			&conn, &main_addr, err) != noErr)
		return 0;
	if (FindSymbol(conn, (ConstStr255Param)sym, &sym_addr, &cls) != noErr)
		return 0;
	return (uint32_t)sym_addr;
}

uint32_t Mac_sysalloc(uint32_t size)
{
	return (uint32_t)PoolAllocateResident(size, true);
}

void Mac_sysfree(uint32_t addr)
{
	PoolDeallocate((void *)addr);
}
