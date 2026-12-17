/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * fpcount: QEMU TCG plugin counting *executed* PowerPC floating-point and
 * AltiVec instructions, and how often FPSCR is actually consumed, while a
 * real guest (Mac OS 9 under qemu-system-ppc) runs. Complements the
 * static census (encoreos fpcensus): it measures what the lazy-FPSCR
 * design depends on, the dynamic ratio of FPSCR reads to FP arithmetic.
 *
 * Build: gcc -O2 -shared -fPIC $(pkg-config --cflags glib-2.0) \
 *            -I<qemu>/include/qemu -o libfpcount.so fpcount.c
 * Use:   qemu-system-ppc ... -plugin ./libfpcount.so -d plugin -D fp.log
 *
 * Written for EncoreOS by Techniix.
 */
#include <glib.h>
#include <inttypes.h>
#include <stdio.h>
#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

enum {
    C_ALL, C_ARITH, C_SINGLE, C_FUSED, C_DIV, C_CMP, C_CVT, C_MOVE,
    C_LOADSTORE, C_FPSCR_READ, C_RECORD, C_FPSCR_WRITE, C_ALTIVEC, C_MAX
};
static const char *const names[C_MAX] = {
    "instructions", "fp_arith", "fp_arith_single", "fused_madd", "fdiv",
    "fcmp", "frsp_fcti", "fmr_fneg_fabs", "fp_loadstore", "fpscr_reads",
    "fp_record_forms", "fpscr_writes", "altivec",
};

static struct qemu_plugin_scoreboard *score;
static qemu_plugin_u64 counters[C_MAX];

static void classify(uint32_t w, bool hits[C_MAX])
{
    unsigned p = w >> 26;
    unsigned a = (w >> 1) & 0x1F, x = (w >> 1) & 0x3FF;
    bool rc = w & 1;

    if (p == 4) {
        hits[C_ALTIVEC] = true;
        return;
    }
    if (p >= 48 && p <= 55) {
        hits[C_LOADSTORE] = true;
        return;
    }
    if (p == 31 && (x == 535 || x == 567 || x == 599 || x == 631 || x == 663 ||
                    x == 695 || x == 727 || x == 759 || x == 983)) {
        hits[C_LOADSTORE] = true;
        return;
    }
    if (p != 59 && p != 63) {
        return;
    }
    if (a >= 18 && a != 19 && a != 27) {        /* A-form arithmetic */
        if (a == 23) {                           /* fsel: no FPSCR effect */
            hits[C_MOVE] = true;
            return;
        }
        hits[C_ARITH] = true;
        hits[C_SINGLE] = p == 59;
        hits[C_FUSED] = a >= 28;
        hits[C_DIV] = a == 18;
        hits[C_RECORD] = rc;
        return;
    }
    if (p != 63) {
        return;
    }
    switch (x) {
    case 0: case 32:
        hits[C_CMP] = true;
        break;
    case 12: case 14: case 15:
        hits[C_CVT] = true;
        hits[C_RECORD] = rc;
        break;
    case 40: case 72: case 136: case 264:
        hits[C_MOVE] = true;
        break;
    case 583: case 64:                           /* mffs, mcrfs */
        hits[C_FPSCR_READ] = true;
        break;
    case 38: case 70: case 134: case 711:        /* mtfsb1 mtfsb0 mtfsfi mtfsf */
        hits[C_FPSCR_WRITE] = true;
        break;
    }
}

static void vcpu_tb_trans(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
    size_t n = qemu_plugin_tb_n_insns(tb);
    for (size_t i = 0; i < n; i++) {
        struct qemu_plugin_insn *insn = qemu_plugin_tb_get_insn(tb, i);
        uint8_t b[4];
        bool hits[C_MAX] = { [C_ALL] = true };
        if (qemu_plugin_insn_data(insn, b, 4) != 4) {
            continue;
        }
        classify((uint32_t)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3], hits);
        for (int c = 0; c < C_MAX; c++) {
            if (hits[c]) {
                qemu_plugin_register_vcpu_insn_exec_inline_per_vcpu(
                    insn, QEMU_PLUGIN_INLINE_ADD_U64, counters[c], 1);
            }
        }
    }
}

static void plugin_exit(qemu_plugin_id_t id, void *p)
{
    g_autoptr(GString) out = g_string_new("fpcount:");
    uint64_t v[C_MAX];
    for (int c = 0; c < C_MAX; c++) {
        v[c] = qemu_plugin_u64_sum(counters[c]);
        g_string_append_printf(out, " %s=%" PRIu64, names[c], v[c]);
    }
    if (v[C_ARITH]) {
        g_string_append_printf(out, " reads_per_1000_arith=%.3f",
                               1000.0 * (v[C_FPSCR_READ] + v[C_RECORD]) / v[C_ARITH]);
    }
    g_string_append(out, "\n");
    qemu_plugin_outs(out->str);
    qemu_plugin_scoreboard_free(score);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,
                                           const qemu_info_t *info,
                                           int argc, char **argv)
{
    score = qemu_plugin_scoreboard_new(sizeof(uint64_t) * C_MAX);
    for (int c = 0; c < C_MAX; c++) {
        counters[c] = (qemu_plugin_u64){ score, c * sizeof(uint64_t) };
    }
    qemu_plugin_register_vcpu_tb_trans_cb(id, vcpu_tb_trans);
    qemu_plugin_register_atexit_cb(id, plugin_exit, NULL);
    return 0;
}
