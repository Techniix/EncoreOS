/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * probe_rt: the runtime every generated probe application links against.
 *
 * A probe calls Toolbox routines with fixed inputs and records what comes
 * back as one JSON object per case, one per line, in
 * "Results:probe-<suite>.jsonl". When every case has run it writes
 * "Results:probe-<suite>.done", which the oracle harness waits for.
 *
 * Before each case a {"start": ...} line is written and flushed, so if a
 * case crashes the machine the last line on disk names it.
 *
 * Only values that are the same on every run may be recorded: never
 * addresses, tick counts or anything else that varies between boots.
 */
#ifndef ENCOREOS_PROBE_RT_H
#define ENCOREOS_PROBE_RT_H

#include <MacTypes.h>

void pr_open(const char *suite);
void pr_close(int cases_run);
void pr_begin(const char *case_id);
void pr_end(void);

void pr_int(const char *key, long value);
void pr_uint(const char *key, unsigned long value);
void pr_bool(const char *key, int value);
void pr_hex(const char *key, const void *bytes, long length);
void pr_cstr(const char *key, const char *text);
void pr_pstr(const char *key, const unsigned char *pascal_string);
void pr_rect(const char *key, const Rect *r);
void pr_point(const char *key, Point p);

#define PR_INT(k, v)   pr_int((k), (long)(v))
#define PR_UINT(k, v)  pr_uint((k), (unsigned long)(v))
#define PR_BOOL(k, v)  pr_bool((k), (v) ? 1 : 0)
#define PR_HEX(k, p, n) pr_hex((k), (p), (long)(n))
#define PR_STR(k, s)   pr_cstr((k), (s))
#define PR_PSTR(k, s)  pr_pstr((k), (const unsigned char *)(s))
#define PR_RECT(k, r)  pr_rect((k), &(r))
#define PR_POINT(k, p) pr_point((k), (p))

/* Build a Pascal string from a C literal into a Str255. */
void pr_c2p(const char *c, unsigned char *p);

#endif
