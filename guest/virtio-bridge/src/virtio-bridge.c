/* SPDX-License-Identifier: MIT */
/*
 * EncoreOS: the Encore Bridge transport for Mac OS 9, a byte stream to
 * encored over a virtio console (virtio-serial port 0).
 *
 * The design names virtio-vsock; a virtio console needs no host kernel
 * module (vhost-vsock), is available in every QEMU, and a single stream
 * suits the Bridge, whose messages carry ids (docs/PROJECT.md decision).
 * macrt gives the machine its own virtio-serial device with one console
 * port whose chardev is encored's socket.
 *
 * The driver is ".EncoreBridge", opened at load: PBWrite sends bytes,
 * PBRead waits for bytes (with a timeout). Built on classicvirtio's
 * transport and virtqueues (MIT, Elliot Nunn), like EncoreOS's sound and
 * network drivers. Queue 0 receives (eight 512-byte buffers kept posted),
 * queue 1 transmits from one page.
 */
#include <Devices.h>
#include <DriverServices.h>
#include <Events.h>
#include <Types.h>

#include <string.h>

#include "allocator.h"
#include "cleanup.h"
#include "device.h"
#include "interruptmask.h"
#include "printf.h"
#include "transport.h"
#include "virtqueue.h"

enum { RXBUFS = 8, RXSIZE = 512, RING = 65536 };

static uint8_t *rxpage, *txpage;
static uint32_t prxpage, ptxpage;
static volatile uint32_t rxlens[RXBUFS];
static volatile uint8_t ring[RING];
static volatile uint32_t ring_head, ring_tail;   /* head: written by interrupts */
static volatile uint32_t txlen, txdone;

DriverDescription TheDriverDescription = {
	kTheDescriptionSignature,
	kInitialDriverDescriptor,
	{"\x0cpci1af4,1043", {0x00, 0x10, 0x80, 0x00}},
	{kDriverIsLoadedUponDiscovery | kDriverIsOpenedUponLoad, "\x0d.EncoreBridge"},
	{1, {{kServiceCategoryNdrvDriver, kNdrvTypeIsGeneric, {0x00, 0x10, 0x80, 0x00}}}}
};

static void postRx(int i)
{
	QSend(0, 0, 1, (uint32_t []){prxpage + RXSIZE * i}, (uint32_t []){RXSIZE}, &rxlens[i], false);
}

int DriverStart(short refNum)
{
	InitLog();
	sprintf(LogPrefix, "Bridge(%d) ", refNum);
	if (!VInit(refNum)) goto fail;
	rxpage = AllocPages(1, &prxpage);
	txpage = AllocPages(1, &ptxpage);
	if (!rxpage || !txpage) goto fail;
	if (!VFeaturesOK()) goto fail;          /* no MULTIPORT: port 0 only */
	VDriverOK();
	if (QInit(0, RXBUFS) == 0 || QInit(1, 4) == 0) goto fail;
	for (int i = 0; i < RXBUFS; i++) postRx(i);
	printf("Ready\n");
	return noErr;
fail:
	printf("start failed\n");
	VFail();
	return openErr;
}

int DriverStop(void) { return noErr; }

/* completions, at interrupt time */
void DNotified(uint16_t q, volatile uint32_t *retlen)
{
	if (q == 1) {                           /* transmit finished */
		txdone = 1;
		return;
	}
	if (q != 0) return;
	int i = retlen - rxlens;
	uint32_t n = *retlen;
	for (uint32_t k = 0; k < n; k++) {
		uint32_t next = (ring_head + 1) % RING;
		if (next == ring_tail) break;           /* full: drop (encored never sends that much unasked) */
		ring[ring_head] = rxpage[RXSIZE * i + k];
		ring_head = next;
	}
	postRx(i);
}

void DConfigChange(void) {}

int DriverWrite(IOParam *pb)
{
	const uint8_t *src = (const uint8_t *)pb->ioBuffer;
	pb->ioActCount = 0;
	while (pb->ioActCount < pb->ioReqCount) {
		uint32_t n = pb->ioReqCount - pb->ioActCount;
		if (n > 4096) n = 4096;
		memcpy(txpage, src + pb->ioActCount, n);
		/* not QSend's own wait: it waits for a non-zero used length, and
		   the device reports 0 for a buffer it only reads, so it never
		   returned. Wait for the completion here instead. */
		txdone = 0;
		QSend(1, 1, 0, (uint32_t []){ptxpage}, (uint32_t []){n}, &txlen, false);
		uint32_t deadline = TickCount() + 600;
		while (!txdone)
			if (TickCount() > deadline) return writErr;
		pb->ioActCount += n;
	}
	return noErr;
}

/* wait for the requested bytes; give up after 10 s (encored not running) */
int DriverRead(IOParam *pb)
{
	uint8_t *dst = (uint8_t *)pb->ioBuffer;
	uint32_t deadline = TickCount() + 600;
	pb->ioActCount = 0;
	while (pb->ioActCount < pb->ioReqCount) {
		if (ring_tail != ring_head) {
			dst[pb->ioActCount++] = ring[ring_tail];
			ring_tail = (ring_tail + 1) % RING;
			continue;
		}
		if (TickCount() > deadline) return readErr;
	}
	return noErr;
}

int DriverCtl(CntrlParam *pb) { (void)pb; return controlErr; }
int DriverStatus(CntrlParam *pb) { (void)pb; return statusErr; }
