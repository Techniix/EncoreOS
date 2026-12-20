#include "../core/powercore.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define EQ(a, b) do { if (strcmp((a), (b))) { fprintf(stderr, "%d: \"%s\" != \"%s\"\n", __LINE__, (a), (b)); fails++; } } while (0)
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    char b[96];
    pc_status s = { 0, 1, 60, 155, 88, 212, 80, 1, "discharging", "balanced" };
    pc_status desk = { 1, 0, 0, 0, 0, 0, 0, 0, "none", "" };
    int last = 0;

    pc_hmm(155, b, sizeof b); EQ(b, "2:35");
    pc_hmm(5, b, sizeof b); EQ(b, "0:05");
    pc_hmm(0, b, sizeof b); EQ(b, "");
    pc_cell_text(&s, PC_SHOW_PERCENT, b, sizeof b); EQ(b, "60%");
    pc_cell_text(&s, PC_SHOW_TIME, b, sizeof b); EQ(b, "2:35");
    pc_cell_text(&s, PC_SHOW_NOTHING, b, sizeof b); EQ(b, "");
    pc_cell_text(&desk, PC_SHOW_PERCENT, b, sizeof b); EQ(b, "");
    pc_head(&s, b, sizeof b); EQ(b, "Battery: 60% (On Battery)");
    pc_time_line(&s, b, sizeof b); EQ(b, "About 2 hours 35 minutes left");
    pc_condition(&s, b, sizeof b); EQ(b, "Battery condition: Good (88% of new)");
    pc_head(&desk, b, sizeof b); EQ(b, "Power: Mains (no battery)");

    s.minutes = 0;
    pc_cell_text(&s, PC_SHOW_TIME, b, sizeof b); EQ(b, "60%");      /* time unknown: percentage */
    pc_time_line(&s, b, sizeof b); EQ(b, "");
    strcpy(s.state, "charging"); s.ac = 1; s.minutes = 41;
    pc_head(&s, b, sizeof b); EQ(b, "Battery: 60% (Charging)");
    pc_time_line(&s, b, sizeof b); EQ(b, "About 41 minutes until full");
    s.minutes = 60;
    pc_time_line(&s, b, sizeof b); EQ(b, "About 1 hour until full");
    strcpy(s.state, "not-charging"); s.percent = 80;
    pc_head(&s, b, sizeof b); EQ(b, "Battery: 80% (Held at the charge limit)");
    strcpy(s.state, "full"); s.percent = 100; s.health = 55;
    pc_head(&s, b, sizeof b); EQ(b, "Battery: 100% (Charged)");
    pc_condition(&s, b, sizeof b); EQ(b, "Battery condition: Replace Soon (55% of new)");

    /* warnings: once at 10 %, once at 5 %, reset by charging */
    strcpy(s.state, "discharging"); s.ac = 0;
    s.percent = 30; CHECK(pc_warning(&s, &last) == 0);
    s.percent = 10; CHECK(pc_warning(&s, &last) == 1);
    s.percent = 9;  CHECK(pc_warning(&s, &last) == 0);
    s.percent = 5;  CHECK(pc_warning(&s, &last) == 2);
    s.percent = 4;  CHECK(pc_warning(&s, &last) == 0);
    strcpy(s.state, "charging"); CHECK(pc_warning(&s, &last) == 0 && last == 0);
    strcpy(s.state, "discharging"); s.percent = 3; CHECK(pc_warning(&s, &last) == 2);

    CHECK(pc_fill(0, 18) == 0 && pc_fill(1, 18) == 1 && pc_fill(50, 18) == 9);
    CHECK(pc_fill(99, 18) == 17 && pc_fill(100, 18) == 18);

    if (fails) return 1;
    puts("powercore: all tests passed");
    return 0;
}
