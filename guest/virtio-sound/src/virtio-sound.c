/*
 * EncoreOS virtio-sound driver for Mac OS 9: sound output through QEMU's
 * virtio-sound PCI device (virtio 1.2 spec, section 5.14).
 *
 * Two halves in one native driver (NDRV):
 *
 *  - the device: classicvirtio's PCI transport and virtqueues (MIT,
 *    Elliot Nunn). Stream 0 must be an output stream; it is set to 16-bit
 *    stereo at 44.1 kHz, the Sound Manager's native hardware format.
 *
 *  - a Sound Manager "sound output device" component ('sdev'), registered
 *    with the Component Manager once the system is far enough up to have
 *    one (the first accRun call). Like every sdev component it opens
 *    Apple's mixer for its hardware format and delegates almost everything
 *    to it; its own job is to pull mixed sound from the mixer
 *    (SoundComponentGetSourceData) and hand it to the hardware. The design
 *    follows Apple's "Sound Components" documentation (Inside Macintosh:
 *    Sound) and the structure of Basilisk II's sound output component.
 *
 * Data flow: while sources play, NBUF period buffers are kept queued on the
 * device's transmit queue. Each completed buffer (an interrupt) schedules a
 * secondary interrupt handler that refills it from the mixer, byte-swapped
 * to little-endian, and queues it again. When the mixer has nothing for a
 * while the stream is stopped.
 *
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <CodeFragments.h>
#include <Components.h>
#include <Devices.h>
#include <DriverServices.h>
#include <MacMemory.h>
#include <MixedMode.h>
#include <Sound.h>
#include <SoundComponents.h>

#include "allocator.h"
#include "cleanup.h"
#include "device.h"
#include "interruptmask.h"
#include "log.h"
#include "printf.h"

/* Per-call tracing (component selectors, GetInfo/SetInfo, mixer fills);
 * build with -DSND_TRACE=1 to turn it on. */
#ifndef SND_TRACE
#define SND_TRACE 0
#endif
#define tprintf(...) do { if (SND_TRACE) printf(__VA_ARGS__); } while (0)
#include "runtime.h"
#include "transport.h"
#include "virtqueue.h"

DriverDescription TheDriverDescription = {
	kTheDescriptionSignature,
	kInitialDriverDescriptor,
	{"\x0cpci1af4,1059", {0x00, 0x10, 0x80, 0x00}},
	{kDriverIsLoadedUponDiscovery | kDriverIsOpenedUponLoad, "\x0c.VirtioSound"},
	{1, {{kServiceCategoryNdrvDriver, kNdrvTypeIsGeneric, {0x00, 0x10, 0x80, 0x00}}}}
};

/* ---- virtio-sound protocol (little-endian on the wire) ---- */

enum { CTLQ = 0, EVTQ = 1, TXQ = 2, RXQ = 3 };
enum {
	R_PCM_INFO = 0x0100, R_PCM_SET_PARAMS, R_PCM_PREPARE, R_PCM_RELEASE,
	R_PCM_START, R_PCM_STOP,
	S_OK = 0x8000
};
enum { FMT_S16 = 5, RATE_44100 = 6, DIR_OUTPUT = 0 };

static uint32_t le32(uint32_t x) { return __builtin_bswap32(x); }

#define STREAM 0
#define CHANNELS 2
#define FRAME 4                       /* bytes per frame: 16-bit stereo */
#define PERIOD 4096                   /* bytes: 1024 frames, ~23 ms */
#define NBUF 4                        /* periods in flight */
#define IDLE_PERIODS 40               /* ~1 s of silence before stopping */

/* Two pages per transmit slot (their physical addresses need not be
 * contiguous): page 0 holds the xfer header and the status the device
 * writes back, page 1 one PCM period. */
struct txhdr {
	uint32_t stream_id;               /* struct virtio_snd_pcm_xfer */
	uint32_t status, latency;         /* struct virtio_snd_pcm_status */
};

static struct txhdr *slots[NBUF];
static uint8_t *pcmbuf[NBUF];
static uint32_t slotphys[NBUF][2];
static volatile uint32_t txlen[NBUF];

static uint32_t *ctl;                 /* control request/response page */
static uint32_t ctlphys;
static volatile uint32_t ctllen;

static bool device_up, started;
static volatile bool running;
static short drvrRefNum;
static int idle;

static bool control(void *req, size_t reqlen, size_t resplen)
{
	/* request in the first half of the page, response in the second */
	memcpy(ctl, req, reqlen);
	ctl[512] = 0;
	QSend(CTLQ, 1, 1, (uint32_t []){ctlphys, ctlphys + 2048},
		(uint32_t []){reqlen, resplen}, &ctllen, true);
	return le32(ctl[512]) == S_OK;
}

static bool pcm_simple(uint32_t code)
{
	uint32_t req[2] = {le32(code), le32(STREAM)};
	return control(req, sizeof req, 4);
}

/* ---- Sound Manager side ---- */

/*
 * The driver is loaded during startup, before the System file's SoundLib
 * exists, and the Code Fragment Manager refuses to prepare a fragment
 * with an import it cannot resolve. So the two SoundLib calls are looked
 * up when they are made (soundlib()) rather than imported.
 *
 * Their addresses are not kept: a connection to SoundLib belongs to the
 * program that is running when it is made, and SoundLib goes when the last
 * program that uses it quits. An address kept from the first program that
 * played a sound led the next one into freed memory (found with OpenCE,
 * 2026-12-24: errors of type 2 and 3 at a program's first sound). The
 * calls to the mixer while it plays need no SoundLib: they are ordinary
 * component calls, made here through the Component Manager (mixer_call()).
 */
typedef OSErr (*OpenMixerProc)(SoundComponentDataPtr, long, ComponentInstance *);
typedef OSErr (*CloseMixerProc)(ComponentInstance);

static void *lookup(CFragConnectionID conn, const char *name)
{
	Str255 n;
	Ptr addr = NULL;
	CFragSymbolClass cls;
	n[0] = strlen(name);
	memcpy(n + 1, name, n[0]);
	if (FindSymbol(conn, n, &addr, &cls) != noErr) return NULL;
	return addr;
}

/* A SoundLib function, for a call made at once (task time only). */
static void *soundlib(const char *name)
{
	CFragConnectionID conn;
	Ptr main;
	Str255 err;
	if (GetSharedLibrary("\pSoundLib", kPowerPCCFragArch, kReferenceCFrag, &conn, &main, err) != noErr)
		return NULL;
	return lookup(conn, name);
}

/* SoundComponentGetSourceData, GetInfo and SetInfo, as SoundLib makes them:
 * the arguments last one first, each a long. Safe at interrupt time. */
static ComponentResult mixer_call(ComponentInstance ci, short what, int n, long a0, long a1, long a2)
{
	struct {
		ComponentParameters p;          /* with room for one argument */
		long more[3];                   /* the others, and the instance */
	} c;
	long *arg = c.p.params;
	c.p.flags = 0;
	c.p.paramSize = 4 * n;
	c.p.what = what;
	arg[0] = a0;
	arg[1] = a1;
	arg[2] = a2;
	return DelegateComponentCall(&c.p, ci);
}

/*
 * The Sound control panel records the chosen output device as the 'odev'
 * sound preference ("Output Device"): a long, the device's
 * ComponentDescription and its name (Str255), 280 bytes in all, seen in a
 * Sound Preferences file after choosing "Virtual Sound". On a fresh
 * system there is no such preference and the Sound Manager uses the
 * built-in device, so the driver records itself when none exists (a
 * choice the user made is left alone). Get/SetSoundPreference are looked
 * up at run time like the rest of the Sound Manager.
 */
typedef OSErr (*SoundPrefProc)(OSType theType, unsigned char *name, Handle settings);

static void claim_default_output(void)
{
	CFragConnectionID conn;
	Ptr main;
	Str255 err;
	static const char *libs[] = { "\pSoundLib", "\pInterfaceLib" };
	SoundPrefProc get = NULL, set = NULL;
	for (int i = 0; i < 2 && !(get && set); i++) {
		if (GetSharedLibrary((ConstStr63Param)libs[i], kPowerPCCFragArch, kReferenceCFrag,
				&conn, &main, err) != noErr) continue;
		get = (SoundPrefProc)lookup(conn, "GetSoundPreference");
		set = (SoundPrefProc)lookup(conn, "SetSoundPreference");
	}
	if (!get || !set) { printf("sound preferences not available\n"); return; }

	unsigned char prefname[256] = "\x0dOutput Device";
	Handle h = NewHandleSys(0);
	if (!h) return;
	OSErr e = get('odev', prefname, h);
	if (e == noErr && GetHandleSize(h) >= 24) {
		printf("output device preference exists (%.4s), left alone\n", *h + 8);
		DisposeHandle(h);
		return;
	}
	SetHandleSize(h, 280);
	if (MemError() != noErr) { DisposeHandle(h); return; }
	memset(*h, 0, 280);
	OSType desc[3] = { kSoundOutputDeviceType, 'vsnd', 'EnOS' };
	memcpy(*h + 4, desc, sizeof desc);
	static const unsigned char n[] = "\x0dVirtual Sound";
	memcpy(*h + 24, n, sizeof n);
	e = set('odev', prefname, h);
	printf("output device preference set to Virtual Sound: %d\n", (int)e);
	DisposeHandle(h);
}

static ComponentInstance mixer;
/* Hardware volume (siHardwareVolume): left in the high word, right in the
 * low word, 0x0100 = full. Applied in software when copying samples. */
static volatile uint32_t hwvolume = 0x01000100;
static volatile short hwmute;
static SoundComponentData hwformat;
static int open_count, sources;

static void fill(int i)
{
	uint8_t *pcm = pcmbuf[i];
	uint32_t got = 0;
	SoundComponentDataPtr data = NULL;

	static int calls, frames, errs;
	while (mixer && got < PERIOD) {
		ComponentResult e = mixer_call(mixer, kSoundComponentGetSourceDataSelect, 1, (long)&data, 0, 0);
		calls++;
		if (e != noErr) errs++;
		if (data) frames += data->sampleCount;
		if ((calls & 63) == 1)
			tprintf("fill: %d calls, %d frames, %d errors, last err %ld fmt %.4s size %d rate %lx count %ld\n",
				calls, frames, errs, (long)e, data ? (char *)&data->format : "----",
				data ? data->sampleSize : 0, data ? (long)data->sampleRate : 0L, data ? (long)data->sampleCount : 0L);
		if (e != noErr || data == NULL ||
				data->sampleCount == 0 || data->buffer == NULL)
			break;
		uint32_t bytes = data->sampleCount * FRAME;
		if (bytes > PERIOD - got) bytes = PERIOD - got;
		const uint16_t *src = (const uint16_t *)data->buffer;
		uint16_t *dst = (uint16_t *)(pcm + got);
		int32_t vl = hwmute ? 0 : (int32_t)(hwvolume >> 16);
		int32_t vr = hwmute ? 0 : (int32_t)(hwvolume & 0xffff);
		for (uint32_t k = 0; k < bytes / 2; k += 2) {   /* 'twos' is big-endian */
			int32_t l = ((int16_t)src[k] * vl) >> 8, r = ((int16_t)src[k + 1] * vr) >> 8;
			if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
			if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
			dst[k] = __builtin_bswap16((uint16_t)l);
			dst[k + 1] = __builtin_bswap16((uint16_t)r);
		}
		got += bytes;
		data->sampleCount = 0;                   /* consumed */
		if (bytes < PERIOD) break;
	}
	if (got < PERIOD)
		memset(pcm + got, 0, PERIOD - got);
	idle = got ? 0 : idle + 1;
}

static void send(int i)
{
	slots[i]->stream_id = le32(STREAM);
	QSend(TXQ, 2, 1,
		(uint32_t []){slotphys[i][0], slotphys[i][1], slotphys[i][0] + 4},
		(uint32_t []){4, PERIOD, 8},
		&txlen[i], false);
}

/* Periods are only filled and sent at secondary interrupt level (refill,
 * kick), where one runs after the other. Filling them from start_stream
 * itself could let a finished period's refill enter Apple's mixer a second
 * time while it was busy, and a sound that began while the last one's
 * periods were still with the device would have sent those a second time
 * (found by reading, 2026-12-23; no failure was traced to it). */
static bool with_device[NBUF];

static OSStatus refill(void *p1, void *p2)
{
	int i = (int)p1;
	with_device[i] = false;
	if (!running) return noErr;
	fill(i);
	if (idle > IDLE_PERIODS && sources == 0) {
		running = false;   /* stop after the buffers in flight finish */
		return noErr;
	}
	with_device[i] = true;
	send(i);
	return noErr;
}

/* send every period the device does not hold */
static OSStatus kick(void *p1, void *p2)
{
	running = true;
	idle = 0;
	for (int i = 0; i < NBUF; i++) {
		if (with_device[i]) continue;
		fill(i);
		with_device[i] = true;
		send(i);
	}
	return noErr;
}

void DNotified(uint16_t q, volatile uint32_t *retlen)
{
	if (q == TXQ) {
		int i = retlen - txlen;
		QueueSecondaryInterruptHandler(refill, NULL, (void *)i, NULL);
	}
}

void DConfigChange(void)
{
}

/* The device stream is prepared and started once, at the first sound,
 * and then left running: when Mac OS is quiet the driver simply stops
 * queuing periods (the host plays silence). Restarting the stream would
 * need control requests, which must not be made at interrupt time. */
static void start_stream(void)
{
	bool first = !started;
	if (!device_up) return;
	if (first) {
		printf("starting the stream\n");
		if (!pcm_simple(R_PCM_PREPARE)) { printf("PREPARE failed\n"); return; }
		started = true;
	}
	if (!running) {
		if (CurrentExecutionLevel() == kHardwareInterruptLevel)
			QueueSecondaryInterruptHandler(kick, NULL, NULL, NULL);
		else
			CallSecondaryInterruptHandler2(kick, NULL, NULL, NULL);
	}
	if (first && !pcm_simple(R_PCM_START)) printf("START failed\n");
}

static ComponentResult sdev_getinfo(SoundSource src, OSType selector, void *info)
{
	switch (selector) {
	case siSampleSize:     *(short *)info = 16; return noErr;
	case siNumberChannels: *(short *)info = CHANNELS; return noErr;
	case siSampleRate:     *(Fixed *)info = rate44khz; return noErr;
	case siHardwareFormat: *(SoundComponentData *)info = hwformat; return noErr;
	case siHardwareBusy:   *(short *)info = sources != 0; return noErr;
	case siHardwareVolume: *(long *)info = hwvolume; return noErr;
	case siHardwareMute:   *(short *)info = hwmute; return noErr;
	case siHardwareVolumeSteps: *(short *)info = 64; return noErr;
	case siSampleSizeAvailable:
	case siChannelAvailable:
	case siSampleRateAvailable: {
		SoundInfoList *l = info;
		Handle h = NewHandle(selector == siSampleRateAvailable ? 4 : 2);
		if (!h) return memFullErr;
		if (selector == siSampleRateAvailable) **(Fixed **)h = rate44khz;
		else **(short **)h = selector == siSampleSizeAvailable ? 16 : CHANNELS;
		l->count = 1;
		l->infoHandle = h;
		return noErr;
	}
	}
	return mixer ? mixer_call(mixer, kSoundComponentGetInfoSelect, 3, (long)info, selector, (long)src) : badComponentSelector;
}

static ComponentResult sdev_setinfo(SoundSource src, OSType selector, void *info)
{
	switch (selector) {
	case siSampleSize:     return (long)info == 16 ? noErr : siInvalidSampleSize;
	case siNumberChannels: return (long)info == CHANNELS ? noErr : badChannel;
	case siSampleRate:     return (Fixed)info == rate44khz ? noErr : siInvalidSampleRate;
	case siHardwareVolume: hwvolume = (uint32_t)info; return noErr;
	case siHardwareMute:   hwmute = (short)(long)info; return noErr;
	}
	return mixer ? mixer_call(mixer, kSoundComponentSetInfoSelect, 3, (long)info, selector, (long)src) : badComponentSelector;
}

/* Arguments are in ComponentParameters.params, last argument first, each
 * padded to its natural size (Pascal calling convention). */
static pascal ComponentResult sdev_dispatch(ComponentParameters *params, Handle storage)
{
	char *p = (char *)params->params;
	if (params->what != kSoundComponentGetInfoSelect)
		tprintf("sdev %d\n", params->what);
	switch (params->what) {
	case kComponentOpenSelect:
		open_count++;
		return noErr;
	case kComponentCloseSelect:
		if (--open_count == 0 && mixer) {
			CloseMixerProc close = (CloseMixerProc)soundlib("CloseMixerSoundComponent");
			if (close) close(mixer);
			else CloseComponent(mixer);
			mixer = NULL;
			sources = 0;
		}
		return noErr;
	case kComponentCanDoSelect:
		switch (*(short *)p) {
		case kComponentOpenSelect: case kComponentCloseSelect:
		case kComponentCanDoSelect: case kComponentVersionSelect:
		case kSoundComponentInitOutputDeviceSelect:
		case kSoundComponentGetSourceSelect:
		case kSoundComponentGetInfoSelect: case kSoundComponentSetInfoSelect:
		case kSoundComponentStartSourceSelect:
		case kSoundComponentAddSourceSelect: case kSoundComponentRemoveSourceSelect:
		case kSoundComponentStopSourceSelect: case kSoundComponentPauseSourceSelect:
		case kSoundComponentPlaySourceBufferSelect:
			return 1;
		}
		return 0;
	case kComponentVersionSelect:
		return 0x00010000;

	case kSoundComponentInitOutputDeviceSelect:
		if (!device_up) return noHardwareErr;
		if (mixer) return noErr;
		{
			OpenMixerProc open = (OpenMixerProc)soundlib("OpenMixerSoundComponent");
			if (!open) {
				printf("SoundLib not available\n");
				return noHardwareErr;
			}
			return open(&hwformat, 0, &mixer);
		}
	case kSoundComponentGetSourceSelect:
		*(ComponentInstance *)(*(void **)p) = mixer;   /* GetSource(ti, sourceID, *source) */
		return noErr;
	case kSoundComponentGetInfoSelect: {
		ComponentResult r = sdev_getinfo(*(SoundSource *)(p + 8), *(OSType *)(p + 4), *(void **)p);
		tprintf("  GetInfo %.4s -> %ld\n", (char *)(p + 4), (long)r);
		return r;
	}
	case kSoundComponentSetInfoSelect: {
		ComponentResult r = sdev_setinfo(*(SoundSource *)(p + 8), *(OSType *)(p + 4), *(void **)p);
		tprintf("  SetInfo %.4s %lx -> %ld\n", (char *)(p + 4), *(long *)p, (long)r);
		return r;
	}
	case kSoundComponentAddSourceSelect: {
		/* The Sound Manager does not send StartSource for every sound:
		   like the hardware it stands for, the component pulls from the
		   mixer while any source is attached. */
		ComponentResult r = mixer ? DelegateComponentCall(params, mixer) : badComponentSelector;
		sources++;
		start_stream();
		return r;
	}
	case kSoundComponentRemoveSourceSelect:
		if (sources) sources--;
		break;
	case kSoundComponentStartSourceSelect: {
		ComponentResult r = mixer ? DelegateComponentCall(params, mixer) : badComponentSelector;
		start_stream();
		return r;
	}
	case kSoundComponentPlaySourceBufferSelect: {
		ComponentResult r = mixer ? DelegateComponentCall(params, mixer) : badComponentSelector;
		start_stream();
		return r;
	}
	default:
		if (params->what < 0x100) return badComponentSelector;
		break;
	}
	return mixer ? DelegateComponentCall(params, mixer) : badComponentSelector;
}

static void register_component(void)
{
	static bool done;
	if (done) return;
	done = true;

	ComponentDescription cd = {
		kSoundOutputDeviceType, 'vsnd', 'EnOS',
		0, 0
	};
	Handle name = NewHandleSys(32);
	if (name) {
		static const unsigned char n[] = "\x0dVirtual Sound";
		memcpy(*name, n, sizeof n);
	}
	/*
	 * The routine descriptor must outlive whatever heap is current at
	 * accRun (during startup, not the system heap): one allocated there
	 * was gone by the time the Sound control panel called the component
	 * (system error 10 when selecting "Virtual Sound"). Allocate it in
	 * the system heap.
	 */
	static ComponentRoutineUPP upp;
	THz oldZone = GetZone();
	SetZone(SystemZone());
	upp = NewComponentRoutineUPP(sdev_dispatch);
	SetZone(oldZone);
	Component c = RegisterComponent(&cd, upp, registerComponentGlobal, name, NULL, NULL);
	printf("sdev component %s\n", c ? "registered" : "NOT registered");
	if (!c) return;

	/*
	 * Take over the existing output devices ("Built-in" on these machines,
	 * which has no hardware behind it): the Sound Manager's default device
	 * is chosen early in startup and stays the built-in one, so a new
	 * device alone was never used. CaptureComponent redirects clients of
	 * the captured component to this one, which is what SheepShaver
	 * achieves by patching the built-in component's code.
	 */
	claim_default_output();

	ComponentDescription any = {kSoundOutputDeviceType, 0, 0, 0, 0};
	Component other = NULL;
	while ((other = FindNextComponent(other, &any)) != NULL) {
		if (other == c) continue;
		ComponentDescription od;
		GetComponentInfo(other, &od, NULL, NULL, NULL);
		Component cap = CaptureComponent(other, c);
		printf("captured sdev '%.4s' by '%.4s': %s\n",
			(char *)&od.componentSubType, (char *)&od.componentManufacturer,
			cap ? "yes" : "no");
	}
}

/* ---- driver entry points (classicvirtio runtime-ndrv.c) ---- */

int DriverStart(short refNum)
{
	drvrRefNum = refNum;
	InitLog();
	sprintf(LogPrefix, "Sound(%d) ", refNum);

	if (!VInit(refNum)) { printf("Transport layer failure\n"); goto fail; }
	if (!VFeaturesOK()) { printf("Feature negotiation failure\n"); goto fail; }

	ctl = AllocPages(1, &ctlphys);
	if (!ctl) goto nomem;
	RegisterCleanupVoidPtr(FreePages, ctl);
	for (int i = 0; i < NBUF; i++) {
		slots[i] = AllocPages(2, slotphys[i]);
		if (!slots[i]) goto nomem;
		RegisterCleanupVoidPtr(FreePages, slots[i]);
		pcmbuf[i] = (uint8_t *)slots[i] + 4096;
	}

	VDriverOK();
	if (QInit(CTLQ, 8) == 0 || QInit(EVTQ, 8) == 0 || QInit(TXQ, 16) == 0) {
		printf("Virtqueue layer failure\n");
		goto fail;
	}

	/* Check that stream 0 is an output stream */
	{
		uint32_t req[4] = {le32(R_PCM_INFO), 0, le32(1), le32(32)};
		memcpy(ctl, req, sizeof req);
		ctl[512] = 0;
		QSend(CTLQ, 1, 2, (uint32_t []){ctlphys, ctlphys + 2048, ctlphys + 2048 + 4},
			(uint32_t []){sizeof req, 4, 32}, &ctllen, true);
		uint8_t *info = (uint8_t *)(ctl + 513);
		if (le32(ctl[512]) != S_OK || info[24] != DIR_OUTPUT) {
			printf("stream 0 is not an output stream\n");
			goto fail;
		}
	}
	{
		uint32_t req[6] = {le32(R_PCM_SET_PARAMS), le32(STREAM),
			le32(PERIOD * NBUF), le32(PERIOD), 0,
			(CHANNELS << 24) | (FMT_S16 << 16) | (RATE_44100 << 8)};
		if (!control(req, sizeof req, 4)) { printf("SET_PARAMS failed\n"); goto fail; }
	}

	hwformat.flags = 0;
	hwformat.format = kTwosComplement;
	hwformat.numChannels = CHANNELS;
	hwformat.sampleSize = 16;
	hwformat.sampleRate = rate44khz;
	hwformat.sampleCount = PERIOD / FRAME;
	hwformat.buffer = NULL;
	hwformat.reserved = 0;

	device_up = true;
	/* Register the component from the first accRun call. Registering here,
	   during startup, hung the boot (tested 2026-12-18): the Component
	   Manager is not usable yet when native drivers start. SoundLib is
	   bound later still, at InitOutputDevice. */
	(*GetDCtlEntry(refNum))->dCtlFlags |= dNeedTimeMask;
	(*GetDCtlEntry(refNum))->dCtlDelay = 30;
	printf("Ready: 16-bit stereo 44.1 kHz, %d x %d-byte periods\n", NBUF, PERIOD);
	return noErr;
nomem:
	printf("Memory allocation failure\n");
fail:
	VFail();
	return openErr;
}

int DriverStop(void)
{
	running = false;
	return noErr;
}

int DriverRead(IOParam *pb) { return readErr; }
int DriverWrite(IOParam *pb) { return writErr; }

int DriverCtl(CntrlParam *pb)
{
	if (pb->csCode == accRun) {
		register_component();
		(*GetDCtlEntry(drvrRefNum))->dCtlFlags &= ~dNeedTimeMask;
		return noErr;
	}
	return controlErr;
}

int DriverStatus(CntrlParam *pb) { return statusErr; }
