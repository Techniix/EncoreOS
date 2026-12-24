/*
 * Firmament Classic 1.0, "Pantheon": the rules of pantheon.h.
 *
 * Gods with a character of their own (a gift that is always on, one
 * signature power, three wards); wards and what they do side by side;
 * rifts, the cracks in the firmament that open at night; tasks, events of
 * the world and glory; pacts between gods; gods played by the computer,
 * which use the same commands as people do and are worked out alike on
 * every machine; matches, the Long Night and the trials.
 *
 * Whole numbers and fw_rand only, and a fixed order, as in sim.c.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "simint.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* -------------------------------------------------------------- the gods */

const FwDeity fw_deities[D_COUNT] = {
    [D_NONE] = { "A god", "", "", "", "", "", "", FAM_NONE, 0, 150, 150, 150 },
    [D_MAREN] = { "Maren", "the Tide",
        "Silver Nets", "Towns of hers near water never want for fish.",
        "The Tide Comes In", "A great wave: fires out, monsters and hostile soldiers beaten and thrown back, a rift half drowned.",
        "She was the sea before the sea had shores, and she is patient with those who drink.",
        FAM_STORM, K_MER, 40, 120, 200 },
    [D_VORR] = { "Vorr", "the Storm",
        "Watchful Sky", "Lightning finds monsters near his towns and earns him Grace; the rain behind it feeds the fields.",
        "Thunderhead", "A cloud settles where he points: rain, lightning on what is hostile, a rift hammered shut. Point again to move it.",
        "He does not mean to be loud. The sky is simply not big enough for him.",
        FAM_STORM, K_SKY, 110, 90, 190 },
    [D_BRANNOC] = { "Brannoc", "the Stone",
        "Good Foundations", "Ruins in his towns are built up again, there is always stone, and great works cost less and rise faster.",
        "Raise the Ramparts", "A wall rises around the place, what it guards mends, and a rift gets a lid.",
        "He has been building the same mountain since the beginning and is nearly happy with it.",
        FAM_EARTH, K_STOUT, 140, 105, 70 },
    [D_YSOLDE] = { "Ysolde", "the Wild",
        "Friend of Beasts", "No beast hunts her faithful, burnt land turns green, and towns among trees eat well and give Grace and Glory.",
        "The Wild Hunt", "Great bears and boars come out of the trees and fight whatever threatens the land, and roots draw a rift together.",
        "Everything with teeth has eaten from her hand. Some of it was grateful.",
        FAM_HOST, K_SYLVAN, 70, 150, 60 },
    [D_KAZMAR] = { "Kazmar", "the Forge",
        "Gift of the Forge", "His towns make weapons and armour of their own, and fire does not take their houses.",
        "Heart of the Forge", "The faithful nearby are clad in steel, a golem rises to help them, a rift is hammered shut a way.",
        "He gave the peoples fire to see what they would do. He is still watching.",
        FAM_FIRE, K_ORC, 215, 95, 30 },
    [D_OMBRINE] = { "Ombrine", "the Shade",
        "Hidden by Night", "After dark, monsters do not see half of her faithful, and whispered prayers earn her Grace.",
        "Long Shadow", "Monsters in it, and the next out of a rift, turn on each other; rivals' faithful lose heart.",
        "Nobody prays to her out loud, which is how she knows they mean it.",
        FAM_PLAGUE, K_GRIM, 90, 50, 110 },
    [D_SOLENNE] = { "Solenne", "the Dawn",
        "Morning Mercy", "Each daybreak her sick and hurt faithful wake healed.",
        "Daybreak", "Light falls, even at midnight: the sick are cured, the hurt healed, the undead burned, a rift half closed.",
        "She has never once been late, and would like that to be noticed.",
        FAM_LIFE, K_FOLK, 235, 185, 50 },
    [D_PIM] = { "Pim", "the Fox",
        "Found Things", "Now and then one of his towns finds gold, a bumper crop or a hero in the family.",
        "The Turn of a Coin", "Something happens. It is usually good. He will not say what it was going to be.",
        "He was here before the others arrived and has not mentioned it.",
        FAM_SKY, K_OGRE, 30, 150, 135 },
    [D_ALL] = { "The Pantheon", "all of them at once",
        "Every Gift", "All eight gifts.",
        "Every Signature", "All eight signature powers, chosen from the list.",
        "Free Play only: every power, every ward, nothing locked.",
        FAM_NONE, 0, 220, 220, 220 },
};

const FwWardKind fw_wards[WD_COUNT] = {
    /*                 name             what it does                               tag      range period power hp cost */
    [WD_TIDE_POOL] = { "Tide Pool", "Drags at whatever crosses it and puts out fires.", TG_WATER, 5, 10, 7, 260, 35 },
    [WD_MAELSTROM] = { "Maelstrom", "Pulls enemies into its middle, holds them there and grinds them.", TG_WATER | TG_STORM, 6, 15, 12, 260, 60 },
    [WD_CORAL] = { "Coral Wall", "Raiders stop to break it. It takes a great deal of breaking, and cuts.", TG_WATER | TG_EARTH, 1, 8, 12, 900, 30 },
    [WD_SPIRE] = { "Storm Spire", "Lightning at the nearest enemy.", TG_STORM, 8, 12, 45, 220, 50 },
    [WD_WIND_GATE] = { "Wind Gate", "Blows enemies back the way they came and leaves them winded.", TG_STORM, 6, 14, 5, 260, 40 },
    [WD_CONDUIT] = { "Conduit", "Does nothing itself: the wards beside it strike harder and further.", TG_STORM | TG_WATER, 4, 50, 0, 200, 40 },
    [WD_STONES] = { "Standing Stones", "Hurls rock, slowly and hard.", TG_EARTH, 7, 20, 65, 420, 45 },
    [WD_BULWARK] = { "Bulwark", "Draws enemies to itself and stands there.", TG_EARTH, 8, 10, 0, 1600, 40 },
    [WD_DRUM] = { "Earth Drum", "Shakes everything hostile around it off its feet, all at once.", TG_EARTH | TG_LIFE, 4, 20, 18, 320, 55 },
    [WD_THORNS] = { "Forest Thorns", "Tears at everything hostile that comes close.", TG_LIFE, 3, 8, 11, 340, 35 },
    [WD_ELDER] = { "Elder Tree", "Heals people and mends wards in its shade.", TG_LIFE, 7, 20, 6, 400, 50 },
    [WD_SPORES] = { "Spore Ring", "Poisons, and sometimes confuses.", TG_LIFE | TG_SHADE, 5, 12, 7, 240, 45 },
    [WD_FORGE] = { "Fire Basin", "Throws fire that spreads to those beside, and they go on burning.", TG_FIRE, 6, 14, 24, 260, 50 },
    [WD_SENTINEL] = { "Iron Sentinel", "Strikes what reaches it, very hard.", TG_FIRE | TG_EARTH, 2, 14, 95, 700, 60 },
    [WD_BELLOWS] = { "Great Bellows", "Makes the wards beside it strike harder and further.", TG_FIRE, 4, 50, 0, 240, 40 },
    [WD_LANTERN] = { "Soul Lantern", "Whatever stands in its light is hit harder by every ward. What dies there becomes Dread.", TG_SHADE, 6, 10, 14, 220, 45 },
    [WD_VEIL] = { "Veil", "Enemies who walk into it forget which side they are on.", TG_SHADE | TG_LIFE, 5, 24, 0, 240, 50 },
    [WD_WELL] = { "Shadow Well", "Swallows the weak whole, and whoever is nearly beaten.", TG_SHADE, 4, 50, 100, 280, 55 },
    [WD_MIRROR] = { "Sun Mirror", "A beam of light, a long way.", TG_LIGHT, 10, 14, 34, 200, 50 },
    [WD_FLAME] = { "Dawn Flame", "Burns the undead twice as hard and warms everyone else.", TG_LIGHT | TG_FIRE, 5, 14, 20, 260, 45 },
    [WD_HALO] = { "Halo", "Heals people and wards together.", TG_LIGHT | TG_WATER, 6, 18, 8, 280, 50 },
    [WD_DICE] = { "Loaded Dice", "Hits for almost nothing or for almost everything.", TG_CHANCE, 7, 18, 1, 240, 40 },
    [WD_POOL] = { "Wishing Pool", "A trickle of Grace. Now and then a monster is turned into a chicken.", TG_CHANCE | TG_WATER, 6, 60, 0, 240, 55 },
    [WD_PIPER] = { "Will o' Lights", "Enemies follow the lights to it. Beside another ward, some arrive as chickens.", TG_CHANCE, 14, 20, 0, 600, 40 },
};

const char *const fw_combo_names[CB_COUNT] = { "Live Water", "Fanned Flames", "Steam", "Garden", "Magma", "Half-Light",
                                               "Overgrowth", "Haunted Wood", "Fortune" };
const char *const fw_combo_help[CB_COUNT] = {
    "Storm beside water: a strike shocks everything hostile around the one it hits.",
    "Fire beside storm: the fire spreads twice as far.",
    "Fire beside water: scalding steam; strikes come faster.",
    "Life beside water: people near it are fed and healed.",
    "Fire beside earth: strikes land half as hard again.",
    "Light beside shade: now and then one enemy simply goes out.",
    "Life beside earth: both wards mend themselves.",
    "Life beside shade: the struck forget which side they are on.",
    "Chance beside anything: one strike in five counts three times.",
};
static const struct { uint8_t a, b; } kCombo[CB_COUNT] = {
    { TG_STORM, TG_WATER }, { TG_FIRE, TG_STORM }, { TG_FIRE, TG_WATER }, { TG_LIFE, TG_WATER }, { TG_FIRE, TG_EARTH },
    { TG_LIGHT, TG_SHADE }, { TG_LIFE, TG_EARTH }, { TG_LIFE, TG_SHADE }, { TG_CHANCE, 255 },
};

const char *const fw_rift_names[RF_COUNT] = { "the rift in the meadow", "the rift in the woods", "the rift in the ice", "the rift in the sands",
                                              "the rift in the marsh", "the rift in the burnt country" };
const char *const fw_remember_names[RM_COUNT] = { "Wake a Giant", "The Old Road", "The Holding", "The Honoured Dead", "The Warm Stone" };
const char *const fw_remember_help[RM_COUNT] = {
    "What looked like a hill gets up, walks to the nearest rift and holds it. When it is done it lies down again.",
    "A road older than the towns comes up from under grass and sea, from here to the nearest one.",
    "Every rift is held shut until the dusk after next. Those that stand open close.",
    "Those your towns still name stand with them until morning.",
    "The ground is warm for a day. No one goes hungry and hurts mend: everywhere, whoever they pray to.",
};
/* cut in a script no one reads any more; the peoples guess */
const char *const fw_seal_lines[FW_SEAL_LINES] = {
    "\"We held the seventh until the light. Count again.\"",
    "\"Do not build where the birds will not sit.\"",
    "\"It opened from below. We had always watched the sky.\"",
    "\"The tall ones are not asleep. They are resting.\"",
    "\"Here the stone was warm. Leave something. Say nothing.\"",
    "\"Whoever closed the last one did not come home to say how.\"",
    "\"They ask us who we pray to. We have stopped asking.\"",
    "\"Not every door is there to keep us out.\"",
    "\"If the ground beats slow, do not run. Sit with it.\"",
    "\"We were many. Name one of us, and we are one more.\"",
    "\"The eyes are not looking at you. That is worse.\"",
    "\"Three roads met here. Two of them are under the sea.\"",
};
const char *const fw_saint_names[ST_COUNT] = { "", "of the healed", "of the harvest", "of courage", "of the watch" };
const char *const fw_rift_settings[RS_COUNT] = { "Off", "Rare", "Nightly", "Relentless" };
const char *const fw_relic_names[RL_COUNT] = { "the Night Lantern", "the First Anvil", "the Listening Chalice", "the Fox Mask",
                                               "the Unworn Crown", "the Cracked Bell", "the Wandering Compass", "the Phoenix Feather" };
const char *const fw_relic_help[RL_COUNT] = {
    "Wards strike a quarter harder at night.", "Wards cost a quarter less.", "Answered prayers give more Grace.",
    "Breaking a pact costs nothing.", "Faithful towns lose heart more slowly.", "Rifts are sealed half as fast again.",
    "Great powers rest a quarter less.", "The signature power returns a third sooner.",
};
const char *const fw_wevent_names[WE_COUNT] = { "", "A Falling Star", "The Wandering Oracle", "The Great Festival", "The Leviathan",
                                                "The Eclipse" };
const char *const fw_wevent_text[WE_COUNT] = {
    "", "Use powers where it lies: the busiest hand keeps it.",
    "Rain, heal or bless beside it: it remembers.",
    "Until it ends, every kindness counts twice.",
    "Strike it: whoever does most gets the song.",
    "Rifts have opened. Seal them, and be remembered.",
};
const char *const fw_ward_why[8] = { "", "Not enough Grace", "Wards stand on open, dry ground", "No room for more wards",
                                     "That ward is another god's", "It is as strong as it gets", "Too far from your towns",
                                     "Too close to a house, a road or a river" };

/* ------------------------------------------------------------ questions */

#define PAN (&w->pan)
#define DAY_TICK(w) ((w)->tick % 1200)
#define LIMITED(w) ((w)->mode >= FW_ASCENSION)

static int dist2(int ax, int ay, int bx, int by)
{
    int x = iabs(ax - bx), y = iabs(ay - by);
    return x > y ? x : y;
}

int fw_is_night(const FwWorld *w)
{
    return (DAY_TICK(w) >= 700 && DAY_TICK(w) < 1100) || (w->pan.event.kind == WE_ECLIPSE && w->tick >= w->pan.event.starts);
}

uint32_t fw_time_left(const FwWorld *w)
{
    uint32_t end = w->pan.start + w->pan.length;
    return w->pan.length && !w->pan.over && end > w->tick ? end - w->tick : 0;
}

int fw_last_act(const FwWorld *w)
{
    return w->mode == FW_ASCENSION && w->pan.length && !w->pan.over && w->tick - w->pan.start >= w->pan.length / 10 * 9;
}

const char *fw_deity_name(const FwWorld *w, int god)
{
    int d = god >= 0 && god < FW_MAX_GODS ? w->pan.god[god].deity : 0;
    return d > D_NONE && d < D_COUNT ? fw_deities[d].name : fw_god_name(god);
}

/* is this god of the one kind (the Pantheon is of every kind)? */
static int is_a(const FwWorld *w, int god, int d)
{
    int have = god >= 0 && god < FW_MAX_GODS ? w->pan.god[god].deity : 0;
    return have == d || have == D_ALL;
}

static int relic(const FwWorld *w, int god, int r)
{
    return (w->pan.god[god].relics >> r) & 1;
}

int fw_pact(const FwWorld *w, int a, int b)
{
    if (a == b || w->mode == FW_NIGHT || w->mode == FW_COOP)
        return 1;
    return a >= 0 && b >= 0 && w->pan.pact[a][b] == PT_PACT && w->pan.pact[b][a] == PT_PACT;
}

int fw_ward_at(const FwWorld *w, int x, int y)
{
    int best = 0, bd = 2;
    for (int i = 0; i < FW_MAX_WARDS; i++)
        if (w->pan.ward[i].alive && dist2(w->pan.ward[i].x, w->pan.ward[i].y, x, y) < bd) {
            bd = dist2(w->pan.ward[i].x, w->pan.ward[i].y, x, y);
            best = i + 1;
        }
    return best;
}

int fw_ward_range(const FwWorld *w, int i)
{
    const FwWard *W = &w->pan.ward[i];
    return fw_wards[W->kind].range + W->level - 1 + (W->boost ? 1 : 0);
}

static int ward_cost(const FwWorld *w, int god, int kind)
{
    int c = fw_wards[kind].cost;
    if (!LIMITED(w))
        return 0;
    return relic(w, god, RL_ANVIL) ? c * 3 / 4 : c;
}

int fw_may_ward(const FwWorld *w, int god, int kind, int x, int y)
{
    const FwTile *t;
    int free_slot = 0, mine = 0, near = !LIMITED(w), d = w->pan.god[god].deity;
    if (kind <= WD_NONE || kind >= WD_COUNT || !(d == D_ALL || FW_WARD_DEITY(kind) == d))
        return WW_GOD;
    if (!fw_in(w, x, y))
        return WW_PLACE;
    t = fw_ctile(w, x, y);
    if (is_water(t->terrain) || t->terrain == T_LAVA || (t->building && !FW_IS_RUBBLE(t->building)) || t->fire)
        return WW_PLACE;
    for (int i = 0; i < FW_MAX_WARDS; i++) {
        const FwWard *W = &w->pan.ward[i];
        if (!W->alive) {
            free_slot = 1;
            continue;
        }
        mine += W->god == god;
        if (W->x == x && W->y == y)
            return WW_PLACE;
        if (W->god == god && dist2(W->x, W->y, x, y) <= FW_WARD_NEAR)
            near = 1;
    }
    if (!free_slot || (LIMITED(w) && mine >= 32))
        return WW_FULL;
    for (int v = 0; v < FW_MAX_VILLAGES && !near; v++) {
        const FwVillage *V = &w->vil[v];
        near = V->alive && V->patron && fw_pact(w, V->patron - 1, god) && dist2(V->cx, V->cy, x, y) <= 14;
    }
    if (!near)
        return WW_FAR;
    if (!site_free(w, x, y, BL_SHRINE))
        return WW_TIGHT;
    return w->god[god].grace < ward_cost(w, god, kind) ? WW_GRACE : WW_OK;
}

int fw_standings(const FwWorld *w, int order[8])
{
    int n = 0;
    for (int g = 0; g < FW_MAX_GODS; g++)
        if (w->pan.god[g].joined) {
            int k = n++;
            while (k > 0 && w->pan.god[order[k - 1]].glory < w->pan.god[g].glory)
                order[k] = order[k - 1], k--;
            order[k] = g;
        }
    return n;
}

/* ---------------------------------------------------------------- glory */

/* a trial against another god has the tasks and events that a match has */
static int rivalry(const FwWorld *w) { return w->pan.trial == 11; }

static void glory(FwWorld *w, int g, int n)
{
    FwPanGod *P = &w->pan.god[g];
    if (w->pan.over || !P->joined)
        return;
    if (n > 0 && fw_last_act(w))
        n *= 2;
    P->glory += n;
    if (P->glory < 0) P->glory = 0;
}

static void count(FwWorld *w, int g, int what, int n)
{
    if (g >= 0 && g < FW_MAX_GODS)
        w->pan.god[g].count[what] += (uint32_t)n;
}

void pan_answer(FwWorld *w, int god, int v)
{
    count(w, god, CN_ANSWERS, 1);
    glory(w, god, 1);
    if (relic(w, god, RL_CHALICE))
        w->god[god].grace += 6;
    /* someone in need, named in a task */
    for (int k = 0; k < FW_TASKS; k++)
        if (w->pan.god[god].task[k].kind == TK_RESCUE && w->pan.god[god].task[k].town == v + 1)
            w->pan.god[god].task[k].from = 0;
}

void pan_kind(FwWorld *w, int god) { count(w, god, CN_KIND, 1); }

void pan_convert(FwWorld *w, int god, int v)
{
    if (w->mode != FW_TRIAL || w->pan.trial != 9 || w->vil[v].patron) count(w, god, CN_CONVERTS, 1);
    glory(w, god, 4);
}

void pan_betray(FwWorld *w, int god) { glory(w, god, -2); }

/* a power that is hard to come by is something to be proud of */
void pan_evolved(FwWorld *w, int god, int tier) { glory(w, god, 5 * tier); }

/* the task to win a town's hearts: while it runs, that town hears the god twice as well */
int pan_courts(const FwWorld *w, int god, int v)
{
    for (int k = 0; k < FW_TASKS; k++)
        if (w->pan.god[god].task[k].kind == TK_COURT && w->pan.god[god].task[k].town == v + 1) return 2;
    return 1;
}

static void sainthood(FwWorld *w, const FwCreature *c);
void pan_fallen(FwWorld *w, const FwCreature *c)
{
    int v, x = c->x, y = c->y;
    if (x < 0 || !fw_in(w, x, y))
        return;
    if (FW_IS_PERSON(c->kind)) sainthood(w, c);
    if (FW_IS_MONSTER(c->kind)) {
        v = fw_ctile(w, x, y)->village;
        /* and at the lip of a rift, for every god whose hand is on it */
        if (!(c->carry_kind & FW_MADE))
            for (int i = 0; i < FW_MAX_RIFTS; i++) {
                const FwRift *R = &w->pan.rift[i];
                if (!R->alive || R->state != RA_OPEN || dist2(R->x, R->y, x, y) > 8) continue;
                for (int g = 0; g < FW_MAX_GODS; g++)
                    if (R->by[g] && !(v && w->vil[v - 1].patron == g + 1)) count(w, g, CN_SLAIN, 1);
                break;
            }
        if (v && w->vil[v - 1].patron && !(c->carry_kind & FW_MADE && c->kind != K_FORSAKEN)) {
            int g = w->vil[v - 1].patron - 1;
            count(w, g, CN_SLAIN, 1);
            if (FW_IS_GREAT(c->kind)) glory(w, g, 10);
        }
        /* the soul lanterns nearby drink */
        for (int i = 0; i < FW_MAX_WARDS; i++) {
            const FwWard *W = &w->pan.ward[i];
            if (W->alive && W->kind == WD_LANTERN && dist2(W->x, W->y, x, y) <= fw_ward_range(w, i))
                w->god[W->god].dread += W->level;
        }
        if (w->pan.event.kind == WE_LEVIATHAN && c->id == w->pan.event.beast)
            w->pan.event.ends = w->tick;
    }
}

int pan_spares(const FwWorld *w, const FwCreature *a, const FwCreature *b)
{
    int g;
    /* a guardian that a god has called stands with the peoples, and they with it */
    if (((a->kind == K_GOLEM && (a->traits & TR_BLESSED)) && FW_IS_PERSON(b->kind)) ||
        ((b->kind == K_GOLEM && (b->traits & TR_BLESSED)) && FW_IS_PERSON(a->kind)))
        return 1;
    if (!b->village || !FW_IS_PERSON(b->kind) || !(g = w->vil[b->village - 1].patron))
        return 0;
    g--;
    if (FW_IS_ANIMAL(a->kind))
        return is_a(w, g, D_YSOLDE);
    return FW_IS_MONSTER(a->kind) && a->kind != K_FORSAKEN && (b->id & 1) && is_a(w, g, D_OMBRINE) && fw_is_night(w) &&
           !b->hurt;
}

/* ---------------------------------------------------------------- wards */

/* whom gods of the first level lead: the towns of a person who is behind wait longer for an answer */
int pan_patient(const FwWorld *w, int patron)
{
    if (!patron || w->mode != FW_ASCENSION || w->pan.god[patron - 1].ai) return 0;
    for (int g = 0; g < FW_MAX_GODS; g++)
        if (w->pan.god[g].joined && w->pan.god[g].ai == 1 && w->pan.god[g].glory > w->pan.god[patron - 1].glory) return 1;
    return 0;
}

static void rift_hold(FwWorld *w, int i, int god, int n);

static int ward_foe(const FwWorld *w, int god, const FwCreature *c)
{
    if (!c->kind || c->x < 0 || FW_IS_THING(c->kind) || c->id == w->titan)
        return 0;
    if (FW_IS_MONSTER(c->kind))
        return !(c->kind == K_GOLEM || c->kind == K_TREANT || c->kind == K_PHOENIX) || (c->traits & TR_MAD);
    if (!FW_IS_PERSON(c->kind))
        return 0;
    if (c->flags & CF_OUTLAW)
        return 1;
    if (c->army && c->village) {
        /* a rival's soldiers on the land of one's own faithful */
        int p = w->vil[c->village - 1].patron, v = fw_ctile(w, c->x, c->y)->village;
        return p && v && !fw_pact(w, p - 1, god) && w->vil[v - 1].patron == god + 1;
    }
    return 0;
}

/* the creatures within r of (x, y), nearest first; the grid is this tick's */
static int around(const FwWorld *w, int x, int y, int r, int god, int foes, int *out, int cap)
{
    int n = 0, gw = (w->w + CELL - 1) / CELL, gh = (w->h + CELL - 1) / CELL;
    int x0 = clampi((x - r - 1) / CELL, 0, gw - 1), x1 = clampi((x + r + 1) / CELL, 0, gw - 1);
    int y0 = clampi((y - r - 1) / CELL, 0, gh - 1), y1 = clampi((y + r + 1) / CELL, 0, gh - 1);
    for (int gy = y0; gy <= y1; gy++)
        for (int gx = x0; gx <= x1; gx++)
            for (int i = gHead[gy * GW + gx]; i >= 0; i = gNextC[i]) {
                const FwCreature *c = &w->cr[i];
                int d, k;
                if (!c->kind || c->x < 0 || (d = dist2(c->x, c->y, x, y)) > r)
                    continue;
                if (foes ? !ward_foe(w, god, c) : !FW_IS_PERSON(c->kind) || (c->flags & CF_OUTLAW))
                    continue;
                if (n == cap) {
                    const FwCreature *l = &w->cr[out[n - 1]];
                    int ld = dist2(l->x, l->y, x, y);
                    if (d > ld || (d == ld && c->id > l->id))
                        continue;
                    n--;
                }
                for (k = n++; k > 0; k--) {
                    const FwCreature *o = &w->cr[out[k - 1]];
                    int od = dist2(o->x, o->y, x, y);
                    if (od < d || (od == d && o->id < c->id))
                        break;
                    out[k] = out[k - 1];
                }
                out[k] = i;
            }
    return n;
}

/* push a creature n steps along (dx, dy), as far as it can go */
static void shove(FwWorld *w, FwCreature *c, int dx, int dy, int n)
{
    if (!c->kind || FW_IS_GREAT(c->kind))
        return;
    while (n-- > 0 && fw_walkable(w, c->x + dx, c->y + dy, c->kind) &&
           fw_ctile(w, c->x + dx, c->y + dy)->building != BL_WALL) {
        c->x = (int16_t)(c->x + dx);
        c->y = (int16_t)(c->y + dy);
    }
}

/* who stands beside whom: combinations and helpers */
static void ward_neighbours(FwWorld *w)
{
    for (int i = 0; i < FW_MAX_WARDS; i++) {
        FwWard *A = &w->pan.ward[i];
        if (!A->alive)
            continue;
        A->combos = 0;
        A->boost = 0;
        for (int j = 0; j < FW_MAX_WARDS; j++) {
            const FwWard *B = &w->pan.ward[j];
            int ta = fw_wards[A->kind].tag, tb;
            if (j == i || !B->alive || dist2(A->x, A->y, B->x, B->y) > FW_WARD_NEAR || !fw_pact(w, A->god, B->god))
                continue;
            tb = fw_wards[B->kind].tag;
            if ((B->kind == WD_CONDUIT || B->kind == WD_BELLOWS) && A->boost < 3)
                A->boost = (uint8_t)(A->boost + 1);
            for (int c = 0; c < CB_COUNT; c++)
                if (((ta & kCombo[c].a) && (tb & kCombo[c].b)) || ((tb & kCombo[c].a) && (ta & kCombo[c].b)))
                    A->combos |= (uint16_t)(1u << c);
        }
    }
}

static int popcount(unsigned v)
{
    int n = 0;
    for (; v; v &= v - 1) n++;
    return n;
}

static void ward_lost(FwWorld *w, int i, int by_god)
{
    FwWard *W = &w->pan.ward[i];
    W->alive = 0;
    fx(w, FX_BOOM, W->x, W->y, 1, 0, 0);
    chronicle(w, EV_WARD_LOST, W->god, W->kind, by_god, W->x, W->y, 0);
    ward_neighbours(w);
}

/* a monster stands still for a while; what is great is not held */
static void daze(const FwWorld *w, FwCreature *c, int ticks)
{
    if (FW_IS_MONSTER(c->kind) && !FW_IS_GREAT(c->kind)) c->parent = w->tick + (uint32_t)ticks;
}

/* the lights of lanterns that lie on a place */
static int lit_up(const FwWorld *w, int god, int x, int y)
{
    for (int j = 0; j < FW_MAX_WARDS; j++) {
        const FwWard *L = &w->pan.ward[j];
        if (L->alive && L->kind == WD_LANTERN && dist2(L->x, L->y, x, y) <= fw_ward_range(w, j) && fw_pact(w, L->god, god)) return 1;
    }
    return 0;
}

static void ward_strike(FwWorld *w, int i, FwCreature *c, int dmg, uint32_t r)
{
    FwWard *W = &w->pan.ward[i];
    int was = c->kind;
    if (!was)
        return;
    if (W->kind != WD_LANTERN && lit_up(w, W->god, c->x, c->y)) dmg = dmg * 4 / 3;     /* seen, it is hit */
    if ((W->combos & (1 << CB_FORTUNE)) && r % 5 == 0) dmg *= 3;
    if ((W->combos & (1 << CB_ECLIPSE)) && (r >> 6) % 24 == 0 && !FW_IS_GREAT(was)) {
        fx(w, FX_MAGIC, c->x, c->y, 2, 0, 0);
        dmg = 5000;
    }
    if ((W->combos & (1 << CB_HAUNTED)) && (r >> 12) % 10 == 0 && FW_IS_MONSTER(was))
        c->traits |= TR_MAD;
    hurt(w, c, dmg);
    if (!c->kind) {
        if (W->kills < 65535) W->kills++;
        count(w, W->god, CN_SLAIN, !fw_ctile(w, c->x, c->y)->village);   /* on town land pan_fallen counts it */
    }
}

/* a monster is a chicken now */
static void fowl(FwWorld *w, int i, FwCreature *c)
{
    FwWard *W = &w->pan.ward[i];
    c->kind = K_CHICKEN;
    c->hp = 10;
    c->level = 0;
    c->traits = 0;
    c->carry = 0;
    c->parent = 0;
    c->task = TASK_WANDER;
    if (W->kills < 65535) W->kills++;
    count(w, W->god, CN_SLAIN, 1);
    fx(w, FX_MAGIC, c->x, c->y, 2, 0, 0);
}

static void ward_act(FwWorld *w, int i)
{
    static const uint8_t percent[4] = { 0, 100, 160, 240 };
    FwWard *W = &w->pan.ward[i];
    const FwWardKind *K = &fw_wards[W->kind];
    uint32_t r = fw_rand(w, (uint32_t)i, W->built, 0x91);
    int range = fw_ward_range(w, i), hit[24], n, tx, ty, splash;
    int dmg = K->power * percent[W->level] / 100 * (4 + W->boost) / 4;
    if (W->kind == WD_CORAL) range = 2 + (range > K->range);
    W->wait = (uint8_t)((W->combos & (1 << CB_STEAM)) ? K->period * 3 / 4 : K->period);
    if (W->combos & (1 << CB_MAGMA)) dmg = dmg * 3 / 2;
    if (relic(w, W->god, RL_LANTERN) && fw_is_night(w)) dmg = dmg * 5 / 4;
    if (W->combos & (1 << CB_OVERGROWTH)) W->hp = (uint16_t)clampi(W->hp + 6, 0, K->hp * W->level);
    if (W->combos & (1 << CB_GARDEN)) {
        int v = fw_ctile(w, W->x, W->y)->village;
        if (v && r % 4 == 0) w->vil[v - 1].res[RES_FOOD] += 2;
    }
    /* those that mend */
    if (W->kind == WD_ELDER || W->kind == WD_HALO || W->kind == WD_FLAME || (W->combos & (1 << CB_GARDEN))) {
        int heal = W->kind == WD_FLAME ? 3 : W->kind == WD_ELDER || W->kind == WD_HALO ? dmg : 3, any = 0;
        n = around(w, W->x, W->y, range, W->god, 0, hit, 24);
        for (int k = 0; k < n; k++) {
            FwCreature *c = &w->cr[hit[k]];
            if (c->hp < max_hp(c)) {
                c->hp = (uint16_t)clampi(c->hp + heal, 0, max_hp(c));
                any = 1;
            }
        }
        if (W->kind == WD_ELDER || W->kind == WD_HALO)
            for (int j = 0; j < FW_MAX_WARDS; j++) {
                FwWard *O = &w->pan.ward[j];
                if (O->alive && j != i && dist2(O->x, O->y, W->x, W->y) <= range && fw_pact(w, O->god, W->god) &&
                    O->hp < fw_wards[O->kind].hp * O->level) {
                    O->hp = (uint16_t)clampi(O->hp + heal * 2, 0, fw_wards[O->kind].hp * O->level);
                    any = 1;
                }
            }
        if (any) fx(w, FX_HEAL, W->x, W->y, 1, 0, 0);
        if (W->kind == WD_ELDER || W->kind == WD_HALO)
            return;
    }
    if (W->kind == WD_CONDUIT || W->kind == WD_BELLOWS)
        return;
    if (W->kind == WD_POOL) {
        if (r % 5 == 0) w->god[W->god].grace += W->level;
        n = around(w, W->x, W->y, range, W->god, 1, hit, 8);
        if (n && (r >> 8) % 6 == 0 && !FW_IS_GREAT(w->cr[hit[0]].kind) && FW_IS_MONSTER(w->cr[hit[0]].kind)) {
            fowl(w, i, &w->cr[hit[0]]);
        }
        return;
    }
    n = around(w, W->x, W->y, range, W->god, 1, hit, 24);
    if (!n) {
        /* nothing to do: it presses on a rift in reach */
        for (int k = 0; k < FW_MAX_RIFTS; k++) {
            FwRift *R = &w->pan.rift[k];
            if (R->alive && R->state == RA_OPEN && dist2(R->x, R->y, W->x, W->y) <= range + 2) {
                rift_hold(w, k, W->god, 1);
                fx(w, FX_SPARK, W->x, W->y, 1, R->x, R->y);
                break;
            }
        }
        return;
    }
    tx = w->cr[hit[0]].x;
    ty = w->cr[hit[0]].y;
    splash = (W->combos & (1 << CB_LIVE_WATER)) ? 2 : 0;
    switch (W->kind) {
    case WD_TIDE_POOL:
        for (int k = 0; k < n && k < 8 + 4 * W->level; k++) {
            FwCreature *c = &w->cr[hit[k]];
            if ((r >> (k & 7)) & 1) shove(w, c, sgn(c->x - c->tx), sgn(c->y - c->ty), 1);
            ward_strike(w, i, c, dmg, (uint32_t)fw_mix(r + (uint32_t)k));
        }
        for (int dy = -2; dy <= 2; dy++)
            for (int dx = -2; dx <= 2; dx++)
                if (fw_in(w, W->x + dx, W->y + dy)) {
                    fw_tile(w, W->x + dx, W->y + dy)->fire = 0;
                    fw_tile(w, W->x + dx, W->y + dy)->wet = 60;
                }
        fx(w, FX_SPLASH, W->x, W->y, 2, 0, 0);
        return;
    case WD_MAELSTROM:
        for (int k = 0; k < n && k < 16; k++) {
            FwCreature *c = &w->cr[hit[k]];
            if (dist2(c->x, c->y, W->x, W->y) > 1) shove(w, c, sgn(W->x - c->x), sgn(W->y - c->y), 2);
            if (dist2(c->x, c->y, W->x, W->y) <= 1) daze(w, c, W->wait + 2);     /* in its middle, held until the next turn */
            ward_strike(w, i, c, dmg, (uint32_t)fw_mix(r + (uint32_t)k));
        }
        fx(w, FX_SPLASH, W->x, W->y, 3, 0, 0);
        return;
    case WD_WIND_GATE:
        for (int k = 0; k < n && k < 6 + 3 * W->level; k++) {
            FwCreature *c = &w->cr[hit[k]];
            int dx = sgn(c->x - W->x), dy = sgn(c->y - W->y);
            int wx = c->x, wy = c->y, hard;
            if (!dx && !dy) dx = 1;
            shove(w, c, dx, dy, 3 + W->level);
            /* thrown against something it cannot pass, it is hurt; and it lies winded */
            hard = dist2(wx, wy, c->x, c->y) < 3 + W->level && !FW_IS_GREAT(c->kind) ? 25 : 0;
            daze(w, c, 10);
            ward_strike(w, i, c, dmg + hard, (uint32_t)fw_mix(r + (uint32_t)k));
        }
        fx(w, FX_DUST, tx, ty, 2, 0, 0);
        return;
    case WD_CORAL: case WD_DRUM: case WD_THORNS: case WD_SPORES: case WD_FLAME:
        for (int k = 0; k < n; k++) {
            FwCreature *c = &w->cr[hit[k]];
            int d = dmg;
            uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k);
            if (W->kind == WD_FLAME && (c->kind == K_SKELETON || c->kind == K_ZOMBIE || c->kind == K_WRAITH)) d *= 2;
            if (W->kind == WD_SPORES && q % 12 == 0 && FW_IS_MONSTER(c->kind)) c->traits |= TR_MAD;
            if (W->kind == WD_DRUM) daze(w, c, 6);
            if (W->kind == WD_CORAL && FW_IS_MONSTER(c->kind) && !FW_IS_GREAT(c->kind)) {
                /* they stop to break it */
                c->task = TASK_RAID;
                c->tx = W->x, c->ty = W->y;
            }
            ward_strike(w, i, c, d, q);
        }
        fx(w, W->kind == WD_DRUM ? FX_QUAKE : W->kind == WD_FLAME ? FX_SPARK : W->kind == WD_SPORES ? FX_ACID : FX_DUST,
           W->x, W->y, W->kind == WD_DRUM ? range : 1, tx, ty);
        return;
    case WD_BULWARK:
        for (int k = 0; k < n; k++) {
            FwCreature *c = &w->cr[hit[k]];
            if (FW_IS_MONSTER(c->kind) && !FW_IS_GREAT(c->kind)) {
                c->task = TASK_RAID;
                c->tx = W->x;
                c->ty = W->y;
            }
        }
        return;
    case WD_PIPER:
        for (int k = 0; k < n; k++) {
            FwCreature *c = &w->cr[hit[k]];
            if (!FW_IS_MONSTER(c->kind) || FW_IS_GREAT(c->kind))
                continue;
            c->task = TASK_RAID;
            c->tx = W->x;
            c->ty = W->y;
            /* chance beside chance: some of those who arrive are chickens now */
            if ((W->combos & (1 << CB_FORTUNE)) && dist2(c->x, c->y, W->x, W->y) <= 1 && (uint32_t)fw_mix(r + (uint32_t)k) % 6 == 0) fowl(w, i, c);
        }
        if (r % 3 == 0) fx(w, FX_MAGIC, W->x, W->y, 1, 0, 0);
        return;
    case WD_VEIL:
        for (int k = 0; k < n && k < 1 + W->level; k++)
            if (FW_IS_MONSTER(w->cr[hit[k]].kind) && !FW_IS_GREAT(w->cr[hit[k]].kind)) {
                w->cr[hit[k]].traits |= TR_MAD;
                fx(w, FX_DREAD, w->cr[hit[k]].x, w->cr[hit[k]].y, 1, W->god, 0);
            }
        return;
    case WD_WELL:
        for (int k = 0, left = W->level; k < n && left; k++)
            if ((w->cr[hit[k]].hp <= dmg || w->cr[hit[k]].hp * 3 < max_hp(&w->cr[hit[k]])) && !FW_IS_GREAT(w->cr[hit[k]].kind)) {
                ward_strike(w, i, &w->cr[hit[k]], 5000, 1);
                fx(w, FX_DREAD, w->cr[hit[k]].x, w->cr[hit[k]].y, 2, W->god, 0);
                left--;
            }
        return;
    case WD_FORGE:
        splash = 1 + ((W->combos & (1 << CB_FIRESTORM)) != 0);
        break;
    case WD_DICE:
        dmg = (int)((r >> 4) % 6);
        dmg = (dmg == 5 ? 150 : 4 + dmg * 6) * percent[W->level] / 100 * (4 + W->boost) / 4;
        break;
    }
    /* one target, and with some combinations those beside it */
    ward_strike(w, i, &w->cr[hit[0]], dmg, r);
    if (W->kind == WD_FORGE)
        /* and they go on burning */
        for (int k = 0; k < n; k++)
            if (FW_IS_MONSTER(w->cr[hit[k]].kind) && dist2(w->cr[hit[k]].x, w->cr[hit[k]].y, tx, ty) <= splash) w->cr[hit[k]].carry = (uint8_t)(8 + 2 * W->level);
    if (splash)
        for (int k = 1; k < n; k++)
            if (dist2(w->cr[hit[k]].x, w->cr[hit[k]].y, tx, ty) <= splash)
                ward_strike(w, i, &w->cr[hit[k]], dmg * 2 / 3, (uint32_t)fw_mix(r + (uint32_t)k));
    if (W->kind == WD_SPIRE) fx(w, FX_BOLT, tx, ty, 1, W->x, W->y);
    else if (W->kind == WD_MIRROR) fx(w, FX_BEAM, W->x, W->y, 1, tx, ty);
    else if (W->kind == WD_FORGE) fx(w, FX_BREATH, W->x, W->y, 1, tx, ty);
    else fx(w, FX_SPARK, W->x, W->y, 1, tx, ty);
}

static void wards_step(FwWorld *w)
{
    if (w->tick % 5 == 0)
        for (int i = 0; i < w->ncr; i++)
            if (w->cr[i].carry && FW_IS_MONSTER(w->cr[i].kind) && w->cr[i].x >= 0) {
                w->cr[i].carry--;
                if (w->tick % 10 == 0) fx(w, FX_SPARK, w->cr[i].x, w->cr[i].y, 1, w->cr[i].x, w->cr[i].y);
                hurt(w, &w->cr[i], 3);
            }
    for (int i = 0; i < FW_MAX_WARDS; i++) {
        FwWard *W = &w->pan.ward[i];
        if (!W->alive)
            continue;
        if (W->wait) W->wait--;
        else ward_act(w, i);
        /* what stands next to it beats on it; the sea and fire take it too */
        if ((w->tick + (uint32_t)i) % 8 == 0) {
            const FwTile *t = fw_ctile(w, W->x, W->y);
            int hit[8], n = around(w, W->x, W->y, 1, W->god, 1, hit, 8), dmg = 0;
            for (int k = 0; k < n; k++)
                dmg += 8 + w->cr[hit[k]].level * 2 + (FW_IS_GREAT(w->cr[hit[k]].kind) ? 60 : 0);
            if (is_water(t->terrain)) dmg += 5000;
            if (t->terrain == T_LAVA) dmg += 100;
            if (dmg >= W->hp) ward_lost(w, i, 0);
            else W->hp = (uint16_t)(W->hp - dmg);
        }
    }
}

static void ward_build(FwWorld *w, int god, int kind, int x, int y)
{
    if (fw_may_ward(w, god, kind, x, y) != WW_OK)
        return;
    for (int i = 0; i < FW_MAX_WARDS; i++) {
        FwWard *W = &w->pan.ward[i];
        int had = 0;
        if (W->alive)
            continue;
        w->god[god].grace -= ward_cost(w, god, kind);
        *W = (FwWard){ 1, (uint8_t)kind, (uint8_t)god, 1, (int16_t)x, (int16_t)y, fw_wards[kind].hp, 0, 0, 10, 0, w->tick };
        fw_tile(w, x, y)->building = BL_NONE;
        if (fw_tile(w, x, y)->terrain == T_FOREST || fw_tile(w, x, y)->terrain == T_FARM) fw_tile(w, x, y)->terrain = T_GRASS;
        ward_neighbours(w);
        had = popcount(W->combos);
        count(w, god, CN_WARDS, 1);
        count(w, god, CN_COMBOS, had);
        w->pan.god[god].glory += w->pan.over || !w->pan.god[god].joined ? 0 : had;      /* not twice in the last act: it is given back as it was */
        fx(w, FX_BUILD, x, y, 2, 0, 0);
        if (had) fx(w, FX_MAGIC, x, y, 3, 0, 0);
        return;
    }
}

/* ---------------------------------------------------------------- rifts */

static int kingdoms_land(const FwWorld *w, int x, int y, int r)
{
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (w->vil[v].alive && dist2(w->vil[v].cx, w->vil[v].cy, x, y) < r)
            return 1;
    return 0;
}

/* can one walk from here to there, more or less straight? */
static int dry_way(const FwWorld *w, int x, int y, int tx, int ty)
{
    int n = dist2(x, y, tx, ty), wet = 0;
    for (int s = 1; s < n; s++)
        wet += !fw_walkable(w, x + (tx - x) * s / n, y + (ty - y) * s / n, K_SKELETON);
    return wet <= 1;
}

static int rift_strength(const FwWorld *w)
{
    uint32_t days = (w->tick - w->pan.start) / 1200;
    int s = 1 + (int)(days / 5) + (int)(w->pan.wrath / 250);
    if (w->mode == FW_NIGHT) s = 1 + w->pan.night + w->pan.night / 4 + (int)(w->pan.let_through / 2);     /* what is let through calls more */
    if (w->pan.rifts == RS_RELENTLESS) s += 1;
    return clampi(s, 1, 9);
}

/* what a rift is torn from decides what comes out of it */
static int country(const FwWorld *w, int x, int y)
{
    int n[RF_COUNT] = { 0 }, best = 0;
    for (int dy = -4; dy <= 4; dy++)
        for (int dx = -4; dx <= 4; dx++) {
            const FwTile *t;
            if (!fw_in(w, x + dx, y + dy))
                continue;
            t = fw_ctile(w, x + dx, y + dy);
            if (t->terrain == T_ASH || t->terrain == T_LAVA || t->terrain == T_ROCK || t->biome == B_CORRUPT) n[RF_BURNT] += 2;
            else if (t->terrain == T_SWAMP) n[RF_MARSH] += 3;
            else if (t->biome == B_TUNDRA || t->terrain == T_SNOW || t->terrain == T_ICE) n[RF_ICE]++;
            else if (t->biome == B_DESERT || t->terrain == T_SAND) n[RF_DESERT]++;
            else if (t->terrain == T_FOREST) n[RF_WOODS] += 2;
            else if (t->terrain == T_GRASS || t->terrain == T_FARM) n[RF_MEADOW]++;
        }
    for (int k = 1; k < RF_COUNT; k++)
        if (n[k] > n[best]) best = k;
    return best;
}

static int nearest_town(const FwWorld *w, int x, int y, uint32_t r)
{
    int best = -1, bs = 1 << 30;
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        const FwVillage *V = &w->vil[v];
        int s;
        if (!V->alive)
            continue;
        s = dist2(V->cx, V->cy, x, y) - (V->temple ? 8 : 0);
        if (s < bs || (s == bs && (r & 1))) best = v, bs = s;
    }
    return best;
}

/* the scar itself, asleep: at a place, or (x -1) at one some way from a town */
/* in a world with no wild country left: the fields between towns, clear of
   any house and not at anyone's hearth */
static int open_field(const FwWorld *w, int x, int y, int r)
{
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (w->vil[v].alive && dist2(w->vil[v].cx, w->vil[v].cy, x, y) < r) return 0;
    for (int j = -2; j <= 2; j++)
        for (int i = -2; i <= 2; i++)
            if (fw_in(w, x + i, y + j) && fw_ctile(w, x + i, y + j)->building) return 0;
    return 1;
}

static int rift_tear(FwWorld *w, uint32_t salt, int x0, int y0)
{
    int slot = -1, bx = x0, by = y0, found = x0 >= 0;
    FwRift *R;
    for (int i = 0; i < FW_MAX_RIFTS && slot < 0; i++)
        if (!w->pan.rift[i].alive) slot = i;
    if (slot < 0)
        return -1;
    for (int k = 0; k < 1100 && !found; k++) {
        uint32_t r = (uint32_t)fw_mix(w->seed ^ fw_mix(((uint64_t)salt << 24) ^ (uint64_t)k ^ 0x92));
        int v = (int)(r % FW_MAX_VILLAGES), a = (k < 400 ? 18 : k < 850 ? 9 : 5) + (int)((r >> 10) % 20), side = (int)((r >> 16) & 3);
        int off = (int)((r >> 18) % (uint32_t)(2 * a + 1)) - a, x, y, close = 0;
        for (int j = 0; j < FW_MAX_VILLAGES && !w->vil[v].alive; j++) v = (v + 1) % FW_MAX_VILLAGES;
        if (w->vil[v].alive) {
            x = w->vil[v].cx + (side == 0 ? a : side == 1 ? -a : off);
            y = w->vil[v].cy + (side == 2 ? a : side == 3 ? -a : off);
        } else {
            x = (int)((r >> 2) % (uint32_t)w->w);       /* no one here yet: anywhere on land */
            y = (int)((r >> 13) % (uint32_t)w->h);
        }
        for (int i = 0; i < FW_MAX_RIFTS; i++) close |= w->pan.rift[i].alive && dist2(w->pan.rift[i].x, w->pan.rift[i].y, x, y) < (k < 450 ? 14 : 10);
        if (close || !fw_in(w, x, y) || !fw_walkable(w, x, y, K_FOLK) || (k < 700 ? kingdoms_land(w, x, y, k < 200 ? 14 : k < 450 ? 10 : 7) : !open_field(w, x, y, k < 850 ? 8 : 5)) ||   /* a crowded world leaves less room */
            (w->vil[v].alive && !dry_way(w, x, y, w->vil[v].cx, w->vil[v].cy)))
            continue;
        found = 1, bx = x, by = y;
    }
    if (!found)
        return -1;
    R = &w->pan.rift[slot];
    memset(R, 0, sizeof *R);
    R->alive = 1;
    R->flavour = (uint8_t)country(w, bx, by);
    R->strength = 1;
    R->taint = 4;
    R->turn = (uint8_t)(fw_mix(w->seed + salt * 7u + (uint64_t)slot) & 255);
    R->x = (int16_t)bx;
    R->y = (int16_t)by;
    R->need = 110;
    R->opened = w->tick;
    return slot;
}

/* it is going to wake: how strong, what is coming and where it will go */
static void rift_ready(FwWorld *w, int i, int strength)
{
    static const uint8_t out[RF_COUNT][FW_RIFT_KINDS] = {
        [RF_MEADOW] = { K_SKELETON, K_ZOMBIE, K_ZOMBIE, K_SLIME },  [RF_WOODS] = { K_SKELETON, K_WRAITH, K_HARPY, K_ZOMBIE },
        [RF_ICE] = { K_RIME, K_SKELETON, K_RIME, K_WRAITH },        [RF_DESERT] = { K_SKELETON, K_SKELETON, K_DEMON, K_HARPY },
        [RF_MARSH] = { K_SLIME, K_ZOMBIE, K_SLIME, K_WRAITH },      [RF_BURNT] = { K_DEMON, K_SKELETON, K_DEMON, K_HARPY } };
    FwRift *R = &w->pan.rift[i];
    int towns = 0, v = nearest_town(w, R->x, R->y, 0);
    for (int k = 0; k < FW_MAX_VILLAGES; k++) towns += w->vil[k].alive;
    R->strength = (uint8_t)clampi(strength + R->nights, 1, 9);
    memcpy(R->kinds, out[R->flavour % RF_COUNT], sizeof R->kinds);
    R->boss = R->strength >= 8 ? K_DRAGON : R->strength >= 4 ? K_TROLL : 0;    /* the last is the worst */
    R->left = (uint16_t)((4 + 3 * R->strength) * (12 + towns) / 16);           /* a fuller world draws more of them */
    if (w->mode == FW_NIGHT) R->left = (uint16_t)(R->left * (16 + clampi((int)w->pan.let_through, 0, 24)) / 16);
    R->out = 0;
    R->town = (uint16_t)(v + 1);
    R->need = (uint16_t)(80 + 30 * R->strength);
    if (R->seal > R->need * 3 / 4) R->seal = (uint16_t)(R->need * 3 / 4);
}

static void rift_wake(FwWorld *w, int i, int hold)
{
    FwRift *R = &w->pan.rift[i];
    R->state = RA_OPEN;
    R->wait = (uint8_t)hold;
    R->opened = w->tick;
    R->until = w->tick + 460;
    /* what stood too near withers */
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -3; dx <= 3; dx++)
            if (fw_in(w, R->x + dx, R->y + dy) && fw_ctile(w, R->x + dx, R->y + dy)->terrain == T_FOREST) fw_tile(w, R->x + dx, R->y + dy)->terrain = T_GRASS;
    chronicle(w, EV_RIFT, R->flavour, i + 1, R->town, R->x, R->y, 0);
    fx(w, FX_ERA, R->x, R->y, 12, 0, 0);
    fx(w, FX_QUAKE, R->x, R->y, 6, 0, 0);
}

/* one at once, without a warning (an eclipse, or a god who asks for it) */
static int rift_open(FwWorld *w, uint32_t salt, int strength, int x, int y)
{
    int i = -1;
    /* a scar near the place, if there is one, or any that sleeps */
    for (int k = 0; k < FW_MAX_RIFTS && i < 0; k++)
        if (w->pan.rift[k].alive && w->pan.rift[k].state != RA_OPEN && (x < 0 || dist2(w->pan.rift[k].x, w->pan.rift[k].y, x, y) < 8)) i = k;
    if (i < 0) i = rift_tear(w, salt, x, y);
    if (i < 0)
        return 0;
    rift_ready(w, i, strength);
    rift_wake(w, i, 60);
    return 1;
}

static void rift_sealed(FwWorld *w, int i)
{
    FwRift *R = &w->pan.rift[i];
    int sum = 0, best = -1;
    R->alive = 0;
    w->pan.sealed++;
    for (int g = 0; g < FW_MAX_GODS; g++) {
        sum += R->by[g];
        if (R->by[g] && (best < 0 || R->by[g] > R->by[best])) best = g;
    }
    for (int g = 0; g < FW_MAX_GODS && sum; g++)
        if (R->by[g]) {
            int part = (20 + 6 * R->strength) * R->by[g] / sum;
            glory(w, g, part);
            w->god[g].grace += part * 2;
            if (R->by[g] * 4 >= sum) count(w, g, CN_SEALS, 1);
            if (w->pan.event.kind == WE_ECLIPSE) w->pan.event.favour[g] = (uint16_t)(w->pan.event.favour[g] + part);
        }
    fx(w, FX_EVOLVE, R->x, R->y, 6, 0, best < 0 ? 0 : best);
    if (best >= 0) {
        /* a relic, now and then: always the first */
        FwPanGod *P = &w->pan.god[best];
        uint32_t r = fw_rand(w, (uint32_t)i, R->opened, 0x94);
        int got = 0;
        if (P->relics != 255 && (!P->relics || r % 3 == 0 || R->strength >= 5))
            for (int k = 0, at = (int)((r >> 8) % RL_COUNT); k < RL_COUNT && !got; k++, at = (at + 1) % RL_COUNT)
                if (!((P->relics >> at) & 1)) {
                    P->relics |= (uint8_t)(1u << at);
                    got = at + 1;
                }
        chronicle(w, EV_RIFT_SEALED, best, got, 0, R->x, R->y, 0);
    }
}

/* where those who come out of a rift are going */
static void raid_target(const FwWorld *w, uint32_t r, FwCreature *c, int town)
{
    int best = town > 0 && w->vil[town - 1].alive ? town - 1 : nearest_town(w, c->x, c->y, r);
    if (best < 0) {
        c->task = TASK_WANDER;
        return;
    }
    c->task = TASK_RAID;
    c->tx = (int16_t)clampi(w->vil[best].cx + (int)((r >> 8) % 7) - 3, 0, w->w - 1);
    c->ty = (int16_t)clampi(w->vil[best].cy + (int)((r >> 16) % 7) - 3, 0, w->h - 1);
}

/* a god's push; one asleep is shut hard, and gives half as easily */
static void rift_push(FwWorld *w, int i, int god, int n)
{
    FwRift *R = &w->pan.rift[i];
    if (relic(w, god, RL_BELL)) n = n * 3 / 2;
    if (R->state == RA_ASLEEP) n = (n + 1) / 2;
    R->seal = (uint16_t)clampi(R->seal + n, 0, 60000);
    R->by[god] = (uint16_t)clampi(R->by[god] + n, 0, 60000);
    if (R->seal >= R->need) rift_sealed(w, i);
}

/* what peoples and wards can do without a god's hand: hold it, not close it */
static void rift_hold(FwWorld *w, int i, int god, int n)
{
    FwRift *R = &w->pan.rift[i];
    if (R->seal + n > R->need * 3 / 4)
        return;
    R->seal = (uint16_t)(R->seal + n);
    if (god >= 0) R->by[god] = (uint16_t)clampi(R->by[god] + n, 0, 60000);
}

/* a town's priests and soldiers go to an open rift near it by themselves */
int pan_stands_at(const FwWorld *w, const FwCreature *c, int *tx, int *ty)
{
    const FwVillage *V;
    if (!c->village || c->army || (c->job != JOB_SOLDIER && c->job != JOB_PRIEST) || c->id % 3 == 0)
        return 0;
    V = &w->vil[c->village - 1];
    for (int i = 0; i < FW_MAX_RIFTS; i++) {
        const FwRift *R = &w->pan.rift[i];
        if (R->alive && R->state == RA_OPEN && dist2(R->x, R->y, V->cx, V->cy) <= 26) {
            *tx = R->x + (int)(c->id % 7) - 3;
            *ty = R->y + (int)(c->id / 7 % 7) - 3;
            return 1;
        }
    }
    return 0;
}

/* what the taint does to the living, now and then */
static void taint_step(FwWorld *w, int i)
{
    const FwRift *R = &w->pan.rift[i];
    int n = w->ncr;
    for (int k = 0; k < n; k++) {
        FwCreature *c = &w->cr[k];
        uint32_t r;
        int d;
        if (!c->kind || c->x < 0 || FW_IS_THING(c->kind) || (d = dist2(c->x, c->y, R->x, R->y)) > R->taint + 4)
            continue;
        r = fw_rand(w, c->id, (uint32_t)i, 0xa1);
        if (FW_IS_ANIMAL(c->kind) && c->kind != K_FISH && d <= R->taint && !(c->traits & TR_MAD) && r % 30 == 0) {
            /* a beast that came too close turns */
            c->traits |= TR_MAD | TR_STRONG | TR_TOUGH;
            c->level = 3;
            c->hp = (uint16_t)max_hp(c);
            fx(w, FX_DREAD, c->x, c->y, 1, 0, 0);
        } else if (FW_IS_PERSON(c->kind) && !(c->flags & CF_DEAD)) {
            if (c->mood > 25) c->mood = (uint8_t)(c->mood - 2);         /* they go home shaken */
            if (R->state == RA_OPEN && r % 900 == 0 && !(c->flags & (CF_HERO | CF_PROPHET | CF_RULER))) {
                /* one who got up in the night and walked to it */
                int x = c->x, y = c->y;
                chronicle(w, EV_TAKEN, 0, c->village, 0, x, y, c->id);
                c->hp = 0;
                kill(w, c);
                spawn(w, K_WRAITH, x, y);
            }
        }
    }
}

static void rifts_step(FwWorld *w)
{
    for (int i = 0; i < FW_MAX_RIFTS; i++) {
        FwRift *R = &w->pan.rift[i];
        if (!R->alive)
            continue;
        if (w->tick % 50 == (uint32_t)i * 5) taint_step(w, i);
        if (R->state == RA_ASLEEP)
            continue;
        if (w->tick % 5 == 0 && R->state == RA_OPEN) {
            /* those who stand at its lip hold it: heroes and prophets best */
            int hit[24], n = around(w, R->x, R->y, 6, 0, 0, hit, 24), few = 0;
            for (int k = 0; k < n; k++) {
                const FwCreature *c = &w->cr[hit[k]];
                int p = c->village ? w->vil[c->village - 1].patron : 0;
                if (c->flags & (CF_HERO | CF_PROPHET)) rift_hold(w, i, p - 1, 2);
                else if (c->job == JOB_PRIEST || c->job == JOB_SOLDIER) {
                    if (++few % 3 == 0) rift_hold(w, i, p - 1, 1);
                }
            }
            if (w->tick % 25 == 0) fx(w, FX_DREAD, R->x, R->y, 3, 0, 0);
        }
        if (R->state == RA_OMEN)
            continue;
        if (R->wait) {
            if (--R->wait == 12 && R->left > 1) fx(w, FX_QUAKE, R->x, R->y, 4, 0, 0);       /* the ground gives warning */
        } else {
          /* the stronger ones let them go in bands: as many in a night, but together */
          int band = R->strength >= 3 || (w->mode == FW_NIGHT && w->pan.night >= 3) ? 2 + R->strength / 2 : 1;
          int led = band > 1 && R->left > 1 && (R->strength >= 6 || (w->mode == FW_NIGHT && w->pan.night >= 7));
          if (R->left) R->wait = (uint8_t)clampi(clampi(34 - 3 * R->strength, 8, 40) * band, 8, 250);
          if (w->mode == FW_NIGHT) band += clampi((int)w->pan.let_through, 0, 24) / 6;       /* what is let through calls more */
          for (int m = 0; m < band && R->left; m++) {
            uint32_t r = fw_rand(w, (uint32_t)i, R->out, 0x95);
            int kind = R->left == 1 && R->boss ? R->boss : R->kinds[(r >> 4) % FW_RIFT_KINDS];
            FwCreature *c = spawn(w, kind, R->x + (int)(r % 3) - 1, R->y + (int)((r >> 2) % 3) - 1);
            R->left--;
            R->out++;
            if (c && m == 0 && led && !FW_IS_GREAT(kind)) c->traits |= TR_GIANT | TR_TOUGH | TR_STRONG;
            if (c && R->pad[0]) R->pad[0]--, c->traits |= TR_MAD;      /* Ombrine has whispered to them */
            if (c) {
                c->level = (uint8_t)(R->strength * 2 / 3);
                c->hp = (uint16_t)max_hp(c);
                raid_target(w, r, c, R->town);
                fx(w, FX_SMOKE, c->x, c->y, 2, 0, 0);
                if (R->out == 1 && led) chronicle(w, EV_HERALD, 0, R->town, 0, c->x, c->y, c->id);
            }
          }
        }
        if (w->tick >= R->until) {
            /* dawn: it sleeps again, and is the stronger for the night */
            R->state = RA_ASLEEP;
            if (R->nights < 6) R->nights++;
            if (R->taint < 11) R->taint++;
            R->seal = (uint16_t)(R->seal / 3);
            for (int g = 0; g < FW_MAX_GODS; g++) R->by[g] /= 3;
            w->pan.let_through++;
            chronicle(w, EV_RIFT_SHUT, R->flavour, R->out, R->town, R->x, R->y, 0);
            fx(w, FX_SMOKE, R->x, R->y, 4, 0, 0);
        }
    }
    /* a herald: while it stands, those round it get up again */
    if (w->tick % 20 == 3)
        for (int i = 0; i < w->ncr; i++) {
            const FwCreature *h = &w->cr[i];
            if (!(h->traits & TR_GIANT) || h->task != TASK_RAID || h->x < 0 || !FW_IS_MONSTER(h->kind) || h->kind == K_GOLEM || (h->traits & TR_MAD)) continue;
            for (int k = 0; k < w->ncr; k++) {
                FwCreature *c = &w->cr[k];
                if (k == i || !FW_IS_MONSTER(c->kind) || c->x < 0 || c->task != TASK_RAID || dist2(c->x, c->y, h->x, h->y) > 5) continue;
                if (c->hp < max_hp(c)) c->hp = (uint16_t)clampi(c->hp + 12, 0, max_hp(c));
            }
        }
    /* raiders who have arrived look for the next town */
    if (w->tick % 40 == 7)
        for (int i = 0; i < w->ncr; i++) {
            FwCreature *c = &w->cr[i];
            if (c->task == TASK_RAID && FW_IS_MONSTER(c->kind) && c->id != w->pan.giant && c->x >= 0 && dist2(c->x, c->y, c->tx, c->ty) <= 2)
                raid_target(w, fw_rand(w, c->id, 0, 0x96), c, 0);
        }
    if (w->pan.wrath && w->tick % 10 == 0) w->pan.wrath--;
}

/* dusk: which will wake tonight; nightfall: they do */
#define DUSK 580
static void nightfall(FwWorld *w)
{
    uint32_t day = w->tick / 1200 + 1, r = fw_rand(w, day, 0, 0x97);
    int n = 0, s = rift_strength(w), any = 0;
    if (DAY_TICK(w) == 700)
        for (int i = 0; i < FW_MAX_RIFTS; i++)
            if (w->pan.rift[i].alive && w->pan.rift[i].state == RA_OMEN) rift_wake(w, i, 20);
    if (DAY_TICK(w) != DUSK || w->pan.last_night == day || w->pan.over)
        return;
    w->pan.last_night = day;
    for (int v = 0; v < FW_MAX_VILLAGES; v++) any |= w->vil[v].alive;
    if (!any)
        return;
    if (w->mode == FW_NIGHT) {
        if (w->pan.night < 255) w->pan.night++;
        chronicle(w, EV_NIGHTFALL, 0, w->pan.night, 0, 0, 0, 0);
        s = rift_strength(w);
        n = 1 + w->pan.night / 2 + (w->pan.night % 5 == 0) + (w->pan.night >= 7);
    } else {
        switch (w->pan.rifts) {
        case RS_RARE: n = (r % 100) < 25 + w->pan.wrath / 8; break;
        case RS_NIGHTLY: n = 1 + (s >= 4) + (w->pan.wrath > 500); break;
        case RS_RELENTLESS: n = 2 + s / 3; break;
        }
    }
    if (w->tick < w->pan.held_until)
        return;                              /* a remembrance holds them all shut */
    for (int k = 0; k < n; k++) {
        /* the scars that are there first, then a new one tears */
        int i = -1, c = 0;
        for (int j = 0; j < FW_MAX_RIFTS; j++)
            if (w->pan.rift[j].alive && w->pan.rift[j].state == RA_ASLEEP && fw_rand(w, (uint32_t)j, (uint32_t)k, 0xa2) % (uint32_t)++c == 0) i = j;
        /* the long nights look for the faithful, wherever they are */
        if (w->mode == FW_NIGHT && w->pan.night >= 4 && (k % 2 == 0 || w->pan.night >= 7)) {
            uint32_t q = fw_rand(w, day, (uint32_t)k, 0xa3);
            int at = -1, m = 0, j;
            for (int v = 0; v < FW_MAX_VILLAGES; v++)
                if (w->vil[v].alive && w->vil[v].patron && (uint32_t)fw_mix(q + (uint32_t)v) % (uint32_t)++m == 0) at = v;
            if (at >= 0) {
                /* a scar close by, or a new one */
                for (j = 0; j < FW_MAX_RIFTS; j++)
                    if (w->pan.rift[j].alive && w->pan.rift[j].state == RA_ASLEEP && dist2(w->pan.rift[j].x, w->pan.rift[j].y, w->vil[at].cx, w->vil[at].cy) < 30) break;
                if (j < FW_MAX_RIFTS) i = j;
                else {
                    /* on one side of it or another: a town by the sea is found too */
                    static const int8_t side[8][2] = { { 19, -4 }, { -19, 5 }, { 3, 17 }, { -5, -17 }, { 15, 12 }, { -15, -12 }, { 14, -13 }, { -14, 13 } };
                    for (int d = 0; d < 8; d++) {
                        int x = w->vil[at].cx + side[(d + (q >> 8)) & 7][0], y = w->vil[at].cy + side[(d + (q >> 8)) & 7][1];
                        if (x > 4 && y > 4 && x < w->w - 5 && y < w->h - 5 && !is_water(fw_ctile(w, x, y)->terrain) &&
                            (j = rift_tear(w, day * 16 + 8 + (uint32_t)k, x, y)) >= 0) {
                            i = j;
                            break;
                        }
                    }
                }
            }
        }
        if (i < 0) i = rift_tear(w, day * 16 + (uint32_t)k, -1, -1);
        if (i < 0)
            break;
        rift_ready(w, i, s);
        w->pan.rift[i].state = RA_OMEN;
        chronicle(w, EV_OMEN, w->pan.rift[i].flavour, i + 1, w->pan.rift[i].town, w->pan.rift[i].x, w->pan.rift[i].y, 0);
        fx(w, FX_DREAD, w->pan.rift[i].x, w->pan.rift[i].y, 6, 0, 0);
    }
}

/* ------------------------------------------------- those who came before */

/* once in a world's life: the scars that are as old as it is, and the seals */
static void lay_old_things(FwWorld *w)
{
    int n = 3 + w->size * 2, live = w->pan.rifts != RS_OFF || w->mode == FW_NIGHT;
    if (live && !(w->pan.laid & 2)) {
        w->pan.laid |= 2;
        for (int k = 0; k < 2 + w->size; k++) rift_tear(w, 900 + (uint32_t)k, -1, -1);
    }
    if (w->pan.laid & 1)
        return;
    w->pan.laid |= 1;
    for (int k = 0, at = 0; k < 900 && at < n && at < FW_MAX_SEALS; k++) {
        uint32_t r = (uint32_t)fw_mix(w->seed ^ fw_mix((uint64_t)k + 0x5ea1));
        int x = (int)(r % (uint32_t)w->w), y = (int)((r >> 14) % (uint32_t)w->h), close = 0;
        const FwTile *t = fw_ctile(w, x, y);
        for (int i = 0; i < at; i++) close |= dist2(w->pan.seal[i].x, w->pan.seal[i].y, x, y) < 24;
        for (int i = 0; i < FW_MAX_RIFTS; i++) close |= w->pan.rift[i].alive && dist2(w->pan.rift[i].x, w->pan.rift[i].y, x, y) < 10;
        if (close || (t->terrain != T_GRASS && t->terrain != T_HILLS && t->terrain != T_SAND && t->terrain != T_FOREST) ||
            kingdoms_land(w, x, y, 11))
            continue;
        w->pan.seal[at].alive = 1;
        w->pan.seal[at].line = (uint8_t)(((r >> 5) + (uint32_t)at * 5) % FW_SEAL_LINES);
        w->pan.seal[at].kind = (uint8_t)(((r >> 9) + (uint32_t)at) % RM_COUNT);
        w->pan.seal[at].x = (int16_t)x;
        w->pan.seal[at].y = (int16_t)y;
        fw_tile(w, x, y)->terrain = t->terrain == T_FOREST ? T_GRASS : t->terrain;
        at++;
    }
}

/* people who linger at a seal tend it, without quite knowing why */
static void seals_step(FwWorld *w)
{
    for (int i = 0; i < FW_MAX_SEALS; i++) {
        FwSeal *S = &w->pan.seal[i];
        int hit[16], n;
        if (!S->alive || S->spent)
            continue;
        n = around(w, S->x, S->y, 4, 0, 0, hit, 16);
        for (int k = 0; k < n; k++) {
            const FwCreature *c = &w->cr[hit[k]];
            int g = c->village ? w->vil[c->village - 1].patron - 1 : -1, by = 1;
            if (g < 0)
                continue;
            if (c->job == JOB_PRIEST) by = 3;
            if (c->flags & CF_PROPHET) by = 5;
            S->tended[g] = (uint16_t)(S->tended[g] + by);
            if (S->tended[g] >= FW_SEAL_TEND) {
                S->spent = (uint8_t)(g + 1);
                if (w->pan.god[g].remember[S->kind] < 9) w->pan.god[g].remember[S->kind]++;
                glory(w, g, 12);
                chronicle(w, EV_SEAL, g, S->line, S->kind, S->x, S->y, 0);
                fx(w, FX_FAITH, S->x, S->y, 5, g, 0);
                break;
            }
        }
    }
}

static void remember(FwWorld *w, int god, int kind, int x, int y)
{
    FwPanGod *P = &w->pan.god[god];
    if (kind < 0 || kind >= RM_COUNT || !fw_in(w, x, y))
        return;
    if (LIMITED(w)) {
        if (!P->remember[kind])
            return;
        if (kind == RM_GIANT && w->pan.giant)
            return;                          /* one is up already */
        P->remember[kind]--;
    }
    switch (kind) {
    case RM_GIANT: {
        FwCreature *c;
        if (w->pan.giant || !(c = spawn(w, K_GOLEM, x, y)))
            return;
        c->level = 14;
        c->traits |= TR_GIANT | TR_TOUGH | TR_STRONG | TR_BLESSED;
        c->hp = (uint16_t)(max_hp(c) + 900);
        c->task = TASK_RAID;
        w->pan.giant = c->id;
        w->pan.giant_until = w->tick + 1000;
        w->pan.giant_god = (uint8_t)god;
        fx(w, FX_QUAKE, x, y, 8, 0, 0);
        break;
    }
    case RM_ROAD: {
        /* from the place to the nearest town, over whatever has covered it since */
        int v = nearest_town(w, x, y, 0), n;
        if (v < 0)
            return;
        n = clampi(dist2(x, y, w->vil[v].cx, w->vil[v].cy), 1, 60);
        for (int s = 0; s <= n; s++)
            for (int side = 0; side < 2; side++) {
                int xx = x + (w->vil[v].cx - x) * s / n + (side && abs(w->vil[v].cy - y) > abs(w->vil[v].cx - x));
                int yy = y + (w->vil[v].cy - y) * s / n + (side && abs(w->vil[v].cy - y) <= abs(w->vil[v].cx - x));
                FwTile *t;
                if (!fw_in(w, xx, yy))
                    continue;
                t = fw_tile(w, xx, yy);
                if (is_water(t->terrain) || t->terrain == T_LAVA) {
                    t->terrain = T_ROCK;
                    set_height(t, 98);
                    t->terrain = T_SAND;
                    fx(w, FX_SPLASH, xx, yy, 1, 0, 0);
                }
                if (!t->building && t->terrain != T_MOUNTAIN && t->terrain != T_SNOW) t->flags |= TF_ROAD;
            }
        witness(w, god, P_BOUNTY, w->vil[v].cx, w->vil[v].cy, 3);
        break;
    }
    case RM_HOLD:
        /* until the next dusk but one, nothing opens; what is open shuts, and is not the stronger for it */
        w->pan.held_until = w->tick - w->tick % 1200 + 1200 + DUSK + 1;
        for (int i = 0; i < FW_MAX_RIFTS; i++)
            if (w->pan.rift[i].alive) {
                w->pan.rift[i].state = RA_ASLEEP;
                fx(w, FX_MAGIC, w->pan.rift[i].x, w->pan.rift[i].y, 4, 0, 0);
            }
        break;
    case RM_DEAD:
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            FwVillage *V = &w->vil[v];
            if (!V->alive || !V->patron || (V->patron != god + 1 && !fw_pact(w, V->patron - 1, god)))
                continue;
            for (int k = 0; k < 6; k++) {
                FwCreature *c = spawn(w, V->race, V->cx + k % 3 - 1, V->cy + k / 3);
                if (!c)
                    break;
                c->village = (uint16_t)(v + 1);
                V->pop++;
                c->flags |= CF_DEAD;
                c->job = JOB_SOLDIER;
                c->age = 30;
                c->level = 6;
                c->traits |= TR_BLESSED | TR_BRAVE | TR_STRONG;
                c->weapon = FW_WEAPON(WP_SWORD, MAT_STEEL);
                c->hp = (uint16_t)max_hp(c);
            }
            fx(w, FX_HEAL, V->cx, V->cy, 3, 0, 0);
        }
        w->pan.dead_out = 1;
        break;
    case RM_WARM:
        w->pan.warm_until = w->tick + 1200;
        fx(w, FX_HEAL, x, y, 12, 0, 0);
        glory(w, god, 6);                    /* for everyone, rivals too: it is noticed */
        break;
    }
    chronicle(w, EV_REMEMBER, god, kind, 0, x, y, 0);
    fx(w, FX_ERA, x, y, 14, 0, 0);
}

static void remembrances_step(FwWorld *w)
{
    if (w->pan.giant) {
        FwCreature *c = live(w, w->pan.giant);
        if (!c) {
            w->pan.giant = 0;
        } else {
            int best = -1, bs = 1 << 30;
            for (int i = 0; i < FW_MAX_RIFTS; i++)
                if (w->pan.rift[i].alive) {
                    int s = dist2(w->pan.rift[i].x, w->pan.rift[i].y, c->x, c->y) - (w->pan.rift[i].state == RA_OPEN ? 200 : 0);
                    if (s < bs) bs = s, best = i;
                }
            c->hurt = 3;                     /* awake: it fights what comes */
            if (best >= 0) {
                c->task = TASK_RAID;
                c->tx = w->pan.rift[best].x;
                c->ty = w->pan.rift[best].y;
                if (w->tick % 5 == 0 && dist2(c->x, c->y, c->tx, c->ty) <= 3) {
                    fx(w, FX_DUST, c->x, c->y, 2, 0, 0);
                    rift_push(w, best, w->pan.giant_god, w->pan.rift[best].state == RA_ASLEEP ? 6 : 3);
                }
            }
            if (w->tick >= w->pan.giant_until) {
                /* it lies down, and is a hill again */
                for (int dy = -2; dy <= 2; dy++)
                    for (int dx = -2; dx <= 2; dx++)
                        if (fw_in(w, c->x + dx, c->y + dy) && abs(dx) + abs(dy) < 4) {
                            FwTile *t = fw_tile(w, c->x + dx, c->y + dy);
                            if (!t->building && !is_water(t->terrain)) set_height(t, 180 - (abs(dx) + abs(dy)) * 4), t->terrain = T_HILLS;
                        }
                chronicle(w, EV_GIANT_LIES, 0, 0, 0, c->x, c->y, 0);
                fx(w, FX_QUAKE, c->x, c->y, 5, 0, 0);
                c->kind = K_NONE;
                w->pan.giant = 0;
            }
        }
    }
    if (w->pan.dead_out && DAY_TICK(w) == 1100) {
        /* the honoured dead go with the morning */
        w->pan.dead_out = 0;
        for (int i = 0; i < w->ncr; i++)
            if (w->cr[i].kind && (w->cr[i].flags & CF_DEAD)) {
                FwCreature *c = &w->cr[i];
                fx(w, FX_HEAL, c->x, c->y, 0, 0, 0);
                if (c->village && w->vil[c->village - 1].pop) w->vil[c->village - 1].pop--;
                c->kind = K_NONE;
            }
    }
    if (w->tick % 50 == 20) {
        if (w->tick < w->pan.warm_until) {
            for (int v = 0; v < FW_MAX_VILLAGES; v++)
                if (w->vil[v].alive) w->vil[v].res[RES_FOOD] += 4 + w->vil[v].pop / 6;
            for (int i = 0; i < w->ncr; i++)
                if (FW_IS_PERSON(w->cr[i].kind)) w->cr[i].hp = (uint16_t)clampi(w->cr[i].hp + 8, 0, max_hp(&w->cr[i]));
        }
        /* the saints look after their own towns */
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            FwVillage *V = &w->vil[v];
            if (!V->alive) {
                w->pan.saint[v].domain = 0;
                continue;
            }
            switch (w->pan.saint[v].domain) {
            case ST_HARVEST: V->res[RES_FOOD] += 3 + V->pop / 10; break;
            case ST_WATCH: {
                int hit[1];
                if (around(w, V->cx, V->cy, 9, V->patron - 1, 1, hit, 1)) {
                    fx(w, FX_BEAM, V->cx, V->cy, 1, w->cr[hit[0]].x, w->cr[hit[0]].y);
                    hurt(w, &w->cr[hit[0]], 35);
                }
                break;
            }
            case ST_COURAGE: V->loyalty = (uint8_t)clampi(V->loyalty + 2, 0, 100); break;
            }
        }
        for (int i = 0; i < w->ncr; i++) {
            FwCreature *c = &w->cr[i];
            int d = FW_IS_PERSON(c->kind) && c->village ? w->pan.saint[c->village - 1].domain : 0;
            if (d == ST_HEALING) c->hp = (uint16_t)clampi(c->hp + 6, 0, max_hp(c));
            if (d == ST_COURAGE) c->traits |= TR_BRAVE;
        }
    }
}

/* a prophet or a hero of a town has died: the town may keep them */
static void sainthood(FwWorld *w, const FwCreature *c)
{
    FwSaint *S;
    char nm[64];
    if (!c->village || !(c->flags & (CF_PROPHET | CF_HERO)) || (c->flags & CF_DEAD) || !w->vil[c->village - 1].patron)
        return;
    S = &w->pan.saint[c->village - 1];
    if (S->domain && !(c->flags & CF_PROPHET))
        return;                              /* only a prophet takes the place of another */
    S->domain = (uint8_t)(c->flags & CF_PROPHET ? (c->id & 1 ? ST_HEALING : ST_HARVEST) : c->id & 1 ? ST_COURAGE : ST_WATCH);
    fw_creature_name(w, c, nm, sizeof nm);
    {
        /* the first name, without a title */
        const char *p = nm;
        char *sp;
        static const char *const titles[] = { "Prophet ", "King ", "Queen ", "Captain ", "Hero ", "Chief " };
        for (size_t k = 0; k < sizeof titles / sizeof titles[0]; k++)
            if (!strncmp(p, titles[k], strlen(titles[k]))) p += strlen(titles[k]);
        snprintf(S->name, sizeof S->name, "%.26s", p);
        if ((sp = strchr(S->name, ' ')) != NULL) *sp = 0;
    }
    chronicle(w, EV_SAINT, S->domain, c->village, 0, c->x, c->y, c->id);
}

/* --------------------------------------------------- the signature powers */

static int sign_rest(const FwWorld *w, int god)
{
    int t = LIMITED(w) ? 900 : 100;
    return relic(w, god, RL_FEATHER) ? t * 2 / 3 : t;
}

static void daybreak(FwWorld *w, int god, int x, int y)
{
    int hit[24], n = around(w, x, y, 10, god, 1, hit, 24);
    for (int k = 0; k < n; k++) {
        int kd = w->cr[hit[k]].kind;
        hurt(w, &w->cr[hit[k]], kd == K_SKELETON || kd == K_ZOMBIE || kd == K_WRAITH ? 220 : 70);
    }
    for (int i = 0; i < w->ncr; i++) {
        FwCreature *c = &w->cr[i];
        if (!FW_IS_PERSON(c->kind) || c->x < 0 || dist2(c->x, c->y, x, y) > 10)
            continue;
        if (c->strain) {
            cure(w, c, 1);
            count(w, god, CN_HEALED, 1);
        }
        c->hp = (uint16_t)max_hp(c);
        c->traits &= (uint16_t)~(TR_CURSED | TR_MAD);
    }
    for (int i = 0; i < FW_MAX_RIFTS; i++)
        if (w->pan.rift[i].alive && dist2(w->pan.rift[i].x, w->pan.rift[i].y, x, y) <= 10)
            rift_push(w, i, god, w->pan.rift[i].need / 2);
    fx(w, FX_FLASH, x, y, 5, 0, 0);
    fx(w, FX_HEAL, x, y, 10, 0, 0);
    witness(w, god, P_HEAL, x, y, 10);
}

static void dice(FwWorld *w, int god, int x, int y)
{
    uint32_t r = fw_rand(w, (uint32_t)x, (uint32_t)y, 0x98);
    int hit[24], n, roll = (int)(r % 6);
    switch (roll) {
    case 0:                                  /* every monster in sight becomes a chicken */
        n = around(w, x, y, 9, god, 1, hit, 24);
        for (int k = 0; k < n; k++) {
            FwCreature *c = &w->cr[hit[k]];
            if (!FW_IS_MONSTER(c->kind) || FW_IS_GREAT(c->kind))
                continue;
            c->kind = K_CHICKEN, c->hp = 10, c->level = 0, c->traits = 0, c->task = TASK_WANDER;
            fx(w, FX_MAGIC, c->x, c->y, 1, 0, 0);
            count(w, god, CN_SLAIN, 1);
        }
        if (n) break;
        /* fall through */
    case 1:                                  /* gold and grain */
        for (int v = 0; v < FW_MAX_VILLAGES; v++)
            if (w->vil[v].alive && dist2(w->vil[v].cx, w->vil[v].cy, x, y) <= 14) {
                w->vil[v].res[RES_GOLD] += 120;
                w->vil[v].res[RES_FOOD] += 150;
            }
        witness(w, god, P_BOUNTY, x, y, 8);
        break;
    case 2:                                  /* a star, aimed at the worst thing near */
        n = around(w, x, y, 14, god, 1, hit, 24);
        {
            FwCreature *m = spawn(w, K_METEOR, n ? w->cr[hit[n / 2]].x : x, n ? w->cr[hit[n / 2]].y : y);
            if (m) {
                if (n) m->x = w->cr[hit[n / 2]].x, m->y = w->cr[hit[n / 2]].y;
                m->carry = 12;
                m->kingdom = (uint16_t)(god + 1);
            }
        }
        break;
    case 3:                                  /* everyone nearby is having a lucky day */
        for (int i = 0; i < w->ncr; i++) {
            FwCreature *c = &w->cr[i];
            if (FW_IS_PERSON(c->kind) && c->x >= 0 && dist2(c->x, c->y, x, y) <= 8) {
                c->traits |= TR_LUCKY | TR_BLESSED;
                c->mood = 100;
            }
        }
        witness(w, god, P_BLESS, x, y, 8);
        break;
    case 4:                                  /* daybreak, borrowed without asking */
        daybreak(w, god, x, y);
        break;
    default:                                 /* and once in six, a troll */
        {
            FwCreature *c = spawn(w, K_TROLL, x, y);
            if (c) chronicle(w, EV_MONSTER, 0, 0, 0, c->x, c->y, c->id);
            w->god[god].grace += 40;         /* it was quite funny */
        }
    }
    fx(w, FX_MAGIC, x, y, 6, 0, 0);
}

/* two gods who are sworn to each other, at one place within a few seconds:
   something neither can do alone */
static void joint(FwWorld *w, int god, int x, int y)
{
    FwPanGod *P = &w->pan.god[god];
    for (int o = 0; o < FW_MAX_GODS; o++) {
        FwPanGod *O = &w->pan.god[o];
        int hit[24], n;
        if (o == god || !O->joined || !fw_pact(w, god, o) || !O->sign_at || w->tick - O->sign_at > 80 ||
            dist2(O->sign_x, O->sign_y, x, y) > 10)
            continue;
        n = around(w, x, y, 14, god, 1, hit, 24);
        for (int k = 0; k < n; k++) hurt(w, &w->cr[hit[k]], 260);
        for (int i = 0; i < w->ncr; i++) {
            FwCreature *c = &w->cr[i];
            if (!FW_IS_PERSON(c->kind) || c->x < 0 || dist2(c->x, c->y, x, y) > 14)
                continue;
            if (c->strain) cure(w, c, 1);
            c->traits |= TR_BLESSED;
            c->mood = 100;
            c->hp = (uint16_t)max_hp(c);
        }
        for (int i = 0; i < FW_MAX_RIFTS; i++)
            if (w->pan.rift[i].alive && dist2(w->pan.rift[i].x, w->pan.rift[i].y, x, y) <= 14) {
                w->pan.rift[i].by[o] = (uint16_t)(w->pan.rift[i].by[o] + 60);
                w->pan.rift[i].by[god] = (uint16_t)(w->pan.rift[i].by[god] + 60);
                w->pan.rift[i].seal = w->pan.rift[i].need;
                rift_push(w, i, god, 1);
            }
        glory(w, god, 15);
        glory(w, o, 15);
        O->sign_at = 0;                      /* spent: a third would need another */
        chronicle(w, EV_JOINT, god, o, 0, x, y, 0);
        fx(w, FX_EVOLVE, x, y, 14, 0, god);
        fx(w, FX_EVOLVE, x, y, 9, 0, o);
        fx(w, FX_FLASH, x, y, 5, 0, 0);
        return;
    }
    P->sign_at = w->tick + !w->tick;
    P->sign_x = (int16_t)x;
    P->sign_y = (int16_t)y;
}

/* a signature used at a rift does something of its own to it (Solenne's, Vorr's and Ysolde's have always) */
static void sign_rift(FwWorld *w, int god, int d, int x, int y)
{
    uint32_t r = fw_rand(w, (uint32_t)god, (uint32_t)(x * 512 + y), 0xb1);
    for (int i = 0; i < FW_MAX_RIFTS; i++) {
        FwRift *R = &w->pan.rift[i];
        if (!R->alive || dist2(R->x, R->y, x, y) > 10) continue;
        fx(w, FX_EVOLVE, R->x, R->y, 4, 0, god);
        switch (d) {
        case D_BRANNOC:                      /* a lid of stone: nothing comes out for ten seconds */
            if (R->state == RA_OPEN && R->wait < 100) R->wait = 100;
            rift_push(w, i, god, 60);
            break;
        case D_OMBRINE:                      /* and the next four that come out turn on the others */
            R->pad[0] = 4;
            rift_push(w, i, god, 60);
            break;
        case D_PIM: rift_push(w, i, god, 20 * (1 + (int)(r % 6))); break;
        case D_MAREN: rift_push(w, i, god, 70); break;
        case D_KAZMAR: rift_push(w, i, god, 70); break;
        }
    }
}

static void sign(FwWorld *w, int god, int which, int x, int y)
{
    FwPanGod *P = &w->pan.god[god];
    int d = P->deity == D_ALL ? which : P->deity, hit[24], n;
    if (d <= D_NONE || d >= D_ALL || !fw_in(w, x, y))
        return;
    /* a thunderhead already in the sky only moves */
    if (d == D_VORR && P->storm_until > w->tick) {
        P->storm_x = (int16_t)x;
        P->storm_y = (int16_t)y;
        return;
    }
    if (w->tick < P->sign_ready)
        return;
    P->sign_ready = w->tick + (uint32_t)sign_rest(w, god);
    chronicle(w, EV_SIGN, god, d, 0, x, y, 0);
    joint(w, god, x, y);
    switch (d) {
    case D_MAREN:
        fx(w, FX_SPLASH, x, y, 9, 0, 0);
        n = around(w, x, y, 9, god, 1, hit, 24);
        for (int k = 0; k < n; k++) {
            FwCreature *c = &w->cr[hit[k]];
            int dx = sgn(c->x - x), dy = sgn(c->y - y);
            if (!dx && !dy) dy = 1;
            hurt(w, c, 90);
            shove(w, c, dx, dy, 8);
        }
        for (int dy = -9; dy <= 9; dy++)
            for (int dx = -9; dx <= 9; dx++)
                if (fw_in(w, x + dx, y + dy) && dx * dx + dy * dy <= 85) {
                    FwTile *t = fw_tile(w, x + dx, y + dy);
                    t->fire = 0;
                    t->wet = 200;
                    if (t->terrain == T_LAVA) t->terrain = T_ROCK;
                    if (((dx + dy) & 3) == 0) fx(w, FX_SPLASH, x + dx, y + dy, 2, 0, 0);
                }
        witness(w, god, P_RAIN, x, y, 9);
        break;
    case D_VORR:
        P->storm_x = (int16_t)x;
        P->storm_y = (int16_t)y;
        P->storm_until = w->tick + 300;
        witness(w, god, P_RAIN, x, y, 9);             /* it is rain, too: a prayer for it is answered */
        break;
    case D_BRANNOC:
        for (int dy = -8; dy <= 8; dy++)
            for (int dx = -8; dx <= 8; dx++) {
                FwTile *t;
                int e = dx * dx + dy * dy;
                if (!fw_in(w, x + dx, y + dy))
                    continue;
                t = fw_tile(w, x + dx, y + dy);
                if (e >= 50 && e <= 66 && !is_water(t->terrain) && (!t->building || FW_IS_RUBBLE(t->building)) &&
                    t->terrain != T_MOUNTAIN && t->terrain != T_SNOW && t->terrain != T_LAVA && !(t->flags & TF_ROAD)) {
                    t->building = BL_WALL;
                    if (t->terrain == T_FOREST || t->terrain == T_FARM) t->terrain = T_GRASS;
                    fx(w, FX_DUST, x + dx, y + dy, 1, 0, 0);
                }
                if (e < 50) t->fire = 0;
            }
        for (int i = 0; i < FW_MAX_WARDS; i++)
            if (w->pan.ward[i].alive && dist2(w->pan.ward[i].x, w->pan.ward[i].y, x, y) <= 8)
                w->pan.ward[i].hp = (uint16_t)(fw_wards[w->pan.ward[i].kind].hp * w->pan.ward[i].level);
        for (int i = 0; i < w->ncr; i++)
            if (FW_IS_PERSON(w->cr[i].kind) && w->cr[i].x >= 0 && dist2(w->cr[i].x, w->cr[i].y, x, y) <= 7)
                w->cr[i].hp = (uint16_t)clampi(w->cr[i].hp + 50, 0, max_hp(&w->cr[i]));
        witness(w, god, P_BLESS, x, y, 7);
        break;
    case D_YSOLDE:
        for (int dy = -5; dy <= 5; dy++)
            for (int dx = -5; dx <= 5; dx++)
                if (fw_in(w, x + dx, y + dy) && ((dx * 7 + dy * 5) & 3) == 0) {
                    FwTile *t = fw_tile(w, x + dx, y + dy);
                    if ((t->terrain == T_GRASS || t->terrain == T_ASH) && !t->building && !(t->flags & TF_ROAD)) t->terrain = T_FOREST;
                }
        for (int k = 0; k < 8; k++) {
            FwCreature *c = spawn(w, k < 5 ? K_BEAR : K_BOAR, x + k % 3 - 1, y + k / 3 - 1);
            if (!c)
                continue;
            c->level = 6;
            c->food = 250;                   /* fed: it hunts no people and no sheep for a while */
            c->traits |= TR_STRONG | TR_TOUGH | TR_BRAVE;
            c->hp = (uint16_t)max_hp(c);
            c->hurt = 6;
        }
        /* roots take hold of a rift and draw it together */
        for (int i = 0; i < FW_MAX_RIFTS; i++)
            if (w->pan.rift[i].alive && dist2(w->pan.rift[i].x, w->pan.rift[i].y, x, y) <= 9) rift_push(w, i, god, 130);
        witness(w, god, P_FOREST, x, y, 6);
        break;
    case D_KAZMAR:
        for (int i = 0; i < w->ncr; i++) {
            FwCreature *c = &w->cr[i];
            if (!FW_IS_PERSON(c->kind) || c->x < 0 || dist2(c->x, c->y, x, y) > 8 || !c->village ||
                w->vil[c->village - 1].patron != god + 1)
                continue;
            if (FW_WEAPON_MAT(c->weapon) < MAT_STEEL || !c->weapon)
                c->weapon = FW_WEAPON(c->id % 2 ? WP_SWORD : WP_HAMMER, MAT_STEEL);
            if (c->armor < MAT_STEEL + 1) c->armor = MAT_STEEL + 1;
            c->traits |= TR_BRAVE;
        }
        {
            FwCreature *c = spawn(w, K_GOLEM, x, y);
            if (c) c->hurt = 250, c->traits |= TR_BLESSED;   /* awake: it fights what comes, and spares people */
        }
        fx(w, FX_BOOM, x, y, 2, 0, 0);
        witness(w, god, P_BLESS, x, y, 6);
        break;
    case D_OMBRINE:
        n = around(w, x, y, 9, god, 1, hit, 24);
        for (int k = 0; k < n; k++)
            if (FW_IS_MONSTER(w->cr[hit[k]].kind)) {
                w->cr[hit[k]].traits |= TR_MAD;
                fx(w, FX_DREAD, w->cr[hit[k]].x, w->cr[hit[k]].y, 1, god, 0);
            }
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            FwVillage *V = &w->vil[v];
            if (V->alive && dist2(V->cx, V->cy, x, y) <= 12) {
                if (V->patron && !fw_pact(w, V->patron - 1, god)) {
                    V->faith = (uint8_t)clampi(V->faith - 25, 0, 100);
                    V->unrest = (uint8_t)clampi(V->unrest + 20, 0, 100);
                }
                w->god[god].dread += 15;
            }
        }
        fx(w, FX_DREAD, x, y, 9, god, 0);
        break;
    case D_SOLENNE:
        daybreak(w, god, x, y);
        break;
    case D_PIM:
        dice(w, god, x, y);
        break;
    }
    if (d != D_SOLENNE && d != D_VORR && d != D_YSOLDE) sign_rift(w, god, d, x, y);
    pan_event_cast(w, god, P_BLESS, x, y);
    pan_cast(w, god, P_BLESS, x, y, 4, 0);
}

/* the thunderheads in the sky, and the gifts that need no asking */
static void gifts_step(FwWorld *w)
{
    for (int g = 0; g < FW_MAX_GODS; g++) {
        FwPanGod *P = &w->pan.god[g];
        if (P->storm_until > w->tick && w->tick % 10 == 0) {
            int hit[6], n = around(w, P->storm_x, P->storm_y, 9, g, 1, hit, 6);
            if (n) {
                FwCreature *c = &w->cr[hit[(int)(fw_rand(w, (uint32_t)g, 0, 0x99) % (uint32_t)n)]];
                fx(w, FX_BOLT, c->x, c->y, 2, 0, 0);
                hurt(w, c, 80);
            }
            if (w->tick % 80 == 0) witness(w, g, P_RAIN, P->storm_x, P->storm_y, 8);      /* they look up for as long as it hangs there */
            if (w->tick % 40 == 0) fx(w, FX_SMOKE, P->storm_x, P->storm_y, 5, 0, 0);
            /* a rift under the cloud is struck again and again, until it gives */
            for (int i = 0; i < FW_MAX_RIFTS; i++)
                if (w->pan.rift[i].alive && dist2(w->pan.rift[i].x, w->pan.rift[i].y, P->storm_x, P->storm_y) <= 9) {
                    rift_push(w, i, g, 5);
                    if (w->tick % 30 == 0) fx(w, FX_BOLT, w->pan.rift[i].x, w->pan.rift[i].y, 1, 0, 0);
                }
        }
    }
    if (w->tick % 50)
        return;
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        FwVillage *V = &w->vil[v];
        int g = V->patron - 1;
        uint32_t r;
        if (!V->alive || g < 0 || !w->pan.god[g].deity)
            continue;
        r = fw_rand(w, (uint32_t)v, 1, 0x9a);
        if (is_a(w, g, D_MAREN) && V->res[RES_FOOD] < 300)
            for (int k = 0; k < 16; k++) {
                int x = V->cx + ((int)((r >> k) % 17) - 8), y = V->cy + ((int)((r >> (k / 2)) % 17) - 8);
                if (fw_in(w, x, y) && (is_water(fw_ctile(w, x, y)->terrain) || (fw_ctile(w, x, y)->flags & TF_RIVER))) {
                    V->res[RES_FOOD] += 4 + V->pop / 8;
                    break;
                }
            }
        if (is_a(w, g, D_VORR)) {
            int hit[1];
            if (around(w, V->cx, V->cy, 12, g, 1, hit, 1)) {
                fx(w, FX_BOLT, w->cr[hit[0]].x, w->cr[hit[0]].y, 1, 0, 0);
                hurt(w, &w->cr[hit[0]], 60);
                w->god[g].grace += 2;
            }
            if (V->res[RES_FOOD] < 300) V->res[RES_FOOD] += 3 + V->pop / 10;
        }
        if (is_a(w, g, D_BRANNOC)) {
            V->res[RES_STONE] += 2;
            for (int k = 0; k < 12; k++) {
                uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k);
                int x = V->cx + (int)(q % 17) - 8, y = V->cy + (int)((q >> 8) % 17) - 8;
                if (fw_in(w, x, y) && FW_IS_RUBBLE(fw_ctile(w, x, y)->building) && fw_ctile(w, x, y)->village == v + 1) {
                    fw_tile(w, x, y)->building = BL_NONE;
                    if (site_free(w, x, y, BL_HOUSE)) raise_building(w, x, y, BL_HOUSE);      /* or the rubble is only cleared */
                    fx(w, FX_BUILD, x, y, 1, 0, 0);
                    break;
                }
            }
        }
        if (is_a(w, g, D_YSOLDE)) {
            int trees = 0;
            for (int k = 0; k < 10; k++) {
                uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k + 40);
                int x = V->cx + (int)(q % 21) - 10, y = V->cy + (int)((q >> 8) % 21) - 10;
                if (!fw_in(w, x, y)) continue;
                if (fw_ctile(w, x, y)->terrain == T_ASH) fw_tile(w, x, y)->terrain = T_GRASS;
                trees += fw_ctile(w, x, y)->terrain == T_FOREST;
            }
            if (trees >= 2) {
                w->god[g].grace += trees >= 4 ? 3 : 2;
                if (V->res[RES_FOOD] < 300) V->res[RES_FOOD] += 3 + V->pop / 10;
            }
        }
        if (is_a(w, g, D_OMBRINE) && fw_is_night(w)) w->god[g].grace += 3;       /* whispered prayers */
        if (is_a(w, g, D_KAZMAR)) {
            if (V->res[RES_WEAPONS] < 40) V->res[RES_WEAPONS]++;
            if (V->res[RES_ARMOR] < 30 && r % 2) V->res[RES_ARMOR]++;
        }
        if (is_a(w, g, D_PIM) && r % 60 == 0) {
            switch ((r >> 8) % 3) {
            case 0: V->res[RES_GOLD] += 80; break;
            case 1: V->res[RES_FOOD] += 120; break;
            default:
                for (int i = 0; i < w->ncr; i++)
                    if (w->cr[i].village == v + 1 && FW_IS_PERSON(w->cr[i].kind) && w->cr[i].level < 6) {
                        w->cr[i].level = 6;
                        w->cr[i].flags |= CF_HERO;
                        w->cr[i].traits |= TR_LUCKY;
                        chronicle(w, EV_LEGEND, 0, 0, w->cr[i].kills, w->cr[i].x, w->cr[i].y, w->cr[i].id);
                        break;
                    }
            }
            fx(w, FX_MAGIC, V->cx, V->cy, 3, 0, 0);
        }
        if (relic(w, g, RL_CROWN) && V->faith < 60) V->faith++;
    }
    /* fire does not take the forge god's houses */
    for (int y = 0; y < w->h; y++)
        for (int x = 0; x < w->w; x++) {
            FwTile *t = fw_tile(w, x, y);
            if (t->fire && t->village && t->building && is_a(w, w->vil[t->village - 1].patron - 1, D_KAZMAR)) t->fire = 0;
        }
    if (DAY_TICK(w) == 1150)
        for (int i = 0; i < w->ncr; i++) {
            FwCreature *c = &w->cr[i];
            int g = c->village && FW_IS_PERSON(c->kind) ? w->vil[c->village - 1].patron - 1 : -1;
            if (g < 0 || !is_a(w, g, D_SOLENNE))
                continue;
            if (c->strain) {
                cure(w, c, 1);
                if (w->mode != FW_TRIAL) count(w, g, CN_HEALED, 1);      /* a trial asks for the player's own hand */
            }
            c->hp = (uint16_t)max_hp(c);
        }
}

/* ------------------------------------------------------------ great works */

const char *const fw_wonder_why[5] = { "", "Not enough Grace, nor Dread", "A great work needs a town of your own with twenty people, or eight Ogres",
                                       "One is under way, or stands here already", "This town has no room for it" };

const char *fw_wonder_name(int deity)
{
    static const char *const n[D_COUNT] = { "Great Work", "Lighthouse of the Tide", "Spire of Storms", "Hall Under the Hill", "Garden of the Hunt",
                                            "Undying Forge", "Veiled Tower", "Gate of the Morning", "House of Chance", "Pillar of the Pantheon" };
    return n[deity >= 0 && deity < D_COUNT ? deity : 0];
}

int fw_wonder_cost(const FwWorld *w, int god)
{
    int c = 240 << (w->pan.god[god].wonders > 5 ? 5 : w->pan.god[god].wonders);
    if (is_a(w, god, D_BRANNOC)) c = c * 3 / 5;            /* he knows how it is done */
    return LIMITED(w) ? c : 0;
}

static int wonder_town(const FwWorld *w, int x, int y)
{
    int best = -1, bd = 12;
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (w->vil[v].alive && dist2(w->vil[v].cx, w->vil[v].cy, x, y) < bd) bd = dist2(w->vil[v].cx, w->vil[v].cy, x, y), best = v;
    return best;
}

int fw_may_wonder(const FwWorld *w, int god, int x, int y)
{
    int v = wonder_town(w, x, y);
    if (w->pan.god[god].building)
        return 3;
    if (v < 0 || w->vil[v].patron != god + 1 || w->vil[v].pop < (w->vil[v].race == K_OGRE ? 8 : 20))
        return 2;
    if (has_building(&w->vil[v], BL_WONDER) || has_building(&w->vil[v], BL_SCAFFOLD))
        return 3;
    return w->god[god].grace < fw_wonder_cost(w, god) && w->god[god].dread < fw_wonder_cost(w, god) ? 1 : 0;
}

static void wonder_begin(FwWorld *w, int god, int x, int y)
{
    FwPanGod *P = &w->pan.god[god];
    int v = wonder_town(w, x, y), bx, by;
    uint32_t r = fw_rand(w, (uint32_t)v, (uint32_t)god, 0x30d);
    if (fw_may_wonder(w, god, x, y) || (!site(w, v, r, BL_WONDER, NULL, &bx, &by) && !make_room(w, v, r, BL_WONDER, &bx, &by)))
        return;
    /* a work of fear, where there is not the Grace for it */
    if (w->god[god].grace >= fw_wonder_cost(w, god)) w->god[god].grace -= fw_wonder_cost(w, god);
    else w->god[god].dread -= fw_wonder_cost(w, god);
    raise_building(w, bx, by, BL_SCAFFOLD);
    P->building = 1;
    P->wonder_x = (int16_t)bx, P->wonder_y = (int16_t)by;
    P->wonder_done = w->tick + (is_a(w, god, D_BRANNOC) ? FW_WONDER_TIME * 2 / 3 : FW_WONDER_TIME);
    chronicle(w, EV_WONDER, god, v + 1, 0, bx, by, 0);
    fx(w, FX_BUILD, bx, by, 4, 0, 0);
}

static void wonders_step(FwWorld *w)
{
    for (int g = 0; g < FW_MAX_GODS; g++) {
        FwPanGod *P = &w->pan.god[g];
        FwTile *t;
        int v;
        if (!P->building || !P->joined)
            continue;
        t = fw_tile(w, P->wonder_x, P->wonder_y);
        v = t->village;
        if (t->building != BL_SCAFFOLD || !v || w->vil[v - 1].patron != g + 1) {
            /* burnt, struck down, or the town has turned away */
            if (t->building == BL_SCAFFOLD) t->building = BL_RUIN;
            P->building = 0;
            w->god[g].grace += fw_wonder_cost(w, g) / 4;
            chronicle(w, EV_WONDER, g, v, 2, P->wonder_x, P->wonder_y, 0);
            continue;
        }
        if (w->tick < P->wonder_done)
            continue;
        t->building = BL_WONDER;
        P->building = 0;
        P->wonders++;
        glory(w, g, 20 + 5 * P->wonders);
        w->vil[v - 1].faith = 100;
        w->vil[v - 1].loyalty = 100;
        chronicle(w, EV_WONDER, g, v, 1, P->wonder_x, P->wonder_y, 0);
        fx(w, FX_FAITH, P->wonder_x, P->wonder_y, 6, g, 0);
    }
    /* what stands gives glory each day to the god whose town it is in */
    if (w->tick % 1200 == 1199)
        for (int v = 0; v < FW_MAX_VILLAGES; v++)
            if (w->vil[v].alive && w->vil[v].patron && has_building(&w->vil[v], BL_WONDER)) glory(w, w->vil[v].patron - 1, 6);
}

/* ---------------------------------------------------- a power was used */

void pan_cast(FwWorld *w, int god, int power, int x, int y, int r, int hostile)
{
    int mood = hostile ? 2 : power_mood(power);
    const FwPanGod *P = &w->pan.god[god];
    if (mood == 2) {
        count(w, god, CN_WRATH, 1);
        if (w->pan.wrath < 2000) w->pan.wrath += power == P_SUNFALL || power == P_VOLCANO ? 60 : 6;
        for (int i = 0; i < FW_MAX_WARDS; i++) {
            FwWard *W = &w->pan.ward[i];
            if (!W->alive || fw_pact(w, W->god, god) || dist2(W->x, W->y, x, y) > r + 1)
                continue;
            if (W->hp <= 140) ward_lost(w, i, god + 1);
            else W->hp = (uint16_t)(W->hp - 140);
        }
    }
    for (int i = 0; i < FW_MAX_RIFTS; i++) {
        FwRift *R = &w->pan.rift[i];
        int n = 10;
        if (!R->alive || dist2(R->x, R->y, x, y) > 4 + r || power == P_MAGNET || power == P_INSPECT ||
            (R->last[god] && w->tick - R->last[god] < 8))
            continue;
        R->last[god] = w->tick + !w->tick;
        if (P->deity && fw_deities[P->deity].family == fw_family_of(power)) n += 5;
        if (P->deity == D_SOLENNE) n += 3;
        fx(w, FX_MAGIC, R->x, R->y, 2, 0, 0);
        rift_push(w, i, god, n);
    }
}

/* the event of the day: every god's hand counts, twice in a second and no more */
void pan_event_cast(FwWorld *w, int god, int power, int x, int y)
{
    int mood = power_mood(power);
    if (w->pan.event.kind && w->tick >= w->pan.event.starts && w->tick < w->pan.event.ends) {
        FwWorldEvent *E = &w->pan.event;
        int here = dist2(E->x, E->y, x, y) <= 10, add = 0;
        switch (E->kind) {
        case WE_STAR: add = here ? 8 : 0; break;
        case WE_ORACLE: add = here && mood == 1 ? 8 : 0; break;
        case WE_LEVIATHAN: {
            const FwCreature *b = fw_find(w, E->beast);
            add = b && dist2(b->x, b->y, x, y) <= 8 && mood == 2 ? 10 : 0;
            break;
        }
        }
        if (!add || (w->pan.handled[god] && w->tick - w->pan.handled[god] < 20)) return;
        w->pan.handled[god] = w->tick + !w->tick;
        if (w->mode == FW_ASCENSION && w->pan.length && w->tick - w->pan.start > w->pan.length / 2) {
            /* between two, in the second half: the star falls where it is needed */
            int order[8];
            if (fw_standings(w, order) == 2 && order[1] == god) add *= 2;
        }
        E->favour[god] = (uint16_t)clampi(E->favour[god] + add, 0, 60000);
    }
}

/* ---------------------------------------------------------------- tasks */

static uint32_t task_count(const FwWorld *w, int g, int kind)
{
    const uint32_t *c = w->pan.god[g].count;
    switch (kind) {
    case TK_ANSWER: return c[CN_ANSWERS];
    case TK_KIND: return c[CN_KIND];
    case TK_CONVERT: return c[CN_CONVERTS];
    case TK_SEAL: return c[CN_SEALS];
    case TK_SLAY: return c[CN_SLAIN];
    case TK_WARD: return c[CN_WARDS];
    case TK_COMBO: return c[CN_COMBOS];
    case TK_CURE: return c[CN_HEALED];
    case TK_FEAR: return c[CN_WRATH];
    case TK_EVOLVE: {
        uint32_t n = 0;
        for (int f = 0; f < FAM_COUNT; f++) n += w->god[g].tier[f];
        return n;
    }
    }
    return 0;
}

int fw_task_have(const FwWorld *w, int g, const FwTask *t)
{
    int n = 0;
    switch (t->kind) {
    case TK_FOLLOW: return (int)w->god[g].followers;
    case TK_TEMPLE:
        for (int v = 0; v < FW_MAX_VILLAGES; v++)
            n += w->vil[v].alive && w->vil[v].patron == g + 1 && w->vil[v].temple >= BL_TEMPLE;
        return n;
    case TK_COURT: return t->town && w->vil[t->town - 1].alive && w->vil[t->town - 1].patron == g + 1;
    case TK_RESCUE: return t->from == 0;
    case TK_HERO: return w->god[g].prophet != 0;
    }
    return (int)(task_count(w, g, t->kind) - t->from);
}

void fw_task_text(const FwWorld *w, const FwTask *t, char *out, int cap)
{
    const char *town = t->town && t->town <= FW_MAX_VILLAGES ? w->vil[t->town - 1].name : "a town";
    const char *s = t->need == 1 ? "" : "s";
    switch (t->kind) {
    case TK_ANSWER: snprintf(out, (size_t)cap, "Answer %d prayer%s", t->need, s); break;
    case TK_KIND: snprintf(out, (size_t)cap, "Be seen being kind, %d times", t->need); break;
    case TK_CONVERT: snprintf(out, (size_t)cap, "Win over %d town%s", t->need, s); break;
    case TK_SEAL: snprintf(out, (size_t)cap, "Seal %d rift%s", t->need, s); break;
    case TK_SLAY: snprintf(out, (size_t)cap, "See %d monster%s slain in your towns or at your rifts", t->need, s); break;
    case TK_WARD: snprintf(out, (size_t)cap, "Raise %d ward%s", t->need, s); break;
    case TK_COMBO: snprintf(out, (size_t)cap, t->need == 1 ? "Set wards so that they combine" : "Set wards so that they combine, %d times", t->need); break;
    case TK_FOLLOW: snprintf(out, (size_t)cap, "Hold the faith of %d town%s", t->need, s); break;
    case TK_TEMPLE: snprintf(out, (size_t)cap, "See %d temple%s raised to you", t->need, s); break;
    case TK_CURE: snprintf(out, (size_t)cap, "Cure %d of the sick", t->need); break;
    case TK_RESCUE: snprintf(out, (size_t)cap, "Answer the prayer of %s", town); break;
    case TK_COURT: snprintf(out, (size_t)cap, "Win the hearts of %s", town); break;
    case TK_HERO: snprintf(out, (size_t)cap, "Anoint a prophet"); break;
    case TK_EVOLVE: snprintf(out, (size_t)cap, t->need == 1 ? "Evolve one of your powers" : "Evolve %d of your powers", t->need); break;
    case TK_FEAR: snprintf(out, (size_t)cap, "Show your wrath, %d time%s", t->need, s); break;
    default: snprintf(out, (size_t)cap, " ");
    }
}

/* the next task for a god: one that fits the world as it is */
static void deal(FwWorld *w, int g, int slot)
{
    FwPanGod *P = &w->pan.god[g];
    FwTask *t = &P->task[slot];
    int pray = 0, court = 0, sick = 0, level = clampi((int)((w->tick - w->pan.start) / 4800), 0, 4);
    uint32_t r0 = fw_rand(w, (uint32_t)g, (uint32_t)slot, 0x9b);
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        const FwVillage *V = &w->vil[v];
        if (!V->alive)
            continue;
        if (V->prayer && V->prayer_left > 200 && !pray) pray = v + 1;
        if (V->patron != g + 1 && !(V->patron && fw_pact(w, V->patron - 1, g)) && V->pop >= 4 &&
            (!court || (uint32_t)fw_mix(r0 + (uint32_t)v) % 3 == 0)) court = v + 1;
    }
    for (int i = 0; i < w->ncr; i++) sick += w->cr[i].kind && w->cr[i].strain;
    for (int k = 0; k < 24; k++) {
        uint32_t r = (uint32_t)fw_mix(r0 + (uint32_t)k * 131);
        int kind = 1 + (int)(r % (TK_COUNT - 1)), need = 1, pay = 10, town = 0, dup = 0, mode_ok = 1;
        for (int j = 0; j < FW_TASKS; j++) dup |= P->task[j].kind == kind;
        switch (kind) {
        case TK_ANSWER: need = 2 + level; pay = 12 + 3 * level; break;
        case TK_KIND: need = 6 + 3 * level; pay = 10 + 2 * level; break;
        case TK_CONVERT: need = 1 + level / 2; pay = 15 + 8 * (level / 2); mode_ok = court != 0; break;
        case TK_SEAL: need = 1 + level / 3; pay = 20 * need; mode_ok = w->pan.rifts != RS_OFF || w->mode == FW_NIGHT; break;
        case TK_SLAY: need = 3 + 3 * level; pay = 12 + 5 * level;
            mode_ok = w->pan.rifts != RS_OFF || w->mode == FW_NIGHT || fw_law(w, LAW_MONSTERS); break;
        case TK_WARD: need = 2 + level / 2; pay = 10 + 2 * level; break;
        case TK_COMBO: need = 1 + level / 2; pay = 14 + 4 * level; break;
        case TK_FOLLOW: need = (int)w->god[g].followers + 1 + level / 2; pay = 18 + 4 * level; mode_ok = court != 0; break;
        case TK_TEMPLE: need = fw_task_have(w, g, &(FwTask){ .kind = TK_TEMPLE }) + 1; pay = 20 + 5 * level; mode_ok = w->god[g].followers > 0; break;
        case TK_CURE: need = 5 + 3 * level; pay = 14 + 3 * level; mode_ok = sick > need * 2; break;
        case TK_RESCUE: town = pray; pay = 12; mode_ok = pray != 0; break;
        case TK_COURT: town = court; pay = 16 + 3 * level; mode_ok = court != 0; break;
        case TK_HERO: pay = 8; mode_ok = !w->god[g].prophet && w->god[g].followers > 0; break;
        case TK_EVOLVE: pay = 15 + 5 * level; mode_ok = !(w->almighty && w->mode == FW_SANDBOX); break;
        case TK_FEAR: need = 4 + 2 * level; pay = 10 + 2 * level;
            mode_ok = P->deity != D_SOLENNE && P->deity != D_MAREN && P->deity != D_BRANNOC; break;
        }
        if (dup || !mode_ok)
            continue;
        memset(t, 0, sizeof *t);
        t->kind = (uint8_t)kind;
        t->need = (uint8_t)clampi(need, 1, 250);
        t->town = (uint16_t)town;
        t->glory = (uint16_t)pay;
        t->from = kind == TK_RESCUE ? 1 : task_count(w, g, kind);
        t->until = w->tick + (kind == TK_RESCUE ? 420 : 4800);
        return;
    }
}

static void tasks_step(FwWorld *w)
{
    for (int g = 0; g < FW_MAX_GODS; g++) {
        FwPanGod *P = &w->pan.god[g];
        if (!P->joined || !P->deity || w->pan.over || (w->mode == FW_TRIAL && !rivalry(w)))
            continue;
        for (int k = 0; k < FW_TASKS; k++) {
            FwTask *t = &P->task[k];
            if (!t->kind) {
                if (w->tick >= P->next_task) {
                    deal(w, g, k);
                    P->next_task = w->tick + 150;
                }
                continue;
            }
            if (fw_task_have(w, g, t) >= t->need) {
                glory(w, g, t->glory);
                w->god[g].grace += t->glory;
                count(w, g, CN_TASKS, 1);
                chronicle(w, EV_TASK, g, t->kind, t->glory, 0, 0, 0);
                t->kind = TK_NONE;
                P->next_task = w->tick + 100;
            } else if (w->tick >= t->until || (t->town && !w->vil[t->town - 1].alive)) {
                t->kind = TK_NONE;
                P->next_task = w->tick + 100;
            }
        }
    }
}

/* -------------------------------------------------- events of the world */

static void event_begin(FwWorld *w)
{
    FwWorldEvent *E = &w->pan.event;
    uint32_t r = fw_rand(w, 0, 0, 0x9c);
    int kind = 1 + (int)(r % (WE_COUNT - 1)), v = -1, n = 0;
    for (int i = 0; i < FW_MAX_VILLAGES; i++)
        if (w->vil[i].alive && fw_rand(w, (uint32_t)i, 0, 0x9d) % (uint32_t)++n == 0) v = i;
    w->pan.next_event = w->tick + 2400 + (r >> 8) % 2400;
    if (n < 2)
        return;
    if (kind == WE_ECLIPSE && w->pan.rifts == RS_OFF && w->mode != FW_NIGHT) kind = WE_FESTIVAL;
    memset(E, 0, sizeof *E);
    E->kind = (uint8_t)kind;
    E->starts = w->tick;
    E->ends = w->tick + 700;
    E->x = w->vil[v].cx;
    E->y = w->vil[v].cy;
    switch (kind) {
    case WE_STAR:
        for (int k = 0; k < 40; k++) {
            uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k);
            int x = E->x + (int)(q % 61) - 30, y = E->y + (int)((q >> 8) % 61) - 30;
            if (fw_in(w, x, y) && fw_walkable(w, x, y, K_FOLK) && !kingdoms_land(w, x, y, 12)) {
                E->x = (int16_t)x;
                E->y = (int16_t)y;
                break;
            }
        }
        for (int dy = -2; dy <= 2; dy++)
            for (int dx = -2; dx <= 2; dx++)
                if (fw_in(w, E->x + dx, E->y + dy) && !is_water(fw_ctile(w, E->x + dx, E->y + dy)->terrain) &&
                    !fw_ctile(w, E->x + dx, E->y + dy)->building)
                    fw_tile(w, E->x + dx, E->y + dy)->flags |= TF_STAR | TF_CRATER;
        fx(w, FX_BOOM, E->x, E->y, 5, 0, 0);
        break;
    case WE_LEVIATHAN: {
        FwCreature *b = NULL;
        for (int k = 0; k < 400 && !b; k++) {
            uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k);
            int x = (int)(q % (uint32_t)w->w), y = (int)((q >> 14) % (uint32_t)w->h);
            if (fw_ctile(w, x, y)->terrain == T_DEEP && (b = spawn(w, K_SERPENT, x, y)) != NULL) {
                b->level = 12;
                b->traits |= TR_GIANT | TR_TOUGH;
                b->hp = 1400;
                E->beast = b->id;
                E->x = (int16_t)x;
                E->y = (int16_t)y;
            }
        }
        E->ends = w->tick + 1500;
        if (!b) {
            E->kind = WE_FESTIVAL;
            E->ends = w->tick + 700;
        }
        break;
    }
    case WE_ECLIPSE:
        E->ends = w->tick + 600;
        if (w->tick < w->pan.held_until) break;             /* the Holding holds */
        rift_open(w, w->tick, clampi(rift_strength(w), 1, 6), -1, -1);
        rift_open(w, w->tick + 1, clampi(rift_strength(w) - 1, 1, 6), -1, -1);
        break;
    }
    chronicle(w, EV_WORLD, E->kind, v + 1, 0, E->x, E->y, 0);
    fx(w, FX_ERA, E->x, E->y, 20, 0, 0);
}

static void event_step(FwWorld *w)
{
    FwWorldEvent *E = &w->pan.event;
    int best = -1, second = -1;
    if (!E->kind) {
        if (w->pan.next_event && w->tick >= w->pan.next_event && !w->pan.over && (w->mode != FW_TRIAL || rivalry(w)))
            event_begin(w);
        else if (!w->pan.next_event)
            w->pan.next_event = w->tick + 1800;
        return;
    }
    if (E->kind == WE_ORACLE && w->tick % 20 == 0) {
        /* the oracle walks from town to town */
        int to = -1, bd = 1 << 30;
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            int d = dist2(w->vil[v].cx, w->vil[v].cy, E->x, E->y) + (int)(fw_mix(E->starts / 7 + (uint64_t)v + (w->tick - E->starts) / 240) % 60);
            if (w->vil[v].alive && d < bd) bd = d, to = v;
        }
        if (to >= 0) {
            E->x = (int16_t)(E->x + sgn(w->vil[to].cx - E->x));
            E->y = (int16_t)(E->y + sgn(w->vil[to].cy - E->y));
        }
    }
    if (E->kind == WE_LEVIATHAN) {
        const FwCreature *b = fw_find(w, E->beast);
        if (b) E->x = b->x, E->y = b->y;
    }
    if (w->tick < E->ends)
        return;
    for (int g = 0; g < FW_MAX_GODS; g++)
        if (E->favour[g] && (best < 0 || E->favour[g] > E->favour[best])) second = best, best = g;
        else if (E->favour[g] && (second < 0 || E->favour[g] > E->favour[second])) second = g;
    if (best >= 0) {
        glory(w, best, 25);
        w->god[best].grace += 60;
        count(w, best, CN_EVENTS, 1);
        chronicle(w, EV_WORLD_WON, best, E->kind, 0, E->x, E->y, 0);
        fx(w, FX_FAITH, E->x, E->y, 6, best, 0);
        if (E->kind == WE_STAR) w->god[best].mastery[FAM_SKY] += 20;
    }
    if (second >= 0) glory(w, second, 10);
    memset(E, 0, sizeof *E);
}

/* ----------------------------------------------------------- the commands */

static int beside_start(const FwWorld *w, int x, int y)
{
    int n = 0;
    if (!fw_in(w, x, y) || fw_ctile(w, x, y)->terrain != T_GRASS || fw_ctile(w, x, y)->village)
        return 0;
    for (int dy = -6; dy <= 6; dy++)
        for (int dx = -6; dx <= 6; dx++)
            if (fw_in(w, x + dx, y + dy)) {
                int t = fw_ctile(w, x + dx, y + dy)->terrain;
                n += t == T_GRASS || t == T_FOREST;
            }
    return n;
}

/* a town of a people, in good land as far as can be from the others */
static int settle(FwWorld *w, uint32_t salt, int race, int god, int people)
{
    int bx = -1, by = -1, bs = 0, clan, v = 0;
    /* first where towns would settle of themselves; on a crowded island
       closer, but never nowhere: a god has a people to begin with */
    for (int tight = 0, most = god < 0 ? 1 : people > 10 ? 4 : 3; tight < most && bx < 0; tight++)
    for (int k = 0; k < 3000; k++) {
        uint32_t r = (uint32_t)fw_mix(w->seed ^ ((uint64_t)salt << 32) ^ (uint64_t)k ^ 0x5e771e);
        int x = (int)(r % (uint32_t)w->w), y = (int)((r >> 14) % (uint32_t)w->h), s = beside_start(w, x, y), near = 60;
        if (k > 700 && bx >= 0)
            break;
        if (s < (race == K_MER ? 50 : 90) - tight * 14)
            continue;
        for (int i = 0; i < FW_MAX_VILLAGES; i++)
            if (w->vil[i].alive) {
                int d = iabs(w->vil[i].cx - x) + iabs(w->vil[i].cy - y);
                if (d < settle_gap(race, &w->vil[i]) * (4 - tight) / 4 || d < 14) near = 0;
                if (dist2(w->vil[i].cx, w->vil[i].cy, x, y) < near) near = dist2(w->vil[i].cx, w->vil[i].cy, x, y);
            }
        if (near < 10)
            continue;
        s += near * 4;
        /* and of the kind they like: some will have nothing else */
        {
            int like = 0;
            for (int d = 0; d < 9; d++) like += home_land(w, x + (d % 3 - 1) * 2, y + (d / 3 - 1) * 2, race);
            if (race == K_MER && tight < 3 && !home_land(w, x, y, race)) continue;
            s += like * 12;
        }
        if (s > bs) bs = s, bx = x, by = y;
    }
    if (bx < 0)
        return 0;
    clan = new_clan(w, race, 0);
    for (int i = 0; i < people; i++) {
        FwCreature *c = spawn(w, race, bx + i % 5 - 2, by + i / 5 - 1);
        if (!c)
            break;
        c->age = (uint16_t)(18 + i % 9);
        c->carry_kind = (uint8_t)(god + 1);
        c->hp = (uint16_t)max_hp(c);
        if (clan) {
            c->clan = (uint16_t)clan;
            w->clan[clan - 1].members++;
            if (!w->clan[clan - 1].founder) w->clan[clan - 1].founder = c->id;
        }
        if (i == 0) {
            c->x = c->tx = (int16_t)bx;
            c->y = c->ty = (int16_t)by;
        }
    }
    if (w->ncr >= people) v = found_village_here(w, &w->cr[w->ncr - people]);
    if (v) {
        w->vil[v - 1].res[RES_FOOD] = 150;
        w->vil[v - 1].res[RES_WOOD] = 60;
    }
    return v;
}

/* a god's second town */
static void second_town(FwWorld *w, int g)
{
    int d = w->pan.god[g].deity;
    if (LIMITED(w)) settle(w, 101 + (uint32_t)g * 2, fw_deities[d].people ? fw_deities[d].people : 1 + (int)(fw_mix(w->seed + (uint64_t)g) % 8), g, 10);
}

static void join(FwWorld *w, int g, int d)
{
    FwPanGod *P = &w->pan.god[g];
    int first = !P->joined;
    P->deity = (uint8_t)d;
    P->joined = 1;
    w->god[g].alive = 1;
    if (!first)
        return;
    P->next_task = w->tick + 100;
    w->god[g].grace += LIMITED(w) ? 90 : 0;
    if (LIMITED(w)) {
        int race = fw_deities[d].people ? fw_deities[d].people : 1 + (int)(fw_mix(w->seed + (uint64_t)g) % 8);
        settle(w, 100 + (uint32_t)g * 2, race, g, 14);
    }
    chronicle(w, EV_GOD, g, d, 0, 0, 0, 0);
}

static void break_pact(FwWorld *w, int a, int b)
{
    int was = w->pan.pact[a][b] == PT_PACT && w->pan.pact[b][a] == PT_PACT;
    w->pan.pact[a][b] = w->pan.pact[b][a] = PT_NONE;
    if (!was)
        return;
    count(w, a, CN_LIES, 1);
    chronicle(w, EV_GODS_BREAK, a, b, 0, 0, 0, 0);
    ward_neighbours(w);
    if (relic(w, a, RL_MASK))
        return;
    /* the peoples remember a broken word */
    if (w->pan.god[a].glory >= 5) glory(w, b, 5);          /* out of what the other loses */
    glory(w, a, -20);
    w->god[a].grace = w->god[a].grace * 3 / 4;
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (w->vil[v].alive && w->vil[v].patron == a + 1) w->vil[v].faith = (uint8_t)clampi(w->vil[v].faith - 10, 0, 100);
}

int pan_command(FwWorld *w, const FwCommand *c, int god)
{
    int o = c->x;
    FwPanGod *P = &w->pan.god[god];
    switch (c->op) {
    case C_GOD:
        if (c->power <= D_NONE || c->power >= D_COUNT || (c->power == D_ALL && LIMITED(w)) || (P->joined && LIMITED(w)))
            return 1;
        if (w->mode == FW_ASCENSION)         /* one of each */
            for (int g = 0; g < FW_MAX_GODS; g++)
                if (g != god && w->pan.god[g].joined && w->pan.god[g].deity == c->power)
                    return 1;
        join(w, god, c->power), second_town(w, god);
        return 1;
    case C_SIGN:
        sign(w, god, c->power, c->x, c->y);
        return 1;
    case C_WARD:
        ward_build(w, god, c->power, c->x, c->y);
        return 1;
    case C_WARD_UP: case C_WARD_SELL: {
        int i = fw_ward_at(w, c->x, c->y) - 1, cost;
        FwWard *W;
        if (i < 0 || w->pan.ward[i].god != god)
            return 1;
        W = &w->pan.ward[i];
        cost = ward_cost(w, god, W->kind) * W->level;
        if (c->op == C_WARD_SELL) {
            int had = popcount(W->combos);
            w->god[god].grace += cost / 2;
            if (LIMITED(w) && w->tick - W->built < 1200) {
                /* sold again at once: as if it had never stood */
                FwPanGod *G = &w->pan.god[god];
                if (G->count[CN_WARDS]) G->count[CN_WARDS]--;
                G->count[CN_COMBOS] -= G->count[CN_COMBOS] < (uint32_t)had ? G->count[CN_COMBOS] : (uint32_t)had;
                glory(w, god, -had);
            }
            W->alive = 0;
            fx(w, FX_DUST, W->x, W->y, 2, 0, 0);
            ward_neighbours(w);
        } else if (W->level < 3 && (w->god[god].grace >= cost || w->god[god].dread >= cost)) {
            if (w->god[god].grace >= cost) w->god[god].grace -= cost;
            else w->god[god].dread -= cost;
            W->level++;
            W->hp = (uint16_t)(fw_wards[W->kind].hp * W->level);
            fx(w, FX_BUILD, W->x, W->y, 3, 0, 0);
        }
        return 1;
    }
    case C_RIFTS:
        if (!LIMITED(w) && c->x >= 0 && c->x < RS_COUNT) w->pan.rifts = (uint8_t)c->x;
        return 1;
    case C_REMEMBER:
        remember(w, god, c->power, c->x, c->y);
        return 1;
    case C_CRACK:
        if (!LIMITED(w) && (c->x < 0 || (fw_in(w, c->x, c->y) && fw_walkable(w, c->x, c->y, K_FOLK))))
            rift_open(w, w->tick, c->power ? clampi(c->power, 1, 9) : rift_strength(w), c->x < 0 ? -1 : c->x, c->y);
        return 1;
    case C_WONDER:
        wonder_begin(w, god, c->x, c->y);
        return 1;
    case C_PACT:
        if (w->mode == FW_ASCENSION && o >= 0 && o < FW_MAX_GODS && o != god && w->pan.god[o].joined && !fw_pact(w, god, o)) {
            if (w->pan.pact[o][god]) {
                w->pan.pact[o][god] = w->pan.pact[god][o] = PT_PACT;
                chronicle(w, EV_GODS_PACT, god, o, 1, 0, 0, 0);
                ward_neighbours(w);
            } else if (!w->pan.pact[god][o]) {
                w->pan.pact[god][o] = PT_OFFERED;
                chronicle(w, EV_GODS_PACT, god, o, 0, 0, 0, 0);
            }
        }
        return 1;
    case C_BREAK:
        if (w->mode == FW_ASCENSION && o >= 0 && o < FW_MAX_GODS && o != god) break_pact(w, god, o);
        return 1;
    case C_GIFT:
        if (o >= 0 && o < FW_MAX_GODS && o != god && c->y > 0 && w->god[god].grace >= c->y && w->pan.god[o].joined) {
            w->god[god].grace -= c->y;
            w->god[o].grace += c->y;
            count(w, god, CN_GIFTS, c->y);
            chronicle(w, EV_GODS_GIFT, god, o, c->y, 0, 0, 0);
        }
        return 1;
    case C_AI:
        if (c->player == 0 && o >= 0 && o < FW_MAX_GODS && c->y >= 0 && c->y <= 3) {
            if (!w->pan.god[o].joined && c->power > D_NONE && c->power < D_ALL) join(w, o, c->power), second_town(w, o);
            w->pan.god[o].ai = (uint8_t)c->y;
        }
        return 1;
    }
    return 0;
}

/* ------------------------------------------- the gods the computer plays */

static void ai_do(FwWorld *w, int g, int op, int power, int x, int y, int brush)
{
    FwCommand c = { w->tick, (uint8_t)g, (uint8_t)power, (uint8_t)brush, (uint8_t)op, (int16_t)x, (int16_t)y, 0, 0 };
    apply_command(w, &c);
}

static int ai_ready(const FwWorld *w, int g, int power) { return !fw_power_ready(w, g, power); }

/* the enemy nearest a town, as an index, or -1 */
static int threat(const FwWorld *w, int g, int v, int r)
{
    int hit[1];
    return around(w, w->vil[v].cx, w->vil[v].cy, r, g, 1, hit, 1) ? hit[0] : -1;
}

static int ai_ward(FwWorld *w, int g, uint32_t r)
{
    int d = w->pan.god[g].deity, mine = 0, bs = -1, bx = 0, by = 0, bk = 0, town = -1, n = 0;
    for (int i = 0; i < FW_MAX_WARDS; i++) mine += w->pan.ward[i].alive && w->pan.ward[i].god == g;
    if (mine >= (int)w->god[g].followers * 2 + 1 || mine >= 24)
        return 0;
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (w->vil[v].alive && w->vil[v].patron == g + 1 && (uint32_t)fw_mix(r + (uint32_t)v) % (uint32_t)++n == 0) town = v;
    if (town < 0)
        return 0;
    for (int k = 0; k < 12; k++) {
        uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k * 77);
        int x = w->vil[town].cx + (int)(q % 13) - 6, y = w->vil[town].cy + (int)((q >> 8) % 13) - 6;
        int kind = (d == D_ALL ? (int)((q >> 16) % 8) : d - 1) * 3 + 1 + (int)((q >> 20) % 3), s = (int)((q >> 24) % 8);
        if (fw_may_ward(w, g, kind, x, y) != WW_OK)
            continue;
        if (fw_wards[kind].power) s += 10;
        for (int i = 0; i < FW_MAX_WARDS; i++) {
            const FwWard *W = &w->pan.ward[i];
            if (W->alive && W->god == g && dist2(W->x, W->y, x, y) <= FW_WARD_NEAR) {
                s += W->kind == kind ? -4 : 5;
                if (!fw_wards[kind].power && fw_wards[W->kind].power) s += 8;
            }
        }
        if (s > bs) bs = s, bx = x, by = y, bk = kind;
    }
    if (bs < 0)
        return 0;
    ai_do(w, g, C_WARD, bk, bx, by, 0);
    return 1;
}

static void ai_step(FwWorld *w, int g)
{
    static const uint8_t rest[4] = { 0, 110, 40, 18 };
    FwPanGod *P = &w->pan.god[g];
    FwGod *G = &w->god[g];
    uint32_t r = fw_rand(w, (uint32_t)g, 3, 0x9e);
    int lvl = P->ai, d = P->deity, own = 0, best = -1, order[8], nplay = fw_standings(w, order), lead = nplay ? order[0] : g;
    int home = -1, spare = 1;                /* spare: no rift will want the signature tonight */
    if (!lvl || !P->joined || w->pan.over || w->winner || w->tick < P->next_think)
        return;
    if (d == D_ALL) d = D_MAREN + (int)((r >> 24) % 8);        /* any of them, each time */
    P->next_think = w->tick + rest[lvl] + r % 12;
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (w->vil[v].alive && w->vil[v].patron == g + 1) {
            own++;
            if (home < 0 || w->vil[v].pop > w->vil[home].pop) home = v;
        }
    for (int i = 0; i < FW_MAX_RIFTS; i++) spare &= !w->pan.rift[i].alive;
    /* pacts: a god who trails both of them is a friend */
    if (w->mode == FW_ASCENSION && nplay > 2)
        for (int o = 0; o < FW_MAX_GODS; o++) {
            int both;
            if (o == g || !w->pan.god[o].joined)
                continue;
            both = lead != g && lead != o;
            if (w->pan.pact[o][g] == PT_OFFERED && !w->pan.pact[g][o] && (r >> 3) % 3 == 0) {
                ai_do(w, g, both || (r >> 9) % 4 == 0 ? C_PACT : C_BREAK, 0, o, 0, 0);
                return;
            }
            if (both && !w->pan.pact[g][o] && lvl >= 2 && (r >> 12) % 60 == (uint32_t)o) {
                ai_do(w, g, C_PACT, 0, o, 0, 0);
                return;
            }
            if (fw_pact(w, g, o) && G->grace > 400 && w->god[o].grace < 200 && d != D_PIM && d != D_OMBRINE && (r >> 14) % 10 == 0) {
                ai_do(w, g, C_GIFT, 0, o, 50, 0);
                return;
            }
            /* near the end a schemer remembers what a pact is for */
            if (fw_pact(w, g, o) && lead == o && fw_last_act(w) && (d == D_PIM || d == D_OMBRINE) && lvl >= 2 && (r >> 16) % 8 == 0) {
                ai_do(w, g, C_BREAK, 0, o, 0, 0);
                return;
            }
        }
    /* a town in danger */
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        int e;
        if (!w->vil[v].alive || w->vil[v].patron != g + 1 || (e = threat(w, g, v, 9)) < 0)
            continue;
        if (w->tick >= P->sign_ready && (d != D_PIM || (r & 1))) {
            const FwCreature *c = &w->cr[e];
            int at_home = d == D_BRANNOC || d == D_KAZMAR;
            ai_do(w, g, C_SIGN, d, at_home ? w->vil[v].cx : c->x, at_home ? w->vil[v].cy : c->y, 0);
            return;
        }
        if (lvl >= 2 && ai_ready(w, g, P_LIGHTNING) && !fw_ctile(w, w->cr[e].x, w->cr[e].y)->building) {
            ai_do(w, g, C_POWER, P_LIGHTNING, w->cr[e].x, w->cr[e].y, 0);
            return;
        }
        break;
    }
    /* rifts */
    if ((r >> 7) % 4 < (uint32_t)lvl)
        for (int i = 0; i < FW_MAX_RIFTS; i++)
            if (w->pan.rift[i].alive && (w->pan.rift[i].state == RA_OPEN || (r >> 21) % 40 == 0)) {
                if (w->tick >= P->sign_ready) ai_do(w, g, C_SIGN, d, w->pan.rift[i].x, w->pan.rift[i].y, 0);
                else ai_do(w, g, C_POWER, P_RAIN, w->pan.rift[i].x, w->pan.rift[i].y, 1);
                P->next_think = w->tick + 9 + (uint32_t)(3 - lvl) * 8;
                return;
            }
    /* the storm goes to those who pray for rain, or shows itself over a town
       that could be won; the wild grows where its people live */
    if (d == D_VORR && lvl >= 2 && w->tick >= P->sign_ready && (r >> 23) % 4 == 0) {
        int at = -1;
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            const FwVillage *V = &w->vil[v];
            if (!V->alive || (V->patron && V->patron != g + 1 && fw_pact(w, V->patron - 1, g))) continue;
            if (V->prayer == PR_RAIN || (at < 0 && V->patron != g + 1 && V->faith < 40 && home >= 0 && dist2(V->cx, V->cy, w->vil[home].cx, w->vil[home].cy) < 70)) at = v;
            if (V->prayer == PR_RAIN) break;
        }
        if (at >= 0) {
            ai_do(w, g, C_SIGN, d, w->vil[at].cx, w->vil[at].cy, 0);
            return;
        }
    }
    if (d == D_YSOLDE && lvl >= 2 && home >= 0 && w->tick >= P->sign_ready && (r >> 23) % 8 == 0 && spare) {
        int at = home;
        for (int k = 0; k < 12; k++) {
            int v = (int)((uint32_t)fw_mix(r + (uint32_t)k * 11) % FW_MAX_VILLAGES);
            if (w->vil[v].alive && w->vil[v].patron == g + 1) at = v;
        }
        ai_do(w, g, C_SIGN, d, w->vil[at].cx + 8, w->vil[at].cy + 6, 0);
        return;
    }
    /* a prayer: its own towns first, then anyone's it can win */
    for (int pass = 0; pass < (lvl > 1 ? 2 : 1); pass++) {
        best = -1;
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            const FwVillage *V = &w->vil[v];
            if (V->alive && V->prayer && (V->patron == g + 1) == !pass && !(pass && V->patron && fw_pact(w, V->patron - 1, g)) &&
                (best < 0 || V->pop > w->vil[best].pop)) best = v;
        }
        if (best >= 0 && (lvl > 1 || (r >> 5) % 2)) {
            const FwVillage *V = &w->vil[best];
            int p = V->prayer == PR_RAIN ? P_RAIN : V->prayer == PR_HEAL ? P_HEAL : V->prayer == PR_VICTORY ? P_BLESS : P_LIGHTNING;
            int x = V->cx, y = V->cy;
            if (p == P_LIGHTNING) {
                int e = threat(w, g, best, 10);
                if (e >= 0) x = w->cr[e].x, y = w->cr[e].y;
                else x = clampi(x + 5, 0, w->w - 1);
            }
            if (ai_ready(w, g, p)) {
                ai_do(w, g, C_POWER, p, x, y, p == P_LIGHTNING ? 0 : 2);
                return;
            }
        }
    }
    /* what the seals have given it: in need, or when it has too many */
    for (int k = 0, open = 0; k < RM_COUNT; k++) {
        if (!P->remember[k] || home < 0)
            continue;
        for (int i = 0; i < FW_MAX_RIFTS; i++) open += w->pan.rift[i].alive && w->pan.rift[i].state == RA_OPEN;
        if (((k == RM_GIANT || k == RM_HOLD || k == RM_DEAD) && open) || ((k == RM_ROAD || k == RM_WARM) && (r >> 9) % 16 == 0)) {
            ai_do(w, g, C_REMEMBER, k, w->vil[home].cx, w->vil[home].cy + 4, 0);
            return;
        }
    }
    /* a seal no one has tended: the faithful are called to it */
    if (lvl >= 2 && (r >> 10) % 24 == 0 && home >= 0 && G->beacon_until <= w->tick)
        for (int i = 0; i < FW_MAX_SEALS; i++)
            if (w->pan.seal[i].alive && !w->pan.seal[i].spent && dist2(w->pan.seal[i].x, w->pan.seal[i].y, w->vil[home].cx, w->vil[home].cy) < 50) {
                ai_do(w, g, C_POWER, P_BEACON, w->pan.seal[i].x, w->pan.seal[i].y, 0);
                return;
            }
    /* an event it can win */
    if (w->pan.event.kind == WE_STAR || w->pan.event.kind == WE_ORACLE) {
        if ((r >> 11) % 6 < (uint32_t)lvl) {
            ai_do(w, g, C_POWER, P_RAIN, w->pan.event.x, w->pan.event.y, 2);
            return;
        }
    } else if (w->pan.event.kind == WE_LEVIATHAN && lvl >= 2 && (r >> 11) % 3 == 0 && ai_ready(w, g, P_LIGHTNING)) {
        ai_do(w, g, C_POWER, P_LIGHTNING, w->pan.event.x, w->pan.event.y, 0);
        return;
    }
    /* growth: evolve what it uses, raise wards, name a prophet, found towns */
    for (int f = 0; f < FAM_COUNT; f++) {
        int t = G->tier[f] + 1, b = (int)((r >> 13) & 1);
        if (t <= 3 && fw_can_evolve(w, g, f, t, b) == EVO_OK && G->grace > fw_evolution_cost[t] + 60 && (r >> 15) % 3 == 0) {
            ai_do(w, g, C_EVOLVE, f, t, b, 0);
            return;
        }
    }
    if (!G->prophet && home >= 0 && (r >> 17) % 6 == 0) {
        ai_do(w, g, C_POWER, P_ANOINT, w->vil[home].cx, w->vil[home].cy, 0);
        return;
    }
    /* the ablest save for a great work before they set more wards */
    if (G->grace > 60 && (r >> 18) % 4 < 2 && !(lvl >= 3 && w->mode == FW_ASCENSION && own > 2 && !P->building && G->grace > fw_wonder_cost(w, g) / 2 && G->grace < fw_wonder_cost(w, g) + 80) && ai_ward(w, g, r))
        return;
    /* grace to spare goes into a great work, the abler gods sooner */
    if (home >= 0 && !P->building && G->grace > fw_wonder_cost(w, g) + (lvl >= 3 ? 80 : lvl == 2 ? 200 : 500) && (r >> 15) % 2 == 0) {
        int at = home;
        for (int k = 0; k < 24 && (!w->vil[at].alive || fw_may_wonder(w, g, w->vil[at].cx, w->vil[at].cy)); k++)
            at = (int)((uint32_t)fw_mix(r + (uint32_t)k * 7) % FW_MAX_VILLAGES);
        if (w->vil[at].alive && !fw_may_wonder(w, g, w->vil[at].cx, w->vil[at].cy)) {
            ai_do(w, g, C_WONDER, 0, w->vil[at].cx, w->vil[at].cy, 0);
            return;
        }
    }
    if (G->grace > 200 && lvl >= 2)
        for (int i = 0; i < FW_MAX_WARDS; i++) {
            const FwWard *W = &w->pan.ward[(i + (int)(r % FW_MAX_WARDS)) % FW_MAX_WARDS];
            if (W->alive && W->god == g && W->level < 3 && G->grace > fw_wards[W->kind].cost * W->level + 80) {
                ai_do(w, g, C_WARD_UP, 0, W->x, W->y, 0);
                return;
            }
        }
    if (own < 2) {
        int race = fw_deities[d].people ? fw_deities[d].people : K_FOLK, p = P_FOLK + race - K_FOLK;
        if (ai_ready(w, g, p))
            for (int k = 0; k < 40; k++) {
                uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k * 13);
                int x = (int)(q % (uint32_t)w->w), y = (int)((q >> 14) % (uint32_t)w->h);
                if (beside_start(w, x, y) > 100 && !kingdoms_land(w, x, y, 16)) {
                    ai_do(w, g, C_POWER, p, x, y, 2);
                    return;
                }
            }
    }
    /* wrath on the one who leads, from those with the temper for it */
    if (lvl >= 2 && lead != g && w->mode == FW_ASCENSION && !fw_pact(w, lead, g) && d != D_SOLENNE && d != D_MAREN &&
        w->pan.god[lead].glory > P->glory + 30 && (r >> 20) % 12 < (uint32_t)lvl) {
        static const uint8_t anger[D_COUNT] = { [D_VORR] = P_TORNADO, [D_BRANNOC] = P_EARTHQUAKE, [D_YSOLDE] = P_WOLF,
                                                [D_KAZMAR] = P_FIRE, [D_OMBRINE] = P_PLAGUE, [D_PIM] = P_METEOR };
        int n = 0;
        best = -1;
        for (int v = 0; v < FW_MAX_VILLAGES; v++)
            if (w->vil[v].alive && w->vil[v].patron == lead + 1 && (uint32_t)fw_mix(r + (uint32_t)v) % (uint32_t)++n == 0) best = v;
        if (best >= 0 && anger[d] && ai_ready(w, g, anger[d])) {
            ai_do(w, g, C_POWER, anger[d], w->vil[best].cx, w->vil[best].cy, 1);
            return;
        }
    }
    /* the ablest look at what is asked of them */
    if (lvl >= 3)
        for (int k = 0; k < FW_TASKS; k++) {
            const FwTask *T = &P->task[k];
            int at = -1;
            if ((T->kind == TK_WARD || T->kind == TK_COMBO) && ai_ward(w, g, r)) return;
            if (T->kind == TK_COURT && T->town) at = T->town - 1;
            if (at < 0 || !w->vil[at].alive || w->tick - w->vil[at].graced_at < 100) continue;
            for (int p = 0; p < 3; p++) {
                static const uint8_t gentle[3] = { P_BLESS, P_BOUNTY, P_RAIN };
                if (!ai_ready(w, g, gentle[p])) continue;
                ai_do(w, g, C_POWER, gentle[p], w->vil[at].cx, w->vil[at].cy, 1);
                return;
            }
        }
    /* kindness to a town it could win: the nearest to home that is unsure */
    best = -1;
    {
        int bs = 1 << 30;
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            const FwVillage *V = &w->vil[v];
            int s;
            if (!V->alive || (V->patron == g + 1 && V->faith > 70) || (V->patron && V->patron != g + 1 && fw_pact(w, V->patron - 1, g)) ||
                w->tick - V->graced_at < 100)
                continue;
            s = (home >= 0 ? dist2(V->cx, V->cy, w->vil[home].cx, w->vil[home].cy) : 0) + (V->patron && V->patron != g + 1 ? V->faith : 0) +
                (int)(fw_mix(r + (uint32_t)v) % 30);
            if (s < bs) bs = s, best = v;
        }
    }
    if (best >= 0) {
        static const uint8_t kind[3] = { P_BLESS, P_BOUNTY, P_RAIN };
        for (int k = 0; k < 3; k++)
            if (ai_ready(w, g, kind[(k + (int)(r >> 22) % 2) % 3])) {
                ai_do(w, g, C_POWER, kind[(k + (int)(r >> 22) % 2) % 3], w->vil[best].cx, w->vil[best].cy, 1);
                return;
            }
    }
    if (d == D_PIM && home >= 0 && spare && w->tick >= P->sign_ready) ai_do(w, g, C_SIGN, d, w->vil[home].cx, w->vil[home].cy, 0);
}

/* -------------------------------------------------- matches and nights */

void fw_match_begin(FwWorld *w, int mode, int rifts, uint32_t length, const uint8_t deity[8], const uint8_t ai[8])
{
    int n = 0;
    w->mode = (uint8_t)mode;
    w->pan.rifts = (uint8_t)(mode == FW_NIGHT ? RS_NIGHTLY : rifts);
    w->pan.start = w->tick;
    w->pan.length = mode == FW_NIGHT && !length ? FW_NIGHTS * 1200 : length;
    w->pan.next_event = w->tick + 1800;
    for (int g = 0; g < FW_MAX_GODS; g++)
        if (deity[g] > D_NONE && deity[g] < D_COUNT) {
            join(w, g, deity[g]);
            w->pan.god[g].ai = ai ? ai[g] : 0;
            n++;
        }
    /* everyone has a first town before anyone has a second */
    for (int g = 0; g < FW_MAX_GODS; g++)
        if (deity[g] > D_NONE && deity[g] < D_COUNT) second_town(w, g);
    if (LIMITED(w) && mode != FW_TRIAL)
        for (int k = 0; k < 2 + n * 2; k++)      /* and towns of no god, to be won */
            settle(w, 200 + (uint32_t)k, 1 + (int)(fw_mix(w->seed + 77 + (uint64_t)k) % 4), -1, 10);
}

static void finish(FwWorld *w, int how)
{
    w->pan.over = (uint8_t)how;
    w->pan.done_at = w->tick;
}

/* dawn: a town that had an open rift not far off and a pair of wards that
   work together beside it has slept well, and says whom it thanks */
static void quiet_night(FwWorld *w)
{
    int n[FW_MAX_GODS] = { 0 };
    /* Ysolde's towns among trees wake to birdsong */
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        const FwVillage *V = &w->vil[v];
        int trees = 0;
        if (!V->alive || !V->patron || !is_a(w, V->patron - 1, D_YSOLDE)) continue;
        for (int dy = -9; dy <= 9; dy++)
            for (int dx = -9; dx <= 9; dx++) trees += fw_in(w, V->cx + dx, V->cy + dy) && fw_ctile(w, V->cx + dx, V->cy + dy)->terrain == T_FOREST;
        if (trees >= 30) glory(w, V->patron - 1, trees >= 90 ? 2 : 1);
    }
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        FwVillage *V = &w->vil[v];
        int near = 0, kept = 0, g = V->patron - 1;
        if (!V->alive || !V->patron || n[g] >= 4 || !w->pan.god[g].joined) continue;
        for (int i = 0; i < FW_MAX_RIFTS && !near; i++) {
            const FwRift *R = &w->pan.rift[i];
            near = R->opened && w->tick - R->opened < 600 && w->tick > 600 && R->out && dist2(R->x, R->y, V->cx, V->cy) <= 40;
        }
        for (int i = 0; i < FW_MAX_WARDS && near && !kept; i++) {
            const FwWard *W = &w->pan.ward[i];
            kept = W->alive && W->combos && fw_pact(w, W->god, g) && dist2(W->x, W->y, V->cx, V->cy) <= 14;
        }
        if (!kept) continue;
        n[g]++;
        glory(w, g, 1);
        V->faith = (uint8_t)clampi(V->faith + 3, 0, 100);
        fx(w, FX_FAITH, V->cx, V->cy, 3, g, 0);
    }
}

static void match_step(FwWorld *w)
{
    uint32_t gone = w->tick - w->pan.start;
    if (w->pan.over)
        return;
    /* a god without a town: each morning a few who still believe look for a place */
    if (w->mode == FW_ASCENSION && gone > 1200 && DAY_TICK(w) == 0)
        for (int g = 0; g < FW_MAX_GODS; g++)
            if (w->pan.god[g].joined && !w->god[g].followers) {
                int d = w->pan.god[g].deity;
                settle(w, 500 + (uint32_t)g + w->tick, fw_deities[d].people ? fw_deities[d].people : K_FOLK, g, 10);
            }
    /* each day, glory for the towns that hold to a god */
    if (gone && gone % 600 == 0)
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            const FwVillage *V = &w->vil[v];
            uint8_t *k = &w->pan.kept[v];
            if (!V->alive || !V->patron || w->pan.kept_by[v] != V->patron || w->tick - V->founded < 600) {
                *k = 0;
                w->pan.kept_by[v] = V->alive ? V->patron : 0;
                continue;
            }
            /* old faith is worth more than new: a steady god is not outrun by a busy one */
            if (*k < 200) ++*k;
            glory(w, V->patron - 1, (*k >= 4) + (*k >= 12));
        }
    /* whoever is behind is prayed for: each day Grace for the gods in the lower half */
    if (gone && gone % 600 == 0 && w->mode == FW_ASCENSION) {
        int order[FW_MAX_GODS], n = fw_standings(w, order);
        for (int k = (n + 1) / 2; k < n; k++) w->god[order[k]].grace += 12 + 8 * (k - (n + 1) / 2);
    }
    if (gone && gone % 600 == 0)
        for (int g = 0; g < FW_MAX_GODS; g++)
            if (w->pan.god[g].joined) glory(w, g, (int)w->god[g].followers);
    /* a family of powers brought to its height is spoken of every day */
    if (gone && gone % 1200 == 0)
        for (int g = 0; g < FW_MAX_GODS; g++)
            for (int f = 0; f < FAM_COUNT; f++)
                if (w->god[g].tier[f] >= 3) glory(w, g, 3);
    if (DAY_TICK(w) == 1180) quiet_night(w);
    if (w->winner) {                         /* the world itself decided (society.c) */
        finish(w, 1);
        return;
    }
    if (w->mode == FW_ASCENSION && w->pan.length) {
        if (gone == w->pan.length / 10 * 9) {
            chronicle(w, EV_LAST_ACT, 0, 0, 0, 0, 0, 0);
            fx(w, FX_ERA, w->w / 2, w->h / 2, 60, 0, 0);
        }
        if (gone >= w->pan.length) {
            int order[8], n = fw_standings(w, order);
            finish(w, 1);
            if (n) {
                w->winner = (uint8_t)(order[0] + 1);
                chronicle(w, EV_MATCH_END, order[0], (int)w->pan.god[order[0]].glory, 0, 0, 0, 0);
            }
        }
    } else if (w->mode == FW_NIGHT) {
        int faithful = 0;
        for (int v = 0; v < FW_MAX_VILLAGES; v++) faithful += w->vil[v].alive && w->vil[v].patron;
        if (!faithful && gone > 400) {
            finish(w, 2);
            chronicle(w, EV_NIGHT_END, 0, w->pan.night, 0, 0, 0, 0);
        } else if (w->pan.length && gone >= w->pan.length) {
            finish(w, 1);
            for (int g = 0; g < FW_MAX_GODS; g++) w->pan.god[g].glory += w->pan.god[g].joined ? 50 : 0;
            chronicle(w, EV_NIGHT_END, 0, w->pan.night, faithful, 0, 0, 0);
        }
    }
}

/* ---------------------------------------------------------------- trials */

enum { GO_COUNT, GO_TOWNS, GO_PEOPLE, GO_NIGHTS, GO_DREAD, GO_BEAT };
static const struct {
    uint8_t deity, goal, what;
    uint16_t need;
    uint8_t rifts, rival, minutes, size;
    uint32_t seed;
} kTrial[FW_TRIALS] = {
    { D_SOLENNE, GO_COUNT, CN_ANSWERS, 3, RS_OFF, 0, 12, SZ_SMALL, 1101 },
    { D_MAREN, GO_TOWNS, 0, 14, RS_OFF, 0, 15, SZ_SMALL, 1202 },
    { D_ALL, GO_COUNT, CN_SEALS, 1, RS_NIGHTLY, 0, 12, SZ_SMALL, 1303 },
    { D_ALL, GO_COUNT, CN_COMBOS, 5, RS_OFF, 0, 10, SZ_SMALL, 1404 },
    { D_BRANNOC, GO_NIGHTS, 0, 3, RS_NIGHTLY, 0, 0, SZ_SMALL, 1505 },
    { D_SOLENNE, GO_COUNT, CN_HEALED, 30, RS_OFF, 0, 10, SZ_SMALL, 1606 },
    { D_YSOLDE, GO_PEOPLE, 0, 600, RS_RARE, 0, 30, SZ_SMALL, 1707 },
    { D_KAZMAR, GO_DREAD, 0, 150, RS_OFF, 0, 15, SZ_SMALL, 1808 },
    { D_OMBRINE, GO_COUNT, CN_CONVERTS, 3, RS_OFF, 1, 20, SZ_SMALL, 1909 },
    { D_PIM, GO_NIGHTS, 0, 2, RS_RELENTLESS, 0, 0, SZ_SMALL, 2010 },
    { D_VORR, GO_BEAT, 0, 1, RS_NIGHTLY, 2, 20, SZ_SMALL, 2111 },
    { D_ALL, GO_COUNT, CN_SEALS, 8, RS_RELENTLESS, 0, 0, SZ_MEDIUM, 2212 },
};
const FwTrial fw_trials[FW_TRIALS] = {
    { "Morning Service", "Answer three prayers in twelve minutes.", "Prayers show above a town. Rain for hunger and fire, healing for sickness, lightning for monsters." },
    { "A Net Cast Wide", "Hold the faith of fourteen towns.", "Kindness seen by a town wins it, a little at a time." },
    { "The First Crack", "A rift will open at nightfall. Seal it.", "Any power used on a rift pushes it shut. Wards near it help." },
    { "Good Neighbours", "Set five pairs of wards that combine.", "Wards within four tiles of each other combine by what they are made of." },
    { "Stone by Stone", "Last three nights, and seal two rifts.", "Ramparts turn a crowd into a queue." },
    { "Fever", "Cure thirty of the sick.", "A plague is loose. Healing works best where the sick stand close together." },
    { "The Hungry Country", "Raise a people of six hundred.", "Food first, then room to grow. New towns grow faster than old ones." },
    { "The Loud God", "Earn a hundred and fifty Dread.", "Wrath seen from nearby is feared. Your own towns remember where it fell." },
    { "Poached", "Win three towns from another god.", "A rival's town holds on to its faith. Find the ones that waver." },
    { "Long Odds", "Last two relentless nights, and seal two rifts.", "Sometimes the plan is luck." },
    { "Two Crowns", "Finish ahead of a rival in twenty minutes.", "Tasks and events are worth more than waiting." },
    { "The Whole Firmament", "Seal eight rifts before your last town falls.", "Every god and every ward is yours. Everything you have learned." },
};

void fw_trial_terms(int trial, int *deity, int *minutes)
{
    *deity = kTrial[clampi(trial, 0, FW_TRIALS - 1)].deity;
    *minutes = kTrial[clampi(trial, 0, FW_TRIALS - 1)].minutes;
}

int fw_trial_have(const FwWorld *w, int *need)
{
    int t = w->pan.trial - 1, n = 0;
    if (t < 0 || t >= FW_TRIALS)
        return 0;
    if (need) *need = kTrial[t].need;
    switch (kTrial[t].goal) {
    case GO_COUNT: return (int)w->pan.god[0].count[kTrial[t].what];
    case GO_TOWNS: return (int)w->god[0].followers;
    case GO_PEOPLE:
        for (int v = 0; v < FW_MAX_VILLAGES; v++) n += w->vil[v].alive && w->vil[v].patron == 1 ? w->vil[v].pop : 0;
        return n;
    case GO_NIGHTS: return (int)((w->tick - w->pan.start + 50) / 1200);
    case GO_DREAD: return w->god[0].dread;
    case GO_BEAT: return w->pan.god[0].glory > w->pan.god[1].glory;
    }
    return 0;
}

void fw_trial_begin(FwWorld *w, int trial, int threads)
{
    uint8_t deity[8] = { 0 }, ai[8] = { 0 };
    int t = clampi(trial, 0, FW_TRIALS - 1);
    (void)threads;
    fw_generate(w, kTrial[t].seed, kTrial[t].size);
    if (kTrial[t].rival) {
        deity[1] = D_BRANNOC;
        ai[1] = kTrial[t].rival;
    }
    deity[0] = kTrial[t].deity;
    fw_match_begin(w, FW_TRIAL, kTrial[t].rifts, (uint32_t)kTrial[t].minutes * 600, deity, ai);
    w->pan.trial = (uint8_t)(t + 1);
    for (int k = 0; k < 6; k++)
        settle(w, 300 + (uint32_t)k, 1 + (int)(fw_mix(w->seed + (uint64_t)k) % 4), -1, 10);
    w->laws &= ~(1u << LAW_FORSAKEN);
    if (t == 5) {                            /* a fever is already about */
        int s = new_strain(w, 0, 0, 0x4242), n = 0;
        for (int i = 0; i < w->ncr && s && n < 45; i++)
            if (FW_IS_PERSON(w->cr[i].kind)) infect(w, &w->cr[i], s), n++;
        if (s) w->strain[s - 1].lethal /= 3;
    }
}

static void trial_step(FwWorld *w)
{
    int need = 1, t = w->pan.trial - 1, towns = 0, timed, have, beat;
    if (w->mode != FW_TRIAL || t < 0 || t >= FW_TRIALS || w->pan.over)
        return;
    have = fw_trial_have(w, &need);
    beat = kTrial[t].goal == GO_BEAT;
    for (int v = 0; v < FW_MAX_VILLAGES; v++) towns += w->vil[v].alive && w->vil[v].patron == 1;
    timed = w->pan.length && w->tick - w->pan.start >= w->pan.length;
    /* nights alone are not enough: someone has to have done something about them */
    if (kTrial[t].goal == GO_NIGHTS && have >= need && w->pan.god[0].count[CN_SEALS] < 2) have = need - 1;
    if ((!beat && have >= need) || (beat && timed && have)) finish(w, 1);
    else if (timed || (!towns && w->tick - w->pan.start > 600)) finish(w, 2);
    if (w->pan.over) chronicle(w, EV_TRIAL, 0, w->pan.over, t, 0, 0, 0);
}

/* ------------------------------------------------------ the closing page */

int fw_awards(const FwWorld *w, FwAward out[10])
{
    static const struct { const char *title, *text; uint8_t what; } k[] = {
        { "The Kindest", "was seen being kind the most", CN_KIND },
        { "The Listener", "answered the most prayers", CN_ANSWERS },
        { "The Most Feared", "showed the most wrath", CN_WRATH },
        { "The Greatest Liar", "broke the most pacts", CN_LIES },
        { "Keeper of the Gate", "sealed the most rifts", CN_SEALS },
        { "Shepherd of Souls", "won over the most towns", CN_CONVERTS },
        { "The Architect", "raised the most wards", CN_WARDS },
        { "Bane of Monsters", "saw the most monsters fall", CN_SLAIN },
        { "The Generous", "gave the most Grace away", CN_GIFTS },
        { "The Physician", "cured the most of the sick", CN_HEALED },
    };
    int n = 0;
    for (int i = 0; i < 10; i++) {
        int best = -1;
        for (int g = 0; g < FW_MAX_GODS; g++)
            if (w->pan.god[g].joined && w->pan.god[g].count[k[i].what] &&
                (best < 0 || w->pan.god[g].count[k[i].what] > w->pan.god[best].count[k[i].what])) best = g;
        if (best >= 0) out[n++] = (FwAward){ k[i].title, k[i].text, best, w->pan.god[best].count[k[i].what] };
    }
    return n;
}

const char *const fw_deed_names[FW_DEEDS] = {
    "First Kindness", "Gatekeeper", "Side by Side", "A Voice on Earth", "Collector", "Full Shelf", "A Hundred Prayers",
    "A Thousand Souls", "Still Standing", "Nobody Else Awake", "First Among Gods", "Against the Odds", "Oathkeeper",
    "Oathbreaker", "The One That Got Caught", "Examined", "Every Face", "Fortress",
};
const char *const fw_deed_help[FW_DEEDS] = {
    "Answer a prayer.", "Seal a rift.", "Set two wards that combine.", "Anoint a prophet.", "Hold four relics at once.",
    "Hold all eight relics at once.", "Answer a hundred prayers in one world.", "Be worshipped by a thousand people.",
    "Bring a town through the Long Night.", "Do it with no other god beside you.", "Win a match of the Pantheon.",
    "Win one against three relentless rivals.", "Win one with a pact still standing.", "Win one after breaking a pact.",
    "Do the most to bring down the Leviathan.", "Pass all twelve trials.", "Play as each of the eight gods.",
    "Have twenty wards standing at once.",
};

uint32_t fw_deeds(const FwWorld *w, int g)
{
    const FwPanGod *P = &w->pan.god[g];
    uint32_t d = 0;
    int souls = 0, wards = 0, others = 0, able = 0, pact = 0, relics = popcount(P->relics);
    for (int v = 0; v < FW_MAX_VILLAGES; v++) souls += w->vil[v].alive && w->vil[v].patron == g + 1 ? w->vil[v].pop : 0;
    for (int i = 0; i < FW_MAX_WARDS; i++) wards += w->pan.ward[i].alive && w->pan.ward[i].god == g;
    for (int o = 0; o < FW_MAX_GODS; o++)
        if (o != g && w->pan.god[o].joined) {
            others++;
            able += w->pan.god[o].ai >= 3 || !w->pan.god[o].ai;
            pact |= fw_pact(w, g, o);
        }
#define DEED(k, yes) d |= (uint32_t)((yes) != 0) << (k)
    DEED(DE_KIND, P->count[CN_ANSWERS]);
    DEED(DE_SEAL, P->count[CN_SEALS]);
    DEED(DE_COMBO, P->count[CN_COMBOS]);
    DEED(DE_PROPHET, w->god[g].prophet);
    DEED(DE_RELICS4, relics >= 4);
    DEED(DE_RELICS8, relics == 8);
    DEED(DE_PRAYERS, P->count[CN_ANSWERS] >= 100);
    DEED(DE_SOULS, souls >= 1000);
    DEED(DE_WARDS, wards >= 20);
    if (w->mode == FW_NIGHT && w->pan.over == 1) {
        DEED(DE_DAWN, 1);
        DEED(DE_ALONE, !others);
    }
    if (w->mode == FW_ASCENSION && w->winner == g + 1) {
        DEED(DE_CROWN, others);
        DEED(DE_HARD, able >= 3);
        DEED(DE_OATH, others && pact);
        DEED(DE_LIAR, P->count[CN_LIES]);
    }
    for (uint32_t i = w->nchron > FW_CHRONICLE ? w->nchron - FW_CHRONICLE : 0; i < w->nchron; i++) {
        const FwEvent *e = &w->chron[i % FW_CHRONICLE];
        DEED(DE_WHALE, e->type == EV_WORLD_WON && e->a8 == g && e->a == WE_LEVIATHAN);
    }
#undef DEED
    return d;
}

/* ------------------------------------------------------------------ tick */

void pan_tick(FwWorld *w)
{
    for (int g = 0; g < FW_MAX_GODS && w->pan.laid != 3; g++)
        if (w->pan.god[g].joined) {
            lay_old_things(w);
            break;
        }
    nightfall(w);
    rifts_step(w);
    wards_step(w);
    if (w->tick % 10 == 6) seals_step(w);
    remembrances_step(w);
    wonders_step(w);
    gifts_step(w);
    event_step(w);
    if (w->tick % 10 == 3) tasks_step(w);
    match_step(w);
    if (w->tick % 10 == 5) trial_step(w);
    for (int g = 0; g < FW_MAX_GODS; g++)
        ai_step(w, g);
}
