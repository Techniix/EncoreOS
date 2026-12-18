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
void dt_dump(void);

/* devtree.c */
struct pci_fn;
void build_tree(struct pci_fn *fns, int n);

void fw_log(const char *fmt, ...);

/* pci.c */
struct pci_bar { uint32_t addr, size; uint8_t io, mem64, prefetch, reg; };
struct pci_fn {
    uint8_t devfn, header_type;
    uint16_t subsys_vendor, subsys_id;
    uint16_t vendor, device;
    uint32_t class_rev;
    uint8_t irq_pin, min_grant, max_latency, cache_line;
    uint16_t status;
    int nbars;
    struct pci_bar bar[6];
};
int pci_scan(struct pci_fn *fns, int max);
