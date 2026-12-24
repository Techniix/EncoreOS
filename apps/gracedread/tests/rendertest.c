/*
 * Grace & Dread: draws a world after some years into image files (PPM), for
 * looking at the art without EncoreOS: the map at two zooms and with each
 * overlay, the powers palette, and the Evolution window.
 *
 *   gracedread-rendertest [outdir] [ticks]
 *
 * SPDX-License-Identifier: MIT
 */
#include "../art.h"
#include "../pages.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FwWorld w;

static void save(const char *dir, const char *name, const uint32_t *px, int wd, int ht, int stride)
{
    char path[512];
    FILE *f;
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    if (!(f = fopen(path, "wb")))
        return;
    fprintf(f, "P6\n%d %d\n255\n", wd, ht);
    for (int y = 0; y < ht; y++)
        for (int x = 0; x < wd; x++) {
            uint32_t c = px[(size_t)y * (size_t)stride + x];
            unsigned char b[3] = { (unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c };
            fwrite(b, 1, 3, f);
        }
    fclose(f);
}

static void cmd(int t, int player, int op, int p, int x, int y, int br)
{
    FwCommand k = { (uint32_t)t, (uint8_t)player, (uint8_t)p, (uint8_t)br, (uint8_t)op, (int16_t)x, (int16_t)y, 0, 0 };
    fw_command(&w, &k);
}

static int land(int n, int *x, int *y)
{
    for (int k = 0; k < 20000; k++) {
        uint32_t r = (uint32_t)fw_mix(0x1234 + (uint64_t)n * 7919 + (uint64_t)k);
        int tx = (int)(r % (uint32_t)w.w), ty = (int)((r >> 16) % (uint32_t)w.h);
        if (fw_ctile(&w, tx, ty)->terrain == T_GRASS) {
            *x = tx;
            *y = ty;
            return 1;
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    int ticks = argc > 2 ? atoi(argv[2]) : 3000, W = 960, H = 640, x, y, fx = 0, fy = 0;
    static const int peoples[] = { P_FOLK, P_SYLVAN, P_STOUT, P_GRIM, P_ORC, P_OGRE, P_SKY, P_MER };
    uint32_t *px = calloc((size_t)W * H, 4);
    FwView v;
    FwPalette pal = { TAB_LAND, P_RAISE, 1, -1, 0 };
    fw_generate(&w, 777, SZ_SMALL);
    w.almighty = 1;
    for (int i = 0; i < 12; i++)
        if (land(i, &x, &y))
            cmd(1 + i, 0, C_POWER, peoples[i % 8], x, y, 2);
    for (int f = 0; f < FAM_COUNT; f++)
        cmd(5, 0, C_EVOLVE, f, 1, f & 1, 0);
    for (int t = 0; t < ticks; t++) {
        fw_tick(&w, 4);
        fw_render_take_fx(&w);
        w.nfx = 0;
    }
    /* a busy moment to look at: fire, a meteor, rain, lightning, a tornado, a dragon */
    for (int v2 = 0; v2 < FW_MAX_VILLAGES; v2++)
        if (w.vil[v2].alive) {
            fx = w.vil[v2].cx;
            fy = w.vil[v2].cy;
            break;
        }
    cmd((int)w.tick, 0, C_POWER, P_FIRE, fx + 6, fy + 4, 1);
    cmd((int)w.tick, 0, C_POWER, P_METEOR, fx - 8, fy - 5, 1);
    cmd((int)w.tick, 0, C_POWER, P_TORNADO, fx + 10, fy - 6, 1);
    cmd((int)w.tick, 0, C_POWER, P_DRAGON, fx - 4, fy + 8, 0);
    cmd((int)w.tick, 0, C_POWER, P_BLESS, fx, fy, 2);
    cmd((int)w.tick + 6, 0, C_POWER, P_LIGHTNING, fx + 3, fy - 3, 0);
    cmd((int)w.tick + 7, 0, C_POWER, P_RAIN, fx - 10, fy + 2, 2);
    memset(&v, 0, sizeof v);
    v.x = FW_TOOLBAR_W;
    v.w = W - FW_TOOLBAR_W;
    v.h = H;
    v.zoom = 6;
    v.cam_x = fx - v.w / v.zoom / 2;
    v.cam_y = fy - v.h / v.zoom / 2;
    v.minimap = 1;
    v.threads = 4;
    fw_render_patience = 100000;           /* every picture whole */
    for (int t = 0; t < 9; t++) {
        fw_tick(&w, 4);
        fw_render_take_fx(&w);
        w.nfx = 0;
        fw_render_map(&w, &v, px, W, (uint32_t)t);
    }
    fw_render_toolbar(&w, &v, &pal, px, W, H, 9);
    save(dir, "map-zoom6", px, W, H, W);
    /* close up, where people show their craft and gear */
    v.zoom = 14;
    v.cam_x = fx - v.w / v.zoom / 2;
    v.cam_y = fy - v.h / v.zoom / 2;
    fw_render_map(&w, &v, px, W, 9);
    save(dir, "map-zoom14", px + FW_TOOLBAR_W, W - FW_TOOLBAR_W, H, W);
    /* high definition: the art from the sheets, 16 art pixels a tile */
    v.zoom = 32;
    v.cam_x = fx - v.w / v.zoom / 2;
    v.cam_y = fy - v.h / v.zoom / 2;
    fw_render_map(&w, &v, px, W, 9);
    save(dir, "map-hd32", px + FW_TOOLBAR_W, W - FW_TOOLBAR_W, H, W);
    v.zoom = 16;
    v.cam_x = fx - v.w / v.zoom / 2;
    v.cam_y = fy - v.h / v.zoom / 2;
    fw_render_map(&w, &v, px, W, 9);
    save(dir, "map-hd16", px + FW_TOOLBAR_W, W - FW_TOOLBAR_W, H, W);
    /* the same town at night */
    {
        uint32_t tick = w.tick;
        w.tick = tick - tick % FW_DAY + FW_DAY * 3 / 4;
        v.zoom = 8;
        v.cam_x = fx - v.w / v.zoom / 2;
        v.cam_y = fy - v.h / v.zoom / 2;
        fw_render_map(&w, &v, px, W, 9);
        save(dir, "map-night", px + FW_TOOLBAR_W, W - FW_TOOLBAR_W, H, W);
        w.tick = tick - tick % FW_DAY + FW_DAY / 4;
        fw_render_map(&w, &v, px, W, 9);
        save(dir, "map-noon", px + FW_TOOLBAR_W, W - FW_TOOLBAR_W, H, W);
        w.tick = tick;
    }
    v.zoom = 6;
    v.cam_x = fx - v.w / v.zoom / 2;
    v.cam_y = fy - v.h / v.zoom / 2;
    v.zoom = 2;
    v.cam_x = 0;
    v.cam_y = 0;
    fw_render_map(&w, &v, px, W, 10);
    pal.tab = TAB_LIFE;
    pal.power = P_PLAGUE;
    fw_render_toolbar(&w, &v, &pal, px, W, H, 10);
    save(dir, "map-zoom2", px, W, H, W);
    /* the faces of the eight peoples */
    {
        static uint32_t f[32 * 32];
        for (int k = 0; k < 24; k++) {
            FwCreature cr;
            ArtLook look = { art_race_cloth[k % 8 + 1], 0x404040, 0 };
            memset(&cr, 0, sizeof cr);
            cr.kind = (uint8_t)(K_FOLK + k % 8), cr.age = 20 + k, cr.id = 100 + k * 7, cr.mood = 70;
            memset(f, 0, sizeof f);
            art_portrait(f, &cr, &look, 0);
            for (int y = 0; y < 96; y++)
                for (int x = 0; x < 96; x++) px[(k / 8 * 100 + y) * W + k % 8 * 100 + x] = f[y / 3 * 32 + x / 3];
        }
        save(dir, "faces", px, 800, 300, W);
    }
    for (int o = OV_KINGDOMS; o < OV_COUNT; o++) {
        char name[32];
        v.overlay = o;
        v.zoom = 3;
        fw_render_map(&w, &v, px, W, 11);
        snprintf(name, sizeof name, "overlay-%d", o);
        save(dir, name, px + FW_TOOLBAR_W, W - FW_TOOLBAR_W, H, W);
    }
    /* the pantheon: gods, wards of every kind, a rift, tasks, the palette's tab */
    {
        FwCommand k = { w.tick, 0, D_ALL, 0, C_GOD, 0, 0, 0, 0 };
        int n = 1;
        fw_command(&w, &k);
        for (int ry = 0; ry < 5; ry++)
            for (int rx = 0; rx < 5 && n < WD_COUNT; rx++) cmd((int)w.tick, 0, C_WARD, n++, fx - 9 + rx * 4, fy - 8 + ry * 4, 0);
        cmd((int)w.tick, 0, C_RIFTS, 0, RS_NIGHTLY, 0, 0);
        cmd((int)w.tick + 2, 0, C_REMEMBER, RM_GIANT, fx - 12, fy + 6, 0);
        cmd((int)w.tick + 3, 0, C_REMEMBER, RM_DEAD, fx, fy, 0);
        cmd((int)w.tick + 5, 0, C_SIGN, D_VORR, fx + 14, fy, 0);
        while (w.tick % FW_DAY != 810) {
            /* one opens near the town (the giant seals those that sleep) */
            if (w.tick % FW_DAY == 740) cmd((int)w.tick, 0, C_CRACK, 6, fx + 4, fy + 14, 0);
            fw_tick(&w, 4);
            fw_render_take_fx(&w);
            w.nfx = 0;
        }
        v.overlay = 0;
        for (int z = 0; z < 3; z++) {
            static const int zs[3] = { 8, 16, 32 };
            char name[32];
            int cx = fx, cy = fy;
            v.zoom = zs[z];
            /* over an open rift, if there is one */
            for (int i = 0; i < FW_MAX_RIFTS; i++)
                if (z < 2 && w.pan.rift[i].alive && w.pan.rift[i].state == RA_OPEN) cx = w.pan.rift[i].x, cy = w.pan.rift[i].y;
            v.cam_x = cx - v.w / v.zoom / 2;
            v.cam_y = cy - v.h / v.zoom / 2;
            v.no_night = z == 2;
            v.ghost = z == 1 ? WD_SPIRE : 0;
            v.gx = fx + 1, v.gy = fy + 9;
            v.coach = z == 1 ? 4 : 0;
            fw_render_map(&w, &v, px, W, 12);
            pal.tab = TAB_PANTHEON, pal.power = PP_WARD + WD_SPIRE, pal.deity = D_VORR;
            fw_render_toolbar(&w, &v, &pal, px, W, H, 12);
            snprintf(name, sizeof name, "pantheon-%d", v.zoom);
            save(dir, name, px, W, H, W);
        }
        v.ghost = v.coach = 0;
        /* the same scar asleep, by day, close; and an old seal */
        for (int i = 0; i < FW_MAX_RIFTS; i++)
            if (w.pan.rift[i].alive) {
                FwRift keep = w.pan.rift[i];
                w.pan.rift[i].state = RA_ASLEEP;
                v.zoom = 32, v.no_night = 1;
                for (int f = 0; f < RF_COUNT; f++) {
                    char name[24];
                    w.pan.rift[i].flavour = (uint8_t)f, w.pan.rift[i].strength = (uint8_t)(1 + f), w.pan.rift[i].turn = (uint8_t)(f * 50);
                    v.cam_x = w.pan.rift[i].x - v.w / v.zoom / 2, v.cam_y = w.pan.rift[i].y - v.h / v.zoom / 2;
                    fw_render_map(&w, &v, px, W, 12);
                    snprintf(name, sizeof name, "rift-asleep-%d", f);
                    save(dir, name, px + FW_TOOLBAR_W, W - FW_TOOLBAR_W, H, W);
                }
                w.pan.rift[i] = keep;
                break;
            }
        if (w.pan.seal[0].alive) {
            v.zoom = 32;
            v.cam_x = w.pan.seal[0].x - v.w / v.zoom / 2, v.cam_y = w.pan.seal[0].y - v.h / v.zoom / 2;
            fw_render_map(&w, &v, px, W, 12);
            save(dir, "seal", px + FW_TOOLBAR_W, W - FW_TOOLBAR_W, H, W);
        }
        v.no_night = 0;
    }
    /* the Inspector: a person of note, a town, a kingdom */
    {
        FwSelection s;
        int best = -1, score = -1;
        for (int i = 0; i < w.ncr; i++) {
            const FwCreature *k = &w.cr[i];
            int sc;
            if (!FW_IS_PERSON(k->kind)) continue;
            sc = (k->flags & CF_RULER ? 8 : 0) + (k->armor ? 4 : 0) + (k->weapon ? 2 : 0) + (k->clan ? 1 : 0);
            if (sc > score) score = sc, best = i;
        }
        memset(&s, 0, sizeof s);
        if (best >= 0) {
            s.kind = SEL_CREATURE;
            s.id = w.cr[best].id;
            fw_render_inspect(&w, &s, 0, px, W, 12);
            save(dir, "inspect-person", px, FW_INSPECT_W, FW_INSPECT_H, W);
            if (w.cr[best].village) {
                s.kind = SEL_TOWN;
                s.index = w.cr[best].village - 1;
                fw_render_inspect(&w, &s, 0, px, W, 12);
                save(dir, "inspect-town", px, FW_INSPECT_W, FW_INSPECT_H, W);
                if (w.vil[s.index].kingdom) {
                    s.kind = SEL_KINGDOM;
                    s.index = w.vil[s.index].kingdom - 1;
                    fw_render_inspect(&w, &s, 0, px, W, 12);
                    save(dir, "inspect-kingdom", px, FW_INSPECT_W, FW_INSPECT_H, W);
                }
            }
        }
        fw_render_history(&w, 0, px, W);
        save(dir, "history", px, FW_HIST_W, FW_HIST_H, W);
        fw_render_laws(&w, 3, px, W, 12);
        save(dir, "laws", px, FW_LAWS_W, FW_LAWS_H, W);
    }
    /* the pages */
    {
        static FwPages p;
        static FwChatLine chat[FW_CHAT_LINES] = { { 0, -1, -1, "Everyone here?", 0 }, { 1, -1, -1, "Two minutes, making tea", 0 } };
        static const char *const nm[] = { "title", "table", "join", "trials", "closing", "deeds", "help" };
        snprintf(p.name, sizeof p.name, "Techniix");
        p.table.seed = 4711;
        for (int g = 0; g < 8; g++) p.table.seat[g].kind = g < 2 ? SEAT_PERSON : g < 5 ? SEAT_COMPUTER : SEAT_OPEN, p.table.seat[g].deity = (uint8_t)(g + 1), p.table.seat[g].level = (uint8_t)(1 + g % 3);
        snprintf(p.table.seat[0].name, 24, "Techniix");
        snprintf(p.table.seat[1].name, 24, "Player Two");
        p.table.mode = FW_ASCENSION, p.table.minutes = 60, p.table.rifts = RS_NIGHTLY, p.host = 1, p.online = 1, p.chat = chat, p.nchat = 2;
        snprintf(p.net, sizeof p.net, "Hosting, code BCD-FGH: 2 players");
        snprintf(p.code, sizeof p.code, "BCD-FGH"), p.rooms = 1;
        p.trials = 0x2b, p.deeds = 0x1b5, p.can_continue = 1, p.hover = PB_MATCH, p.help = 1;
        for (int k = 0; k <= PG_HELP; k++) {
            char name[32];
            p.page = k;
            fw_render_page(&w, &p, px, W, 40);
            snprintf(name, sizeof name, "page-%s", nm[k]);
            save(dir, name, px, FW_PAGE_W, FW_PAGE_H, W);
        }
    }
    fw_render_evolution(&w, 0, FAM_STORM, 2, 1, px, W, 12);
    save(dir, "evolution", px, FW_EVO_W, FW_EVO_H, W);
    {
        FwStats s;
        fw_stats(&w, &s);
        printf("drawn at tick %u: %d people, %d villages, %d kingdoms\n", w.tick, s.people, s.villages, s.kingdoms);
    }
    free(px);
    return 0;
}
