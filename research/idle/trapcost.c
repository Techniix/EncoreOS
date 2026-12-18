/* Copyright (c) 2026 Techniix. SPDX-License-Identifier: GPL-2.0-or-later
 * Measure guest instructions spent handling program-check traps from given PCs. */
#include <glib.h>
#include <stdio.h>
#include <qemu-plugin.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
static uint64_t total, in_trap_insns, traps, unmatched;
static uint64_t ret_pc; static int in_trap;
static uint64_t pcs[8]; static int npcs;
static gint64 t_start, t_end; static int active; static uint64_t ticks;
static void tick(void){ if((++ticks & 4095)==0){ gint64 t=g_get_monotonic_time(); active = t>=t_start && t<t_end; } }
static void tb_exec(unsigned int v, void *ud)
{
    uint64_t pc = ((uint64_t *)ud)[0], n = ((uint64_t *)ud)[1];
    tick(); if (!active) { in_trap = 0; return; }
    total += n;
    if (in_trap) {
        if (pc == ret_pc) in_trap = 0;
        else in_trap_insns += n;
    }
}
static void tb_trans(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
    uint64_t *ud = g_new(uint64_t, 2);
    ud[0] = qemu_plugin_tb_vaddr(tb); ud[1] = qemu_plugin_tb_n_insns(tb);
    qemu_plugin_register_vcpu_tb_exec_cb(tb, tb_exec, QEMU_PLUGIN_CB_NO_REGS, ud);
}
static void discon(qemu_plugin_id_t id, unsigned int v, enum qemu_plugin_discon_type t,
                   uint64_t from, uint64_t to)
{
    if (t != QEMU_PLUGIN_DISCON_EXCEPTION || !active) return;
    for (int i = 0; i < npcs; i++) if (from == pcs[i]) {
        if (in_trap) unmatched++;
        in_trap = 1; ret_pc = from + 4; traps++; return;
    }
}
static void fin(qemu_plugin_id_t id, void *p)
{
    fprintf(stderr, "trapcost: total=%lu trap_insns=%lu traps=%lu unmatched=%lu per_trap=%.1f share=%.1f%%\n",
        total, in_trap_insns, traps, unmatched, traps ? (double)in_trap_insns / traps : 0,
        total ? 100.0 * in_trap_insns / total : 0);
}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *i, int argc, char **argv)
{
    for (int k = 0; k < argc && npcs < 8; k++)
        if (g_str_has_prefix(argv[k], "pc=")) pcs[npcs++] = g_ascii_strtoull(argv[k] + 3, NULL, 0);
    t_start = g_get_monotonic_time() + 160 * G_USEC_PER_SEC; t_end = t_start + 20 * G_USEC_PER_SEC;
    qemu_plugin_register_vcpu_tb_trans_cb(id, tb_trans);
    qemu_plugin_register_vcpu_discon_cb(id, QEMU_PLUGIN_DISCON_EXCEPTION, discon);
    qemu_plugin_register_atexit_cb(id, fin, NULL);
    return 0;
}
