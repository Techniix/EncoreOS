/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * pages: QEMU TCG plugin counting executed guest instructions per block of
 * code (start address, length), for finding out where a running Mac OS
 * spends its time. Each time /tmp/plug/mark appears the counts are written
 * to /tmp/plug/out.N and start from zero.
 *
 * Addresses and counts only: no code is recorded (docs/clean-room.md).
 *
 * Written for EncoreOS by Techniix.
 */
#include <glib.h>
#include <stdio.h>
#include <unistd.h>
#include <qemu-plugin.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
typedef struct { guint64 n; guint32 k, first; } C;
static GHashTable *h; static GMutex m;
static void ex(unsigned v, void *u) { C *c = u; c->n += c->k; }
static void tb(qemu_plugin_id_t id, struct qemu_plugin_tb *t)
{
    guint32 a = qemu_plugin_tb_vaddr(t), k = qemu_plugin_tb_n_insns(t); C *c;
    guint64 key = (guint64)a << 32 | k; g_mutex_lock(&m);
    c = g_hash_table_lookup(h, &key);
    if (!c) { guint64 *p = g_new(guint64, 1); *p = key; c = g_new0(C, 1); c->k = k; g_hash_table_insert(h, p, c); }
    g_mutex_unlock(&m);
    qemu_plugin_register_vcpu_tb_exec_cb(t, ex, QEMU_PLUGIN_CB_NO_REGS, c);
}
static gpointer watch(gpointer u)
{
    int n = 0; char p[200];
    for (;;) { usleep(200000); if (access("/tmp/plug/mark", F_OK)) continue; unlink("/tmp/plug/mark");
        snprintf(p, sizeof p, "/tmp/plug/out.%d", n++); FILE *f = fopen(p, "w"); GHashTableIter i; gpointer k, v;
        g_mutex_lock(&m); g_hash_table_iter_init(&i, h);
        while (g_hash_table_iter_next(&i, &k, &v)) { C *c = v; if (c->n) fprintf(f, "%08x %u %lu\n", (guint32)(*(guint64 *)k >> 32), c->k, c->n); c->n = 0; }
        g_mutex_unlock(&m); fclose(f); }
    return NULL;
}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *i, int c, char **v)
{ h = g_hash_table_new(g_int64_hash, g_int64_equal); g_thread_new("w", watch, NULL); qemu_plugin_register_vcpu_tb_trans_cb(id, tb); return 0; }
