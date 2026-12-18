/*
 * ciftrace: QEMU TCG plugin that logs Open Firmware client-interface calls.
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Usage: -plugin ./libciftrace.so,addr=0xfff025d0,out=/tmp/cif.txt
 *   addr: the client-interface entry (the EncoreOS loader prints it)
 *   out:  file for the report (service and string-argument counts)
 *
 * On every execution of the entry instruction it reads r3, the address of
 * the CHRP argument array { service-name, nargs, nret, args... }, and
 * records the service name; for services whose first or second argument
 * is a string (finddevice, getprop, getproplen, nextprop, setprop,
 * interpret, open, call-method, canon), it records that string too.
 * Names and counts only, no code or data from the firmware or the ROM.
 */
#include <glib.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

static uint64_t entry;
static const char *outpath = "/tmp/cif.txt";
static GHashTable *counts;
static GMutex lock;
static struct qemu_plugin_register *r3;
static GString *sequence;   /* first calls in order, for reading the flow */
static unsigned seqn;

static uint32_t rd32(uint64_t va, bool *ok)
{
    GByteArray *b = g_byte_array_new();
    uint32_t v = 0;
    *ok = qemu_plugin_read_memory_vaddr(va, b, 4) && b->len == 4;
    if (*ok) {
        v = ((uint32_t)b->data[0] << 24) | (b->data[1] << 16) |
            (b->data[2] << 8) | b->data[3];
    }
    g_byte_array_free(b, TRUE);
    return v;
}

static char *rdstr(uint64_t va)
{
    GString *s = g_string_new(NULL);
    for (int i = 0; i < 96; i++) {
        GByteArray *b = g_byte_array_new();
        bool ok = qemu_plugin_read_memory_vaddr(va + i, b, 1) && b->len == 1;
        char c = ok ? (char)b->data[0] : 0;
        g_byte_array_free(b, TRUE);
        if (!c) break;
        g_string_append_c(s, (c >= 32 && c < 127) ? c : '?');
    }
    return g_string_free(s, FALSE);
}

static bool string_arg(const char *svc, int *which)
{
    static const struct { const char *n; int a; } t[] = {
        {"finddevice", 0}, {"getprop", 1}, {"getproplen", 1}, {"nextprop", 1},
        {"setprop", 1}, {"interpret", 0}, {"open", 0}, {"call-method", 0},
        {"canon", 0},
    };
    for (size_t i = 0; i < G_N_ELEMENTS(t); i++) {
        if (!strcmp(svc, t[i].n)) { *which = t[i].a; return true; }
    }
    return false;
}

static void on_entry(unsigned int vcpu, void *udata)
{
    GByteArray *rb = g_byte_array_new();
    int n = qemu_plugin_read_register(r3, rb);
    uint64_t args = 0;
    for (int i = 0; i < n; i++) args = (args << 8) | rb->data[i];
    g_byte_array_free(rb, TRUE);
    args &= 0xffffffffu;

    bool ok;
    uint32_t namep = rd32(args, &ok);
    if (!ok) return;
    char *svc = rdstr(namep);
    char *key;
    int which;
    if (string_arg(svc, &which)) {
        uint32_t ap = rd32(args + 12 + 4 * which, &ok);
        char *a = ok ? rdstr(ap) : g_strdup("?");
        key = g_strdup_printf("%s \"%s\"", svc, a);
        g_free(a);
    } else {
        key = g_strdup(svc);
    }
    g_mutex_lock(&lock);
    gpointer old = g_hash_table_lookup(counts, key);
    g_hash_table_replace(counts, g_strdup(key), GUINT_TO_POINTER(GPOINTER_TO_UINT(old) + 1));
    if (seqn++ < 400) g_string_append_printf(sequence, "%s\n", key);
    g_mutex_unlock(&lock);
    g_free(key);
    g_free(svc);
}

static void tb_trans(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
    size_t n = qemu_plugin_tb_n_insns(tb);
    for (size_t i = 0; i < n; i++) {
        struct qemu_plugin_insn *insn = qemu_plugin_tb_get_insn(tb, i);
        if (qemu_plugin_insn_vaddr(insn) == entry) {
            qemu_plugin_register_vcpu_insn_exec_cb(insn, on_entry,
                                                   QEMU_PLUGIN_CB_R_REGS, NULL);
        }
    }
}

static void vcpu_init(qemu_plugin_id_t id, unsigned int vcpu)
{
    GArray *regs = qemu_plugin_get_registers();
    for (guint i = 0; i < regs->len; i++) {
        qemu_plugin_reg_descriptor *d = &g_array_index(regs, qemu_plugin_reg_descriptor, i);
        if (!strcmp(d->name, "r3")) r3 = d->handle;
    }
    g_array_free(regs, TRUE);
}

static gint by_count(gconstpointer a, gconstpointer b, gpointer h)
{
    guint ca = GPOINTER_TO_UINT(g_hash_table_lookup(h, *(char **)a));
    guint cb = GPOINTER_TO_UINT(g_hash_table_lookup(h, *(char **)b));
    return cb > ca ? 1 : cb < ca ? -1 : strcmp(*(char **)a, *(char **)b);
}

static void at_exit(qemu_plugin_id_t id, void *p)
{
    FILE *f = fopen(outpath, "w");
    if (!f) return;
    GPtrArray *keys = g_ptr_array_new();
    GHashTableIter it; gpointer k, v;
    g_hash_table_iter_init(&it, counts);
    while (g_hash_table_iter_next(&it, &k, &v)) g_ptr_array_add(keys, k);
    g_ptr_array_sort_with_data(keys, by_count, counts);
    fprintf(f, "# count  service \"string argument\"\n");
    for (guint i = 0; i < keys->len; i++) {
        fprintf(f, "%7u  %s\n",
                GPOINTER_TO_UINT(g_hash_table_lookup(counts, keys->pdata[i])),
                (char *)keys->pdata[i]);
    }
    fprintf(f, "\n# first calls in order\n%s", sequence->str);
    fclose(f);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,
                                           const qemu_info_t *info,
                                           int argc, char **argv)
{
    for (int i = 0; i < argc; i++) {
        if (g_str_has_prefix(argv[i], "addr=")) entry = g_ascii_strtoull(argv[i] + 5, NULL, 0);
        else if (g_str_has_prefix(argv[i], "out=")) outpath = g_strdup(argv[i] + 4);
    }
    if (!entry) { fprintf(stderr, "ciftrace: addr= required\n"); return -1; }
    counts = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    sequence = g_string_new(NULL);
    qemu_plugin_register_vcpu_init_cb(id, vcpu_init);
    qemu_plugin_register_vcpu_tb_trans_cb(id, tb_trans);
    qemu_plugin_register_atexit_cb(id, at_exit, NULL);
    return 0;
}
