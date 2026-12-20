#include "../core/afpmount.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); fails++; } } while (0)
static unsigned G16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

int main(void)
{
    uint8_t b[256];
    const uint8_t ip[4] = { 10, 0, 2, 2 };
    size_t n = afp_mount_info(b, sizeof b, "EncoreOS PC", ip, 548, "Acer");
    unsigned alt;
    CHECK(n > 30 && n % 2 == 0 && G16(b) == n);
    CHECK(!memcmp(b + 2, "afpm", 4) && G16(b + 6) == 0x81 && G16(b + 10) == 1);
    CHECK(b[G16(b + 12)] == 1 && b[G16(b + 12) + 1] == '*');
    CHECK(b[G16(b + 14)] == 11 && !memcmp(b + G16(b + 14) + 1, "EncoreOS PC", 11));
    CHECK(b[G16(b + 16)] == 4 && !memcmp(b + G16(b + 16) + 1, "Acer", 4));
    CHECK(b[G16(b + 18)] == 0 && b[G16(b + 20)] == 0 && b[G16(b + 22)] == 0);
    CHECK(G16(b + 24) == 1 && b[G16(b + 26)] == 15);
    alt = G16(b + 28);
    CHECK(alt % 2 == 0 && b[alt] == 0 && b[alt + 1] == 1 && b[alt + 2] == 8 && b[alt + 3] == 2);
    CHECK(!memcmp(b + alt + 4, ip, 4) && G16(b + alt + 8) == 548);
    /* every string starts on an even offset */
    for (int f = 12; f <= 26; f += 2) if (f != 24) CHECK(G16(b + f) % 2 == 0);
    CHECK(afp_mount_info(b, sizeof b, "S", ip, 548, "") == 0);
    CHECK(afp_mount_info(b, sizeof b, "S", ip, 548, "This name is far too long for AFP") == 0);
    CHECK(afp_mount_info(b, 64, "S", ip, 548, "Acer") == 0);
    if (fails) return 1;
    puts("afpmount: all tests passed");
    return 0;
}
