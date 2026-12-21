/*
 * EncoreOS firmware: starting Mac OS from the "Mac OS ROM" file.
 *
 * The file (a NewWorld "bootinfo" file, which the machine places in RAM
 * from its macos-rom= property) is a <CHRP-BOOT> text wrapper around two
 * binary parts. Under OpenBIOS its <BOOT-SCRIPT>, written in Open
 * Firmware Forth, does the work; this firmware has no Forth, so it does
 * the same steps directly (summarised in docs/design/paravirt-machine.md,
 * piece 6, from reading the owner's file; layout per Elliot Nunn's tbxi):
 *
 *  1. read the offset/size constants the script defines
 *     ("h# 5000 constant elf-offset" and so on) -- the only parsing of
 *     the script;
 *  2. check the Adler-32 checksum stored as hex text at the end of the file;
 *  3. claim 4 MiB-aligned memory for the compressed Toolbox ("parcels",
 *     or an LZSS image in older files), copy it there and publish its
 *     address and size in /rom/macos as "AAPL,toolbox-parcels" (or
 *     "AAPL,toolbox-image,lzss");
 *  4. load the Trampoline (an ELF) at its program-header addresses;
 *  5. start it as an Open Firmware client: translation on, r5 = the
 *     client-interface entry.
 *
 * Nothing from the file is stored in the repository: the firmware reads
 * the user's copy at run time.
 *
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "fw.h"

/* ---- exceptions ---- */

extern const uint32_t exc_stub[], exc_stub_end[];

void cache_sync(uint32_t addr, uint32_t len)
{
    for (uint32_t a = addr & ~31u; a < addr + len; a += 32)
        __asm__ volatile("dcbst 0,%0" :: "r"(a));
    __asm__ volatile("sync");
    for (uint32_t a = addr & ~31u; a < addr + len; a += 32)
        __asm__ volatile("icbi 0,%0" :: "r"(a));
    __asm__ volatile("sync; isync");
}

void vectors_install(void)
{
    uint32_t n = exc_stub_end - exc_stub;
    for (uint32_t v = 0x100; v < 0x3000; v += 0x100) {
        uint32_t *d = (uint32_t *)v;
        for (uint32_t k = 0; k < n; k++) d[k] = exc_stub[k];
        d[2] = 0x38600000u | v;                       /* li r3, v */
        cache_sync(v, n * 4);
    }
}

static const char *vector_name(uint32_t v)
{
    switch (v) {
    case 0x200: return "machine check";
    case 0x300: return "DSI";
    case 0x400: return "ISI";
    case 0x500: return "external interrupt";
    case 0x600: return "alignment";
    case 0x700: return "program";
    case 0x800: return "FP unavailable";
    case 0x900: return "decrementer";
    case 0xc00: return "system call";
    case 0xf20: return "AltiVec unavailable";
    default: return "exception";
    }
}

/* frame layout from exc.S: srr0 at 72, srr1 at 76 */
void fw_exception(uint32_t vec, uint32_t *frame)
{
    uint32_t srr0 = frame[72 / 4], srr1 = frame[76 / 4];
    if (vec == 0x300) {
        uint32_t dar, dsisr;
        __asm__ volatile("mfdar %0; mfdsisr %1" : "=r"(dar), "=r"(dsisr));
        if (dsisr & 0x40000000u) { mmu_fault(dar, 0); return; }   /* no PTE */
        fw_log("fw: DSI at %x, address %x, dsisr %x\n", srr0, dar, dsisr);
    } else if (vec == 0x400) {
        if (srr1 & 0x40000000u) { mmu_fault(srr0, 1); return; }
        fw_log("fw: ISI at %x, srr1 %x\n", srr0, srr1);
    } else if (vec == 0x900) {
        /* the client normally runs with interrupts off; just rearm */
        __asm__ volatile("mtdec %0" :: "r"(0x7fffffff));
        return;
    } else {
        fw_log("fw: %s (%x) at %x, srr1 %x, lr %x\n", vector_name(vec), vec, srr0,
               srr1, frame[56 / 4]);
    }
    fw_log("fw: stopped\n");
    console_mark();
    fw_log("The computer stopped at address %x (%s).\n", srr0, vector_name(vec));
    console_alert("EncoreOS firmware: unexpected exception");
    for (;;) ;
}

/* ---- the Mac OS ROM file ---- */

static uint32_t parse_hex(const char *s, const char *end)
{
    uint32_t v = 0;
    for (; s < end; s++) {
        char c = *s;
        if (c >= '0' && c <= '9') v = v * 16 + (c - '0');
        else if (c >= 'a' && c <= 'f') v = v * 16 + (c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v = v * 16 + (c - 'A' + 10);
        else break;
    }
    return v;
}

static const char *find(const char *hay, const char *hay_end, const char *needle)
{
    int nl = fw_strlen(needle);
    for (const char *p = hay; p + nl <= hay_end; p++)
        if (!fw_strncmp(p, needle, nl)) return p;
    return NULL;
}

/* value of "h# HEX constant NAME" in the script, or -1 */
static uint32_t script_constant(const char *s, const char *end, const char *name)
{
    int nl = fw_strlen(name);
    for (const char *p = s; (p = find(p, end, "constant ")); p += 9) {
        const char *q = p + 9;
        if (fw_strncmp(q, name, nl) || (q[nl] != '\r' && q[nl] != '\n' && q[nl] != ' '))
            continue;
        /* walk back over the number to "h# " */
        const char *b = p;
        while (b > s && b[-1] == ' ') b--;
        const char *num_end = b;
        while (b > s && b[-1] != ' ') b--;
        if (b - 3 >= s && !fw_strncmp(b - 3, "h# ", 3)) return parse_hex(b, num_end);
    }
    return 0xffffffffu;
}

static uint32_t adler32(const uint8_t *d, uint32_t len)
{
    uint32_t a = 1, b = 0;
    while (len) {
        uint32_t n = len > 3800 ? 3800 : len;
        len -= n;
        while (n--) { a += *d++; b += a; }
        a %= 65521; b %= 65521;
    }
    return (b << 16) | a;
}

struct elf_hdr {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version, entry, phoff, shoff, flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};
struct elf_phdr { uint32_t type, offset, vaddr, paddr, filesz, memsz, flags, align; };

/* /chosen "bootpath" as the EncoreOS driver loader sets it
   ("<path>:,\\\\:tbxi"): a virtio 9P share wins, else the first virtio
   block device (the classicvirtio drivers mount the device bootpath
   names as the startup disk) */
static struct dt_node *find_virtio(struct dt_node *n, uint32_t legacy, uint32_t modern)
{
    struct dt_prop *v = dt_find_prop(n, "vendor-id"), *d = dt_find_prop(n, "device-id");
    if (v && d && dt_find_prop(n, "assigned-addresses") && *(uint32_t *)v->data == 0x1af4 &&
            (*(uint32_t *)d->data == legacy || *(uint32_t *)d->data == modern))
        return n;
    for (struct dt_node *c = n->child; c; c = c->peer) {
        struct dt_node *r = find_virtio(c, legacy, modern);
        if (r) return r;
    }
    return NULL;
}

/*
 * A CD on MacIO's ATA buses (ata-3@20000 and ata-3@21000, registers every
 * 16 bytes): select each unit and look for the ATAPI signature (cylinder
 * registers 0x14/0xeb) that a packet device leaves after reset.
 */
static uint32_t macio_base(void)
{
    struct dt_node *m = dt_find("/pci@f2000000/mac-io@c");
    struct dt_prop *a = m ? dt_find_prop(m, "assigned-addresses") : NULL;
    return a && a->len >= 20 ? ((uint32_t *)a->data)[2] : 0;
}

static int find_atapi(char *path, int *len)
{
    uint32_t base = macio_base();
    if (!base) return 0;
    static const uint32_t bus[2] = { 0x20000, 0x21000 };
    for (int b = 0; b < 2; b++) {
        volatile uint8_t *r = (volatile uint8_t *)(base + bus[b]);
        for (int unit = 0; unit < 2; unit++) {
            r[6 << 4] = 0xa0 | (unit << 4);
            __asm__ volatile("eieio; sync");
            for (volatile int d = 0; d < 1000; d++) ;
            uint8_t lc = r[4 << 4], hc = r[5 << 4];
            if (lc == 0x14 && hc == 0xeb) {
                char unit_c = '0' + unit;
                int l = 0;
                static const char pre[] = "/pci@f2000000/mac-io@c/ata-3@";
                memcpy(path, pre, sizeof pre - 1); l = sizeof pre - 1;
                memcpy(path + l, b ? "21000" : "20000", 5); l += 5;
                memcpy(path + l, "/cd@", 4); l += 4;
                path[l++] = unit_c;
                path[l] = 0;
                *len = l;
                fw_log("boot: ATAPI device on ata-3@%s unit %d\n", b ? "21000" : "20000", unit);
                return 1;
            }
        }
    }
    return 0;
}

/* Is the key "name" among the startup keys the host passes
   (opt/encoreos/startup-keys, comma-separated)? */
static int startup_key_held(const char *name)
{
    uint32_t size = 0;
    uint16_t key = fwcfg_file("opt/encoreos/startup-keys", &size);
    if (!key || !size || size > 63) return 0;
    char keys[64];
    fwcfg_select(key);
    fwcfg_read(keys, size);
    keys[size] = 0;
    size_t n = 0;
    while (name[n]) n++;
    for (const char *k = keys; *k;) {
        const char *e = k;
        while (*e && *e != ',') e++;
        if ((size_t)(e - k) == n && !fw_strncmp(k, name, n)) return 1;
        k = *e ? e + 1 : e;
    }
    return 0;
}

static void set_bootpath(void)
{
    struct dt_node *disk = find_virtio(dt_root, 0x1009, 0x1049);   /* 9P */
    if (!disk) disk = find_virtio(dt_root, 0x1001, 0x1042);        /* block */
    char path[300];
    int l;
    /* C held at startup starts from the CD, as on a real Mac (the
       EncoreOS session holds it for the first start, when Mac OS is
       installed from the user's disc onto a blank disk) */
    if (startup_key_held("c") && find_atapi(path, &l)) {
        fw_log("boot: C held, starting from the CD\n");
    } else if (disk) {
        l = dt_path(disk, path, 280);
    } else if (!find_atapi(path, &l)) {
        fw_log("boot: no virtio disk or CD for bootpath\n");
        return;
    }
    memcpy(path + l, ":,\\\\:tbxi", 10);
    dt_prop_str(dt_find("/chosen"), "bootpath", path);
    fw_log("boot: bootpath %s\n", path);
}

/*
 * Mac OS 9 and earlier refuse to start ("Official Apple copyright message
 * missing") unless the root node has a "copyright" property with a fixed
 * text: an interoperability key, not Apple code. OpenBIOS (GPL) adds it
 * just before starting the client and keeps the text rot13-encoded in its
 * source; this firmware does the same, with the same encoded text.
 */
static void insert_copyright(void)
{
    static const char enc[] =
        "Pbclevtug 1983-2001 Nccyr Pbzchgre, Vap. GUVF ZRFFNTR SBE PBZCNGVOVYVGL BAYL";
    char t[sizeof enc];
    for (unsigned i = 0; i < sizeof enc; i++) {
        char c = enc[i];
        if (c >= 'a' && c <= 'z') c = 'a' + (c - 'a' + 13) % 26;
        else if (c >= 'A' && c <= 'Z') c = 'A' + (c - 'A' + 13) % 26;
        t[i] = c;
    }
    dt_prop_str(dt_root, "copyright", t);
}

/*
 * Keys to hold while Mac OS starts, from the host: QEMU's
 * -fw_cfg name=opt/encoreos/startup-keys,string="shift" (names: shift,
 * command, option, control, space and some letters). Keys held on the
 * host before Mac OS's keyboard driver starts never reach it, so the
 * firmware passes them in /chosen "encoreos,startup-keys" and the
 * EncoreOS virtio keyboard driver holds them until the first real key or
 * button (guest/classicvirtio/src/keyboard.c).
 */
static void startup_keys(void)
{
    uint32_t size = 0;
    uint16_t key = fwcfg_file("opt/encoreos/startup-keys", &size);
    if (!key || !size || size > 63) return;
    char keys[64];
    fwcfg_select(key);
    fwcfg_read(keys, size);
    keys[size] = 0;
    dt_prop_str(dt_find("/chosen"), "encoreos,startup-keys", keys);
    fw_log("boot: startup keys \"%s\"\n", keys);
}

#define LOAD_BASE  0x04000000u
#define LOAD_SIZE  0x00800000u
#define CLIENT_STACK 0x40000u

int boot_rom_file(uint32_t addr)
{
    const char *f = (const char *)addr;
    console_mark();
    if (fw_strncmp(f, "<CHRP-BOOT>", 11)) {
        fw_log("boot: no Mac OS ROM file at %x\n", addr);
        fw_log("Give the machine the Mac OS ROM file\n");
        fw_log("from your Mac OS 9 disc: macos-rom=PATH\n");
        return -1;
    }
    const char *script = find(f, f + 0x10000, "<BOOT-SCRIPT>");
    const char *script_end = script ? find(script, f + 0x10000, "</BOOT-SCRIPT>") : NULL;
    if (!script_end) { fw_log("boot: no boot script\n"); return -1; }
    uint32_t elf_off = script_constant(script, script_end, "elf-offset");
    uint32_t elf_size = script_constant(script, script_end, "elf-size");
    uint32_t info_size = script_constant(script, script_end, "info-size");
    uint32_t tb_off = script_constant(script, script_end, "parcels-offset");
    uint32_t tb_size = script_constant(script, script_end, "parcels-size");
    const char *tb_prop = "AAPL,toolbox-parcels";
    if (tb_off == 0xffffffffu) {
        tb_off = script_constant(script, script_end, "lzss-offset");
        tb_size = script_constant(script, script_end, "lzss-size");
        tb_prop = "AAPL,toolbox-image,lzss";
    }
    fw_log("boot: elf %x+%x, toolbox %x+%x (%s), file %x\n", elf_off, elf_size,
           tb_off, tb_size, tb_prop, info_size);
    if (elf_off == 0xffffffffu || tb_off == 0xffffffffu || info_size == 0xffffffffu) {
        fw_log("boot: constants missing\n");
        return -1;
    }

    /* checksum: the file ends with "\\ h# XXXXXXXX", the Adler-32 (hex) of
       everything before its last 14 bytes. The machine says how long the
       file is (fw_cfg "opt/encoreos/macos-rom-size", big-endian); a
       machine that does not is handled as before: the file was loaded
       into zeroed RAM, so its end is the last non-zero byte in the 4 MiB
       window. */
    uint32_t file_size = 0, n = 0;
    uint16_t key = fwcfg_file("opt/encoreos/macos-rom-size", &n);
    if (key && n == 4) {
        uint8_t b[4];
        fwcfg_select(key);
        fwcfg_read(b, 4);
        file_size = (uint32_t)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3];
        if (file_size > 0x400000) file_size = 0;
    }
    if (!file_size) {
        const char *z = f + 0x400000;
        while (z > f && !z[-1]) z--;
        file_size = z - f;
        fw_log("boot: ROM file size from RAM, %x\n", file_size);
    } else {
        fw_log("boot: ROM file size %x (from the machine)\n", file_size);
    }
    const char *e = f + file_size;
    if (file_size < info_size + 14 || fw_strncmp(e - 13, "\\ h# ", 5)) {
        fw_log("boot: no checksum line at the end (size %x)\n", file_size);
        return -1;
    }
    uint32_t want = parse_hex(e - 8, e);
    uint32_t got = adler32((const uint8_t *)f, file_size - 14);
    fw_log("boot: checksum %x, file says %x%s\n", got, want, got == want ? "" : " (MISMATCH)");
    if (got != want) return -1;

    struct dt_node *op = dt_find("/openprom");
    if (op) dt_prop(op, "supports-bootinfo", "", 0);

    /* the compressed Toolbox, 4 MiB aligned, mapped 1:1 */
    uint32_t tb_pages = (tb_size + 0xfff) & ~0xfffu;
    uint32_t tb = mem_claim(0, tb_pages, 0x400000);
    if (tb == 0xffffffffu || virt_claim(tb, tb_pages, 0) != tb) {
        fw_log("boot: no memory for the toolbox\n");
        return -1;
    }
    mmu_map(tb, tb, tb_pages, 0x02);
    memset((void *)tb, 0, tb_pages);
    memcpy((void *)tb, f + tb_off, tb_size);
    struct dt_node *rom = dt_find("/rom");
    struct dt_node *macos = dt_find("/rom/macos");
    if (!macos) macos = dt_node(rom, "macos", NULL);
    uint32_t cells[2] = { tb, tb_size };
    dt_prop_cells(macos, tb_prop, cells, 2);

    /* the Trampoline ELF */
    const uint8_t *elf = (const uint8_t *)f + elf_off;
    const struct elf_hdr *eh = (const void *)elf;
    if (memcmp(eh->ident, "\177ELF", 4) || eh->machine != 20) {
        fw_log("boot: Trampoline is not a PowerPC ELF\n");
        return -1;
    }
    for (int i = 0; i < eh->phnum; i++) {
        const struct elf_phdr *ph = (const void *)(elf + eh->phoff + i * eh->phentsize);
        if (ph->type != 1 || !ph->memsz) continue;   /* PT_LOAD */
        uint32_t base = ph->paddr & ~0xfffu;
        uint32_t size = ((ph->paddr + ph->memsz + 0xfff) & ~0xfffu) - base;
        if (cif_claim(base, size, 0) != base) {
            fw_log("boot: cannot claim %x+%x for the Trampoline\n", base, size);
            return -1;
        }
        memcpy((void *)ph->paddr, elf + ph->offset, ph->filesz);
        memset((void *)(ph->paddr + ph->filesz), 0, ph->memsz - ph->filesz);
        cache_sync(ph->paddr, ph->memsz);
        fw_log("boot: segment %x+%x (file %x)\n", ph->paddr, ph->memsz, ph->filesz);
    }

    set_bootpath();
    startup_keys();
    insert_copyright();
    uint32_t stack = cif_claim(0, CLIENT_STACK, 0x1000);
    fw_log("boot: entering the Trampoline at %x, stack %x\n", eh->entry, stack);
    mmu_dump();
    vectors_install();
    client_start(eh->entry, stack + CLIENT_STACK - 64, 0x2030);   /* FP IR DR */
    return 0;
}
