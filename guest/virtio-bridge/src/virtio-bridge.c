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
 *
 * PBWrite and PBRead run with the Toolbox waiting on them, so neither may
 * wait long. When encored is not there (not started yet, restarting) the
 * device does not take transmit buffers, and the page stays the device's:
 * PBWrite then gives up after two seconds and later writes fail at once
 * until that transmit completes, instead of each waiting again and
 * reusing a page the device may still read.
 *
 * While nothing is connected to the console, QEMU takes what is sent and
 * drops it, so writes succeed and every reply wait ran its full ten
 * seconds: with the Control Strip modules, Linux Windows and an open
 * program each asking, Mac OS stood still for a minute and more when
 * encored was missing. A read that times out with nothing received marks
 * the host quiet; while it is, reads give up after half a second. The
 * first byte from the host ends that.
 *
 * Control call kBridgeFlush (csCode 0x4246, "BF"; 1 is KillIO's) drops
 * received bytes not read yet.
 * EncoreBridgeLib calls it after a failed call, so a reply that was cut
 * off part-way cannot leave the stream out of step for the next one.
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
static volatile uint32_t txbusy;                /* the page is the device's until it completes */

static volatile uint32_t host_quiet;            /* last read got nothing at all */

enum { kBridgeFlush = 0x4246, kWriteTicks = 120, kReadTicks = 600, kQuietReadTicks = 30 };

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
		txbusy = 0;
		return;
	}
	if (q != 0) return;
	int i = retlen - rxlens;
	uint32_t n = *retlen;
	if (n) host_quiet = 0;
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
	/* an earlier transmit never completed: encored is not reading */
	if (txbusy) return writErr;
	while (pb->ioActCount < pb->ioReqCount) {
		uint32_t n = pb->ioReqCount - pb->ioActCount;
		if (n > 4096) n = 4096;
		memcpy(txpage, src + pb->ioActCount, n);
		/* not QSend's own wait: it waits for a non-zero used length, and
		   the device reports 0 for a buffer it only reads, so it never
		   returned. Wait for the completion here instead. */
		txdone = 0;
		txbusy = 1;
		QSend(1, 1, 0, (uint32_t []){ptxpage}, (uint32_t []){n}, &txlen, false);
		uint32_t deadline = TickCount() + kWriteTicks;
		while (!txdone)
			if (TickCount() > deadline) return writErr;   /* txbusy stays set */
		pb->ioActCount += n;
	}
	return noErr;
}

/* wait for the requested bytes; give up after 10 s (a slow answer), or
   half a second while the host is quiet (encored not running) */
int DriverRead(IOParam *pb)
{
	uint8_t *dst = (uint8_t *)pb->ioBuffer;
	uint32_t deadline = TickCount() + (host_quiet ? kQuietReadTicks : kReadTicks);
	pb->ioActCount = 0;
	while (pb->ioActCount < pb->ioReqCount) {
		if (ring_tail != ring_head) {
			dst[pb->ioActCount++] = ring[ring_tail];
			ring_tail = (ring_tail + 1) % RING;
			continue;
		}
		if (TickCount() > deadline) {
			if (pb->ioActCount == 0) host_quiet = 1;
			return readErr;
		}
	}
	return noErr;
}

int DriverCtl(CntrlParam *pb)
{
	if (pb->csCode == kBridgeFlush) {
		/* ring_head moves only at interrupt time; the reader owns ring_tail */
		ring_tail = ring_head;
		return noErr;
	}
	return controlErr;
}
int DriverStatus(CntrlParam *pb) { (void)pb; return statusErr; }
