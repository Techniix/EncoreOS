/* Copyright (c) 2026 Techniix. SPDX-License-Identifier: GPL-2.0-or-later
 * Histogram of executed guest instructions by 64 KiB region during a 20 s window. */
#include <glib.h>
#include <stdio.h>
#include <qemu-plugin.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
static GHashTable *h; static gint64 t0, t1; static int active; static uint64_t ticks;
static void ex(unsigned int v, void *ud)
{
    if ((++ticks & 4095) == 0) { gint64 t = g_get_monotonic_time(); active = t >= t0 && t < t1; }
    if (!active) return;
    uint64_t *d = ud; gpointer k = GSIZE_TO_POINTER(d[0] >> 16);
    g_hash_table_replace(h, k, GSIZE_TO_POINTER(GPOINTER_TO_SIZE(g_hash_table_lookup(h, k)) + d[1]));
}
static void tr(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
    uint64_t *d = g_new(uint64_t, 2); d[0] = qemu_plugin_tb_vaddr(tb); d[1] = qemu_plugin_tb_n_insns(tb);
    qemu_plugin_register_vcpu_tb_exec_cb(tb, ex, QEMU_PLUGIN_CB_NO_REGS, d);
}
static gint cmp(gconstpointer a, gconstpointer b, gpointer u)
{ gsize x = GPOINTER_TO_SIZE(g_hash_table_lookup(h, *(gpointer*)a)), y = GPOINTER_TO_SIZE(g_hash_table_lookup(h, *(gpointer*)b)); return y > x ? 1 : y < x ? -1 : 0; }
static void fin(qemu_plugin_id_t id, void *p)
{
    GPtrArray *k = g_hash_table_get_keys_as_ptr_array(h); g_ptr_array_sort_with_data(k, cmp, NULL);
    for (guint i = 0; i < k->len && i < 15; i++)
        fprintf(stderr, "region %08lx: %lu insns/s\n", (unsigned long)(GPOINTER_TO_SIZE(k->pdata[i]) << 16),
                (unsigned long)GPOINTER_TO_SIZE(g_hash_table_lookup(h, k->pdata[i])) / 20);
}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *i, int c, char **v)
{
    h = g_hash_table_new(NULL, NULL); t0 = g_get_monotonic_time() + 160 * G_USEC_PER_SEC; t1 = t0 + 20 * G_USEC_PER_SEC;
    qemu_plugin_register_vcpu_tb_trans_cb(id, tr); qemu_plugin_register_atexit_cb(id, fin, NULL); return 0;
}
