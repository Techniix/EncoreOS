/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <Files.h>
#include <Processes.h>
#include <string.h>

#include "probe_rt.h"

static FILE *g_out;
static char g_suite[32];
static int g_fields;

/* Pascal string "Results:" (the oracle's results volume) */
static const unsigned char kResultsVol[] = {8, 'R','e','s','u','l','t','s',':'};

static FILE *open_result(const char *suffix, const char *mode)
{
    char path[96];
    FILE *f;

    /* Prefer the oracle's Results volume; fall back to our own folder. */
    sprintf(path, "Results:probe-%s.%s", g_suite, suffix);
    f = fopen(path, mode);
    if (f == NULL) {
        sprintf(path, "probe-%s.%s", g_suite, suffix);
        f = fopen(path, mode);
    }
    return f;
}

static void put_escaped(const char *s, long n)
{
    long i;
    fputc('"', g_out);
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\')
            fprintf(g_out, "\\%c", c);
        else if (c < 0x20 || c >= 0x7f)
            fprintf(g_out, "\\u%04x", c);   /* Mac Roman byte, not Unicode */
        else
            fputc(c, g_out);
    }
    fputc('"', g_out);
}

static void key(const char *k)
{
    if (g_fields++)
        fputc(',', g_out);
    put_escaped(k, (long)strlen(k));
    fputc(':', g_out);
}

void pr_open(const char *suite)
{
    strncpy(g_suite, suite, sizeof g_suite - 1);
    g_out = open_result("jsonl", "w");
}

void pr_close(int cases_run)
{
    FILE *done;
    if (g_out)
        fclose(g_out);
    done = open_result("done", "w");
    if (done) {
        fprintf(done, "{\"suite\":\"%s\",\"cases\":%d}\n", g_suite, cases_run);
        fclose(done);
    }
    /* Quit for real, so the EncoreOS Launcher can start the next suite
     * (a console app may otherwise stay open after main returns). */
    ExitToShell();
}

void pr_begin(const char *case_id)
{
    if (!g_out)
        return;
    fprintf(g_out, "{\"start\":\"%s\"}\n", case_id);
    fflush(g_out);
    /* Push the marker to disk too: if the case hangs the machine, Mac OS
     * never flushes the volume, and the host would see an empty file. */
    FlushVol(kResultsVol, 0);
    fprintf(g_out, "{\"case\":\"%s\",\"r\":{", case_id);
    g_fields = 0;
}

void pr_end(void)
{
    if (!g_out)
        return;
    fputs("}}\n", g_out);
    fflush(g_out);
}

void pr_int(const char *k, long v)            { if (g_out) { key(k); fprintf(g_out, "%ld", v); } }
void pr_uint(const char *k, unsigned long v)  { if (g_out) { key(k); fprintf(g_out, "%lu", v); } }
void pr_bool(const char *k, int v)            { if (g_out) { key(k); fputs(v ? "true" : "false", g_out); } }

void pr_hex(const char *k, const void *bytes, long n)
{
    const unsigned char *b = (const unsigned char *)bytes;
    long i;
    if (!g_out)
        return;
    key(k);
    fputc('"', g_out);
    for (i = 0; i < n; i++)
        fprintf(g_out, "%02x", b[i]);
    fputc('"', g_out);
}

void pr_cstr(const char *k, const char *s)
{
    if (!g_out)
        return;
    key(k);
    put_escaped(s, (long)strlen(s));
}

void pr_pstr(const char *k, const unsigned char *s)
{
    if (!g_out)
        return;
    key(k);
    put_escaped((const char *)s + 1, s[0]);
}

void pr_rect(const char *k, const Rect *r)
{
    if (!g_out)
        return;
    key(k);
    fprintf(g_out, "[%d,%d,%d,%d]", r->top, r->left, r->bottom, r->right);
}

void pr_point(const char *k, Point p)
{
    if (!g_out)
        return;
    key(k);
    fprintf(g_out, "[%d,%d]", p.v, p.h);
}

void pr_c2p(const char *c, unsigned char *p)
{
    size_t n = strlen(c);
    if (n > 255)
        n = 255;
    p[0] = (unsigned char)n;
    memcpy(p + 1, c, n);
}
