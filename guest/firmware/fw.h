/* EncoreOS firmware: shared declarations.
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

#define LOG_ADDR 0x00d00000u
#define LOG_SIZE 0x00010000u
#define HEAP_ADDR 0x00c00000u
#define HEAP_SIZE 0x00100000u

#include <stddef.h>
size_t fw_strlen(const char *s);
int fw_strcmp(const char *a, const char *b);
int fw_strncmp(const char *a, const char *b, size_t n);
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
int memcmp(const void *a, const void *b, size_t n);
void *fw_alloc(size_t n);
char *fw_strdup(const char *s);
char *fw_hex(char *out, uint32_t v);

/* fwcfg.c */
#define FW_CFG_RAM_SIZE      0x03
#define FW_CFG_ARCH_LOCAL    0x8000
#define FW_CFG_PPC_WIDTH     (FW_CFG_ARCH_LOCAL + 0x00)
#define FW_CFG_PPC_HEIGHT    (FW_CFG_ARCH_LOCAL + 0x01)
#define FW_CFG_PPC_DEPTH     (FW_CFG_ARCH_LOCAL + 0x02)
#define FW_CFG_PPC_TBFREQ    (FW_CFG_ARCH_LOCAL + 0x03)
#define FW_CFG_PPC_CLOCKFREQ (FW_CFG_ARCH_LOCAL + 0x04)
#define FW_CFG_PPC_BUSFREQ   (FW_CFG_ARCH_LOCAL + 0x09)
void fwcfg_select(uint16_t key);
void fwcfg_read(void *buf, uint32_t len);
uint16_t fwcfg_u16(uint16_t key);
uint32_t fwcfg_u32(uint16_t key);
uint64_t fwcfg_u64(uint16_t key);
uint16_t fwcfg_file(const char *name, uint32_t *size);

/* tree.c */
struct dt_prop { struct dt_prop *next; char *name; void *data; uint32_t len; };
struct dt_node {
    struct dt_node *parent, *child, *peer;
    char *name, *unit;
    struct dt_prop *props;
};
extern struct dt_node *dt_root;
struct dt_node *dt_node(struct dt_node *parent, const char *name, const char *unit);
struct dt_prop *dt_find_prop(struct dt_node *n, const char *name);
void dt_prop(struct dt_node *n, const char *name, const void *data, uint32_t len);
void dt_prop_str(struct dt_node *n, const char *name, const char *s);
void dt_prop_strs(struct dt_node *n, const char *name, const char *const *s);
void dt_prop_cells(struct dt_node *n, const char *name, const uint32_t *cells, int count);
void dt_prop_u32(struct dt_node *n, const char *name, uint32_t v);
int dt_path(struct dt_node *n, char *buf, int size);
struct dt_node *dt_find(const char *path);
struct dt_node *dt_cpu(void);
void dt_dump(void);

/* devtree.c */
struct pci_fn;
void build_tree(struct pci_fn *fns, int n);

void fw_log(const char *fmt, ...);
void log_serial(uint32_t macio);
const char *log_position(void);

/* pci.c */
struct pci_bar { uint32_t addr, size; uint8_t io, mem64, prefetch, reg; };
struct pci_fn {
    uint8_t devfn, header_type;
    uint16_t subsys_vendor, subsys_id;
    uint16_t vendor, device;
    uint32_t class_rev;
    uint8_t irq_pin, min_grant, max_latency, cache_line;
    uint16_t status, command;
    int nbars;
    struct pci_bar bar[6];
};
int pci_scan(struct pci_fn *fns, int max);

/* mmu.c: memory lists, translations, hashed page table */
struct dt_node;
extern uint32_t ram_size, htab_base;
void mmu_init(uint32_t ram, struct dt_node *memory, struct dt_node *cpu);
void mmu_reserve(uint32_t base, uint32_t size);
int mmu_translate(uint32_t virt, uint32_t *phys, uint32_t *mode);
void *v2p(uint32_t virt);
uint32_t mem_claim(uint32_t phys, uint32_t size, uint32_t align);
void mem_release(uint32_t phys, uint32_t size);
uint32_t virt_claim(uint32_t virt, uint32_t size, uint32_t align);
void virt_release(uint32_t virt, uint32_t size);
void mmu_map(uint32_t phys, uint32_t virt, uint32_t size, uint32_t mode);
void mmu_unmap(uint32_t virt, uint32_t size);
uint32_t cif_claim(uint32_t virt, uint32_t size, uint32_t align);
void cif_release(uint32_t virt, uint32_t size);
int mmu_fault(uint32_t ea, int instruction);
void mmu_flush(void);
void mmu_dump(void);

/* cif.c */
void cif_init(void);
int cif_handle(uint32_t vargs);

/* exc.S / boot.c */
void client_start(uint32_t entry, uint32_t stack, uint32_t msr);
void vectors_install(void);
int boot_rom_file(uint32_t addr);
void cache_sync(uint32_t addr, uint32_t len);

/* drivers.c */
void options_from_nvram(void);
void drivers_install(struct pci_fn *fns, int nfn, uint32_t loader, uint32_t loader_size);

/* console.c */
void console_init(uint32_t addr, uint32_t w, uint32_t h, uint32_t d, uint32_t lb);
void console_alert(const char *title);
void console_mark(void);
