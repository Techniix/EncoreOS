/* Copyright (c) 2026 Techniix. SPDX-License-Identifier: GPL-2.0-or-later */
/* Dump all registers the first time the guest executes addr=. */
#include <glib.h>
#include <stdio.h>
#include <qemu-plugin.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
static uint64_t addr; static int done; static GArray *regs;
static void hit(unsigned int v, void *u)
{
    if (done) return; done = 1;
    if (!regs) regs = qemu_plugin_get_registers();
    FILE *f = fopen("/tmp/regsat.txt", "w");
    for (guint i = 0; i < regs->len; i++) {
        qemu_plugin_reg_descriptor *d = &g_array_index(regs, qemu_plugin_reg_descriptor, i);
        GByteArray *b = g_byte_array_new();
        int n = qemu_plugin_read_register(d->handle, b);
        uint64_t val = 0;
        for (int k = 0; k < n; k++) val = val << 8 | b->data[k];
        fprintf(f, "%s %llx\n", d->name, (unsigned long long)val);
        g_byte_array_free(b, TRUE);
    }
    fclose(f);
}
static void tr(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
    for (size_t i = 0; i < qemu_plugin_tb_n_insns(tb); i++) {
        struct qemu_plugin_insn *in = qemu_plugin_tb_get_insn(tb, i);
        if (qemu_plugin_insn_vaddr(in) == addr)
            qemu_plugin_register_vcpu_insn_exec_cb(in, hit, QEMU_PLUGIN_CB_R_REGS, NULL);
    }
}
static void init(qemu_plugin_id_t id, unsigned int v) { regs = qemu_plugin_get_registers(); }
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *i, int c, char **a)
{
    for (int k = 0; k < c; k++) if (g_str_has_prefix(a[k], "addr=")) addr = g_ascii_strtoull(a[k] + 5, NULL, 0);
    qemu_plugin_register_vcpu_init_cb(id, init);
    qemu_plugin_register_vcpu_tb_trans_cb(id, tr); return 0;
}
