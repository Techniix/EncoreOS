/*
 * EncoreOS firmware: the device tree (IEEE 1275 terms: nodes with
 * properties). Phandles are node addresses, as in OpenBIOS.
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "fw.h"

struct dt_node *dt_root;

struct dt_node *dt_node(struct dt_node *parent, const char *name, const char *unit)
{
    struct dt_node *n = fw_alloc(sizeof *n);
    n->name = fw_strdup(name);
    n->unit = unit ? fw_strdup(unit) : NULL;
    n->parent = parent;
    if (parent) {
        struct dt_node **pp = &parent->child;
        while (*pp) pp = &(*pp)->peer;
        *pp = n;
    } else {
        dt_root = n;
    }
    dt_prop_str(n, "name", name);
    return n;
}

struct dt_prop *dt_find_prop(struct dt_node *n, const char *name)
{
    for (struct dt_prop *p = n->props; p; p = p->next)
        if (fw_strcmp(p->name, name) == 0) return p;
    return NULL;
}

void dt_prop(struct dt_node *n, const char *name, const void *data, uint32_t len)
{
    struct dt_prop *p = dt_find_prop(n, name);
    if (!p) {
        p = fw_alloc(sizeof *p);
        p->name = fw_strdup(name);
        struct dt_prop **pp = &n->props;
        while (*pp) pp = &(*pp)->next;
        *pp = p;
    }
    p->data = fw_alloc(len ? len : 1);
    memcpy(p->data, data, len);
    p->len = len;
}

void dt_prop_str(struct dt_node *n, const char *name, const char *s)
{
    dt_prop(n, name, s, fw_strlen(s) + 1);
}

/* Several NUL-terminated strings, e.g. "compatible"; list ends with NULL */
void dt_prop_strs(struct dt_node *n, const char *name, const char *const *s)
{
    uint32_t len = 0;
    for (int i = 0; s[i]; i++) len += fw_strlen(s[i]) + 1;
    char *buf = fw_alloc(len), *q = buf;
    for (int i = 0; s[i]; i++) { uint32_t l = fw_strlen(s[i]) + 1; memcpy(q, s[i], l); q += l; }
    dt_prop(n, name, buf, len);
}

void dt_prop_cells(struct dt_node *n, const char *name, const uint32_t *cells, int count)
{
    dt_prop(n, name, cells, count * 4);   /* big-endian host: cells as is */
}

void dt_prop_u32(struct dt_node *n, const char *name, uint32_t v)
{
    dt_prop_cells(n, name, &v, 1);
}

/* path of a node: /name@unit/... */
int dt_path(struct dt_node *n, char *buf, int size)
{
    char tmp[256];
    int len = 0;
    if (!n->parent) { if (size > 1) { buf[0] = '/'; buf[1] = 0; } return 1; }
    len = dt_path(n->parent, tmp, sizeof tmp);
    if (len == 1) len = 0;
    tmp[len++] = '/';
    for (const char *s = n->name; *s && len < 250; ) tmp[len++] = *s++;
    if (n->unit) { tmp[len++] = '@'; for (const char *s = n->unit; *s && len < 254; ) tmp[len++] = *s++; }
    tmp[len] = 0;
    if (len >= size) len = size - 1;
    memcpy(buf, tmp, len);
    buf[len] = 0;
    return len;
}

/* Find by path ("/pci@f2000000/mac-io@c"); unit addresses optional */
struct dt_node *dt_find(const char *path)
{
    struct dt_node *n = dt_root;
    if (!n || *path != '/') return NULL;
    while (*path == '/') path++;
    while (*path && n) {
        const char *end = path;
        while (*end && *end != '/') end++;
        const char *at = path;
        while (at < end && *at != '@') at++;
        struct dt_node *c;
        for (c = n->child; c; c = c->peer) {
            int nl = at - path;
            if (fw_strncmp(c->name, path, nl) || c->name[nl]) continue;
            if (at < end) {
                int ul = end - at - 1;
                if (!c->unit || fw_strncmp(c->unit, at + 1, ul) || c->unit[ul]) continue;
            }
            break;
        }
        n = c;
        path = end;
        while (*path == '/') path++;
    }
    return n;
}

/* Text dump in the format of research/ofw/devtree-paravirt-openbios.txt */
static void dump_node(struct dt_node *n)
{
    char path[256];
    dt_path(n, path, sizeof path);
    fw_log("NODE %s\n", path);
    for (struct dt_prop *p = n->props; p; p = p->next) {
        fw_log("  %s [%4x] ", p->name, p->len);
        for (uint32_t i = 0; i < p->len && i < 64; i++) fw_log("%2x", ((uint8_t *)p->data)[i]);
        fw_log("\n");
    }
    for (struct dt_node *c = n->child; c; c = c->peer) dump_node(c);
}

void dt_dump(void)
{
    if (dt_root) dump_node(dt_root);
    fw_log("END\n");
}

/* The processor, by whatever name (devtree.c) */
struct dt_node *dt_cpu(void)
{
    struct dt_node *cpus = dt_find("/cpus");
    return cpus ? cpus->child : NULL;
}
