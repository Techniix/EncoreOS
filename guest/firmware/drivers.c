/*
 * EncoreOS firmware: display set-up and Mac OS driver installation
 * (pieces 5 and 7 of the plan in docs/design/paravirt-machine.md).
 *
 * Display: the QEMU standard VGA is put into the mode the host asked for
 * (fw_cfg width/height/depth) through its Bochs VBE registers, which the
 * card exposes in its MMIO BAR (BAR 2, registers at +0x500, VGA ports at
 * +0x400). This is what OpenBIOS's drivers/vga.fs does, so Mac OS finds
 * the same boot framebuffer ("address", "width", ... on the node).
 *
 * Drivers: Mac OS loads a native driver (NDRV) for a PCI device from the
 * device's "driver,AAPL,MacOS,PowerPC" property. The firmware sets it:
 *   - the display NDRV from fw_cfg "ndrv/qemu_vga.ndrv" (the machine's
 *     display-ndrv= property, EncoreOS's own guest/qemu-vga build);
 *   - virtio NDRVs from the EncoreOS driver loader that the machine
 *     places at 0x4000000 (ndrvloader= property). The loader carries its
 *     drivers as concatenated PEF containers ("Joy!peff", each sized from
 *     its section headers); each driver
 *     names its device in TheDriverDescription ("pci1af4,DDDD"). The
 *     firmware picks them out the same way the loader itself does
 *     (guest/classicvirtio, ndrvloader.c putNDRVs), so nothing changes in
 *     the build: the loader is now a container rather than a program.
 * As with the loader, only PCI function nodes get drivers, and a
 * virtio-net node gets device_type "network" for Open Transport.
 *
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "fw.h"
#include "io.h"

/* ---- display ---- */

static void vbe_write(uint32_t mmio, uint16_t index, uint16_t value)
{
    out_le16((volatile uint16_t *)(mmio + 0x500 + index * 2), value);
}

static void vga_port(uint32_t mmio, uint32_t port, uint8_t v)
{
    *(volatile uint8_t *)(mmio + 0x400 + port - 0x3c0) = v;
    sync_io();
}

/* the 8-bit Mac default colour table: a 6x6x6 cube from white, then
   ramps of red, green, blue and grey, ending in black */
static void mac_palette(uint32_t mmio)
{
    static const uint8_t ramp[10] = { 0xee, 0xdd, 0xbb, 0xaa, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11 };
    vga_port(mmio, 0x3c8, 0);
    for (int i = 0; i < 256; i++) {
        uint8_t r, g, b;
        if (i < 215) {
            r = (5 - i / 36) * 51; g = (5 - (i / 6) % 6) * 51; b = (5 - i % 6) * 51;
        } else if (i == 255) {
            r = g = b = 0;
        } else {
            int k = (i - 215) % 10, which = (i - 215) / 10;
            uint8_t v = ramp[k];
            r = which == 0 || which == 3 ? v : 0;
            g = which == 1 || which == 3 ? v : 0;
            b = which == 2 || which == 3 ? v : 0;
        }
        vga_port(mmio, 0x3c9, r >> 2);
        vga_port(mmio, 0x3c9, g >> 2);
        vga_port(mmio, 0x3c9, b >> 2);
    }
}

static void display_init(struct pci_fn *f, struct dt_node *n)
{
    uint32_t fb = 0, mmio = 0;
    for (int b = 0; b < f->nbars; b++) {
        if (f->bar[b].reg == 0x10) fb = f->bar[b].addr;
        if (f->bar[b].reg == 0x18) mmio = f->bar[b].addr;
    }
    if (!fb || !mmio) { fw_log("display: BARs missing\n"); return; }
    uint16_t w = fwcfg_u16(FW_CFG_PPC_WIDTH), h = fwcfg_u16(FW_CFG_PPC_HEIGHT);
    uint16_t d = fwcfg_u16(FW_CFG_PPC_DEPTH);
    if (!w || !h) { w = 800; h = 600; }
    if (d != 8 && d != 15 && d != 16 && d != 24 && d != 32) d = 8;
    vga_port(mmio, 0x3c2, 0x01);                  /* colour mode: status at 0x3da */
    (void)*(volatile uint8_t *)(mmio + 0x400 + 0x3da - 0x3c0);
    vga_port(mmio, 0x3c0, 0x00);                  /* blank while switching */
    vbe_write(mmio, 4, 0);                        /* ENABLE = disabled */
    vbe_write(mmio, 8, 0);                        /* X_OFFSET */
    vbe_write(mmio, 9, 0);                        /* Y_OFFSET */
    vbe_write(mmio, 1, w);                        /* XRES */
    vbe_write(mmio, 2, h);                        /* YRES */
    vbe_write(mmio, 3, d);                        /* BPP */
    vbe_write(mmio, 4, 1);                        /* ENABLE */
    /* unblank: reading input status 1 (0x3da) resets the attribute
       controller's index/data flip-flop, so 0x20 lands as an index write
       with the palette-address-source bit set */
    (void)*(volatile uint8_t *)(mmio + 0x400 + 0x3da - 0x3c0);
    vga_port(mmio, 0x3c0, 0x20);
    if (d == 8) mac_palette(mmio);
    uint32_t lb = w * ((d + 7) / 8);
    /* fill with the 50% grey the Mac boot screen starts from */
    uint32_t grey = d == 8 ? 0x2b2b2b2bu : d == 16 || d == 15 ? 0x42104210u : 0x00808080u;
    for (uint32_t y = 0; y < h; y++) {
        volatile uint32_t *row = (uint32_t *)(fb + y * lb);
        for (uint32_t x = 0; x < lb / 4; x++) row[x] = grey;
    }
    dt_prop_u32(n, "width", w);
    dt_prop_u32(n, "height", h);
    dt_prop_u32(n, "depth", d);
    dt_prop_u32(n, "linebytes", lb);
    dt_prop_u32(n, "address", fb);
    console_init(fb, w, h, d, lb);
    fw_log("display: %dx%dx%d at %x\n", w, h, d, fb);
}

/*
 * Emulated ATI Radeon R100 (QEMU ati-vga,model=r100, from ClassicMac/
 * RetroBoot, GPL-2): it has no FCode ROM and no Bochs VBE registers, so
 * the boot mode is programmed through the ATI CRTC registers in its MMIO
 * BAR (BAR 2), as the RetroBoot OpenBIOS patch does. Mac OS's own ATI
 * extensions take over the card later; no NDRV is given to it.
 */
#define ATI_CRTC_GEN_CNTL     0x0050
#define ATI_CRTC_EXT_CNTL     0x0054
#define ATI_DAC_CNTL          0x0058
#define ATI_CNFG_CNTL         0x00e0
#define ATI_CRTC_H_TOTAL_DISP 0x0200
#define ATI_CRTC_H_SYNC       0x0204
#define ATI_CRTC_V_TOTAL_DISP 0x0208
#define ATI_CRTC_V_SYNC       0x020c
#define ATI_CRTC_OFFSET       0x0224
#define ATI_CRTC_OFFSET_CNTL  0x0228
#define ATI_CRTC_PITCH        0x022c

static void ati_out(uint32_t mmio, uint32_t reg, uint32_t v)
{
    /* little-endian register, big-endian CPU */
    *(volatile uint32_t *)(mmio + reg) = __builtin_bswap32(v);
    __asm__ volatile("eieio" ::: "memory");
}

static uint32_t ati_in(uint32_t mmio, uint32_t reg)
{
    return __builtin_bswap32(*(volatile uint32_t *)(mmio + reg));
}

static void ati_display_init(struct pci_fn *f, struct dt_node *n)
{
    uint32_t fb = 0, mmio = 0;
    for (int b = 0; b < f->nbars; b++) {
        if (f->bar[b].reg == 0x10) fb = f->bar[b].addr;
        if (f->bar[b].reg == 0x18) mmio = f->bar[b].addr;
    }
    if (!fb || !mmio) { fw_log("display: ATI BARs missing\n"); return; }
    uint16_t w = fwcfg_u16(FW_CFG_PPC_WIDTH), h = fwcfg_u16(FW_CFG_PPC_HEIGHT);
    uint16_t d = fwcfg_u16(FW_CFG_PPC_DEPTH);
    if (!w || !h) { w = 1024; h = 768; }
    uint32_t pixw, bpp, swap;
    switch (d) {
    case 8:  pixw = 2; bpp = 8;  swap = 0; break;
    case 15: pixw = 3; bpp = 16; swap = 1; break;
    case 16: pixw = 4; bpp = 16; swap = 1; break;
    default: pixw = 6; bpp = 32; swap = 2; d = 32; break;
    }
    ati_out(mmio, ATI_CNFG_CNTL, swap);           /* aperture 0 byte swap */
    ati_out(mmio, ATI_CRTC_H_TOTAL_DISP, ((uint32_t)(w / 8 - 1) << 16) | (w / 8 + 39));
    ati_out(mmio, ATI_CRTC_H_SYNC, (w + 16) | (12u << 16));
    ati_out(mmio, ATI_CRTC_V_TOTAL_DISP, ((uint32_t)(h - 1) << 16) | (h + 44));
    ati_out(mmio, ATI_CRTC_V_SYNC, (h + 10) | (2u << 16));
    ati_out(mmio, ATI_CRTC_OFFSET, 0);
    ati_out(mmio, ATI_CRTC_OFFSET_CNTL, 0);
    ati_out(mmio, ATI_CRTC_PITCH, ((w + 7) / 8) | (((uint32_t)(w + 7) / 8) << 16));
    ati_out(mmio, ATI_DAC_CNTL, ati_in(mmio, ATI_DAC_CNTL) | 0x100);
    ati_out(mmio, ATI_CRTC_GEN_CNTL, 0x03000000 | (pixw << 8));
    ati_out(mmio, ATI_CRTC_EXT_CNTL, 0x00008000);
    uint32_t lb = w * (bpp / 8);
    uint32_t grey = bpp == 8 ? 0x80808080u : bpp == 16 ? 0x42104210u : 0x00808080u;
    for (uint32_t y = 0; y < h; y++) {
        volatile uint32_t *row = (uint32_t *)(fb + y * lb);
        for (uint32_t x = 0; x < lb / 4; x++) row[x] = grey;
    }
    dt_prop_u32(n, "width", w);
    dt_prop_u32(n, "height", h);
    dt_prop_u32(n, "depth", d);
    dt_prop_u32(n, "linebytes", lb);
    dt_prop_u32(n, "address", fb);
    console_init(fb, w, h, d, lb);
    fw_log("display: ATI Radeon %dx%dx%d at %x\n", w, h, d, fb);
}

/* ---- options from NVRAM ----
 *
 * QEMU writes -prom-env settings into NVRAM as an Open Firmware "system"
 * partition (signature 0x70, 16-byte header, then "name=value" strings
 * ending with an empty one). The firmware applies them to /options, so
 * e.g. vga-ndrv?=false works as it did under OpenBIOS. The NVRAM's bytes
 * sit every second address (MacIO NVRAM, it_shift 1).
 */
static uint8_t nv(uint32_t i) { return *(volatile uint8_t *)(0xfff04000u + (i << 1)); }

void options_from_nvram(void)
{
    struct dt_node *opt = dt_find("/options");
    if (!opt) return;
    dt_prop_str(opt, "vga-ndrv?", "true");       /* default, as OpenBIOS */
    if (nv(0) != 0x70) return;
    uint32_t len = (nv(2) << 8 | nv(3)) * 16;
    char buf[256];
    for (uint32_t i = 16; i < len && i < 0x1000; ) {
        uint32_t k = 0;
        while (i < len && k < sizeof buf - 1 && (buf[k] = nv(i++))) k++;
        buf[k] = 0;
        if (!k) break;
        char *eq = buf;
        while (*eq && *eq != '=') eq++;
        if (!*eq) continue;
        *eq = 0;
        dt_prop_str(opt, buf, eq + 1);
        fw_log("options: %s=%s\n", buf, eq + 1);
    }
}

/* ---- NDRVs ---- */

struct ndrv { const uint8_t *data; uint32_t len; const char *name; };
static struct ndrv virtio_ndrv[64];

static int virtio_type(uint32_t id)
{
    static const uint8_t legacy[] = { 1, 2, 5, 3, 8, 4, 0, 0, 0, 9 };
    if (id >= 0x1000 && id <= 0x1009) return legacy[id - 0x1000];
    /* modern IDs are 0x1040 + the virtio device type (virtio 1.x, 4.1.2.1);
       this used to subtract 0x1041, which shifted every modern-only device
       down by one: harmless while each type was unique, but it put the
       console (0x1043) on the block driver's slot */
    if (id >= 0x1041 && id <= 0x107f) return id - 0x1040;
    return 0;
}

static uint32_t hex4(const uint8_t *s)
{
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        uint8_t c = s[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v += c - '0';
        else if (c >= 'a' && c <= 'f') v += c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v += c - 'A' + 10;
    }
    return v;
}

static int is_pef(const uint8_t *p) { return !memcmp(p, "Joy!peffpwpc", 12); }

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* a PEF container's length: the end of its furthest section (header 40
   bytes, then 28-byte section headers) */
static uint32_t pef_length(const uint8_t *p)
{
    uint32_t n = p[32] << 8 | p[33], len = 40 + n * 28;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *sh = p + 40 + i * 28;
        uint32_t e = be32(sh + 20) + be32(sh + 16);   /* containerOffset + containerLength */
        if (e > len) len = e;
    }
    return len;
}

static void find_virtio_ndrvs(const uint8_t *img, uint32_t size)
{
    const uint8_t *end = img + size;
    for (const uint8_t *p = img; p + 40 <= end; p++) {
        if (!is_pef(p)) continue;
        uint32_t len = pef_length(p);
        if (len > (uint32_t)(end - p)) break;
        for (const uint8_t *m = p; m + 0x70 < p + len; m++) {
            if (memcmp(m, "mtej\0\0\0\0\x0cpci1af4,", 17)) continue;
            int t = virtio_type(hex4(m + 17));
            if (t > 0 && t < 64 && !virtio_ndrv[t].data) {
                virtio_ndrv[t] = (struct ndrv){ p, len, (const char *)m + 0x31 };
                fw_log("ndrv: virtio type %d: %s (%x bytes)\n", t, virtio_ndrv[t].name, len);
            }
            break;
        }
        p += len - 1;
    }
}

static uint32_t prop32(struct dt_node *n, const char *name)
{
    struct dt_prop *p = dt_find_prop(n, name);
    return p && p->len >= 4 ? *(uint32_t *)p->data : 0xffffffffu;
}

static void install(struct dt_node *n, struct pci_fn *fns, int nfn,
                    const uint8_t *vga_ndrv, uint32_t vga_len)
{
    for (struct dt_node *c = n->child; c; c = c->peer) install(c, fns, nfn, vga_ndrv, vga_len);
    if (!dt_find_prop(n, "assigned-addresses")) return;   /* PCI functions only */
    uint32_t ven = prop32(n, "vendor-id"), dev = prop32(n, "device-id");
    if (ven == 0x1002 && dev == 0x5144) {
        for (int i = 0; i < nfn; i++)
            if (fns[i].vendor == 0x1002 && fns[i].device == 0x5144) ati_display_init(&fns[i], n);
        return;
    }
    if (ven == 0x1234 && dev == 0x1111) {
        for (int i = 0; i < nfn; i++)
            if (fns[i].vendor == 0x1234 && fns[i].device == 0x1111) display_init(&fns[i], n);
        if (vga_ndrv) {
            dt_prop(n, "driver,AAPL,MacOS,PowerPC", vga_ndrv, vga_len);
            fw_log("ndrv: display driver (%x bytes)\n", vga_len);
        }
        return;
    }
    if (ven != 0x1af4) return;
    int t = virtio_type(dev);
    if (!t || !virtio_ndrv[t].data) {
        fw_log("ndrv: no driver for virtio type %d\n", t);
        return;
    }
    dt_prop(n, "driver,AAPL,MacOS,PowerPC", virtio_ndrv[t].data, virtio_ndrv[t].len);
    if (t == 1) dt_prop_str(n, "device_type", "network");
    char path[128];
    dt_path(n, path, sizeof path);
    fw_log("ndrv: %s on %s\n", virtio_ndrv[t].name, path);
}

void drivers_install(struct pci_fn *fns, int nfn, uint32_t loader, uint32_t loader_size)
{
    uint32_t vlen = 0;
    uint8_t *vga = NULL;
    uint16_t key = fwcfg_file("ndrv/qemu_vga.ndrv", &vlen);
    struct dt_prop *o = dt_find_prop(dt_find("/options"), "vga-ndrv?");
    if (key && vlen && (!o || !fw_strcmp(o->data, "true"))) {
        vga = fw_alloc(vlen);
        fwcfg_select(key);
        fwcfg_read(vga, vlen);
    }
    if (loader) find_virtio_ndrvs((const uint8_t *)loader, loader_size);
    install(dt_root, fns, nfn, vga, vlen);
}
