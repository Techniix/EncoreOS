/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "powercore.h"

#include <stdio.h>
#include <string.h>

void pc_hmm(uint32_t minutes, char *out, size_t cap)
{
    if (!minutes) { if (cap) out[0] = 0; return; }
    snprintf(out, cap, "%lu:%02lu", (unsigned long)(minutes / 60), (unsigned long)(minutes % 60));
}

void pc_cell_text(const pc_status *s, int mode, char *out, size_t cap)
{
    if (!cap) return;
    out[0] = 0;
    if (!s->batteries || mode == PC_SHOW_NOTHING) return;
    if (mode == PC_SHOW_TIME && s->minutes && (!strcmp(s->state, "discharging") || !strcmp(s->state, "charging")))
        pc_hmm(s->minutes, out, cap);
    else
        snprintf(out, cap, "%lu%%", (unsigned long)s->percent);
}

static const char *StateWord(const pc_status *s)
{
    if (!strcmp(s->state, "charging")) return "Charging";
    if (!strcmp(s->state, "full")) return "Charged";
    if (!strcmp(s->state, "not-charging"))
        return s->limit && s->percent + 2 >= s->limit ? "Held at the charge limit" : "Not Charging";
    return s->ac ? "Not Charging" : "On Battery";
}

void pc_head(const pc_status *s, char *out, size_t cap)
{
    if (!s->batteries) { snprintf(out, cap, "Power: Mains (no battery)"); return; }
    snprintf(out, cap, "Battery: %lu%% (%s)", (unsigned long)s->percent, StateWord(s));
}

static int Words(uint32_t minutes, char *out, size_t cap)
{
    unsigned long h = minutes / 60, m = minutes % 60;
    if (h && m) return snprintf(out, cap, "%lu hour%s %lu minute%s", h, h == 1 ? "" : "s", m, m == 1 ? "" : "s");
    if (h) return snprintf(out, cap, "%lu hour%s", h, h == 1 ? "" : "s");
    return snprintf(out, cap, "%lu minute%s", m, m == 1 ? "" : "s");
}

void pc_time_line(const pc_status *s, char *out, size_t cap)
{
    char w[48];
    if (!cap) return;
    out[0] = 0;
    if (!s->batteries || !s->minutes) return;
    Words(s->minutes, w, sizeof w);
    if (!strcmp(s->state, "discharging")) snprintf(out, cap, "About %s left", w);
    else if (!strcmp(s->state, "charging")) snprintf(out, cap, "About %s until full", w);
}

void pc_condition(const pc_status *s, char *out, size_t cap)
{
    const char *w;
    if (!cap) return;
    out[0] = 0;
    if (!s->batteries || !s->health) return;
    w = s->health >= 80 ? "Good" : s->health >= 60 ? "Fair" : "Replace Soon";
    snprintf(out, cap, "Battery condition: %s (%lu%% of new)", w, (unsigned long)s->health);
}

int pc_warning(const pc_status *s, int *last)
{
    int level;
    if (!s->batteries || strcmp(s->state, "discharging")) { *last = 0; return 0; }
    level = s->percent <= 5 ? 2 : s->percent <= 10 ? 1 : 0;
    if (level > *last) { *last = level; return level; }
    if (level < *last && level == 0) *last = 0;
    return 0;
}

int pc_fill(uint32_t percent, int width)
{
    int f;
    if (percent == 0 || width <= 0) return 0;
    if (percent >= 100) return width;
    f = (int)((percent * (uint32_t)width + 50) / 100);
    if (f < 1) f = 1;
    if (f >= width) f = width - 1;
    return f;
}
