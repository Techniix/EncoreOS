/*
 * Grace & Dread: names of things, and the words of the world's languages.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "simint.h"

#include <stdio.h>
#include <string.h>

const int fw_sizes[SZ_COUNT][2] = { { 256, 160 }, { 384, 240 }, { 576, 360 }, { 1024, 640 } };

const char *const fw_kind_names[K_COUNT] = {
    "nothing", "Folk", "Sylvan", "Stoutkin", "Grimling", "Orc", "Ogre", "Skyborn", "Merfolk",
    "sheep", "deer", "wolf", "bear", "rabbit", "fox", "boar", "cow", "chicken", "camel", "penguin", "monkey",
    "crab", "fish", "eagle", "frog", "horse", "goat", "elk", "lizard", "turtle", "snail", "squirrel",
    "skeleton", "zombie", "demon", "Rimewalker", "troll", "golem", "wraith", "slime", "treant", "harpy",
    "sandworm", "sea serpent",
    "dragon", "Star Visitor", "Titan", "phoenix", "Forsaken",
    "boat", "tornado", "meteor", "Sunfall", "caravan", "fishing boat",
};
const char *const fw_race_plural[FW_RACES] = { "", "Folk", "Sylvans", "Stoutkin", "Grimlings", "Orcs", "Ogres", "Skyborn", "Merfolk" };
const char *const fw_biome_names[B_COUNT] = { "temperate", "desert", "tundra", "jungle", "savanna", "corrupted", "pine country", "amber woods",
                                              "blossom vale", "badlands", "mushroom deeps", "crystal heights", "coral shore" };

const char *const fw_trait_names[TR_COUNT] = {
    "strong", "fast", "wise", "brave", "greedy", "peaceful", "tough", "lucky", "giant",
    "blessed", "cursed", "mad", "plague-stricken", "immune", "devout", "ambitious",
};

const char *const fw_power_names[P_COUNT] = {
    "Inspect",
    "Raise Land", "Lower Land", "Flatten Land", "Water", "Sand", "Forest", "Lava", "Volcano", "Earthquake",
    "Temperate Seeds", "Desert Seeds", "Tundra Seeds", "Jungle Seeds", "Savanna Seeds", "Corruption",
    "Pine Seeds", "Amber Seeds", "Blossom Seeds", "Red Earth", "Spores", "Crystal Seeds", "Coral Seeds",
    "Rain", "Acid Rain", "Fire", "Lightning", "Tornado", "Meteor", "Sunfall", "Plague",
    "Blessing", "Curse", "Madness", "Healing Light", "Harvest Bounty", "Anoint a Prophet", "Beacon",
    "Inspire", "Sow Discord",
    "Folk", "Sylvans", "Stoutkin", "Grimlings", "Orcs", "Ogres", "Skyborn", "Merfolk", "Sheep", "Deer", "Wolves", "Bears",
    "Rabbits", "Foxes", "Boars", "Cows", "Chickens", "Camels", "Penguins", "Monkeys", "Crabs", "Fish",
    "Eagles", "Frogs", "Horses", "Goats", "Elk", "Lizards", "Turtles", "Snails", "Squirrels",
    "Skeletons", "Zombies", "Demons", "Rimewalkers", "Trolls", "Golems", "Wraiths", "Slimes", "Treants",
    "Harpies", "Sandworm", "Sea Serpent", "Dragon", "Star Visitors", "Titan", "Phoenix",
    "Divine Magnet", "Erase", "The Reckoning",
};

const char *const fw_power_help[P_COUNT] = {
    [P_INSPECT] = "Look at a place, a person, a town.",
    [P_FLATTEN] = "Level the ground: towns grow best on flat land.",
    [P_ANOINT] = "Make a person your prophet: they preach your creed, and your powers are stronger near them.",
    [P_BEACON] = "Your followers gather where you set it.",
    [P_INSPIRE] = "Lift the hearts of a town: less unrest, more loyalty.",
    [P_DISCORD] = "Stir a town against its rulers: unrest grows, plots ripen.",
    [P_BOUNTY] = "Fill a town's granary and spread its fields.",
    [P_ARMAGEDDON] = "The last battle: every people marches to your mark. In a match, only in the last act.",
    [P_RAISE] = "Lift the land: shallows become shore, hills become mountains.",
    [P_LOWER] = "Sink the land, until the sea comes in.",
    [P_WATER] = "Pour water: lakes and seas where you paint.",
    [P_SAND] = "Spread sand and beaches.",
    [P_FOREST] = "Grow forest. Woodcutters will thank you; treants may wake.",
    [P_LAVA] = "Pour molten rock. It burns, then cools to stone.",
    [P_VOLCANO] = "Raise a volcano that will erupt again and again.",
    [P_EARTHQUAKE] = "Shake the land: buildings fall, the ground cracks.",
    [P_SEED_TEMPERATE] = "Make the land temperate: green fields and woods.",
    [P_SEED_DESERT] = "Make the land desert: sand, palms and camels.",
    [P_SEED_TUNDRA] = "Make the land cold: snow, pines and penguins.",
    [P_SEED_JUNGLE] = "Make the land jungle: deep green, monkeys, swamps.",
    [P_SEED_SAVANNA] = "Make the land savanna: golden grass and acacias.",
    [P_SEED_CORRUPT] = "Corrupt the land. Tumours grow; monsters follow.",
    [P_SEED_BOREAL] = "Pines, moss and cold water: elk and wolves.",
    [P_SEED_AUTUMN] = "Woods in red and gold: squirrels and foxes.",
    [P_SEED_BLOSSOM] = "Flowering vales. People are happier near them.",
    [P_SEED_BADLANDS] = "Red rock in bands, with metal in it.",
    [P_SEED_FUNGAL] = "Mushrooms as high as trees, and what lives under them.",
    [P_SEED_CRYSTAL] = "Pale stone that grows and glows. Little else does.",
    [P_SEED_CORAL] = "Warm sand, palms, and reefs in the shallows: many fish.",
    [P_RAIN] = "Rain: puts out fires, waters the fields, answers droughts.",
    [P_ACID_RAIN] = "Burning rain that sickens the land and those under it.",
    [P_FIRE] = "Set fire. It spreads through forests and towns.",
    [P_LIGHTNING] = "Strike with lightning.",
    [P_TORNADO] = "Send a tornado. Over the sea it grows.",
    [P_METEOR] = "Drop a meteor. Its crater holds star metal.",
    [P_SUNFALL] = "Drop a piece of the sun. Little survives.",
    [P_PLAGUE] = "Release a plague that spreads and changes as it goes.",
    [P_BLESS] = "Bless: stronger, happier, and they live longer. Earns Grace.",
    [P_CURSE] = "Curse: weaker and unlucky. Earns Dread.",
    [P_MADNESS] = "Drive them mad: they turn on anyone near.",
    [P_HEAL] = "Heal wounds and sickness. Earns Grace.",
    [P_FOLK] = "Place the Folk: farmers and builders, quick to grow.",
    [P_SYLVAN] = "Place the Sylvan: long lived, at home in forests.",
    [P_STOUT] = "Place the Stoutkin: miners and smiths of the hills.",
    [P_GRIM] = "Place the Grimlings: fierce, warlike, many.",
    [P_ORC] = "Place the Orcs: strong, proud, poor farmers.",
    [P_OGRE] = "Place the Ogres: few, slow, enormous, hungry.",
    [P_SKY] = "Place the Skyborn: winged, light and few, at home on the heights.",
    [P_MER] = "Place the Merfolk: set them by the sea.",
    [P_HORSE] = "They run in herds over open country.", [P_GOAT] = "They climb where nothing else goes.",
    [P_ELK] = "For cold woods.", [P_LIZARD] = "They lie in the sun until something moves.",
    [P_TURTLE] = "In no hurry, on sand or in shallow water.", [P_SNAIL] = "As big as a dog. Slower.",
    [P_SQUIRREL] = "Quick, red, and never where you looked.",
    [P_MAGNET] = "Pick up creatures and put them down somewhere else.",
    [P_ERASE] = "Remove creatures where you paint.",
    [P_SANDWORM] = "A sandworm: it hunts under the desert.", [P_SERPENT] = "A sea serpent: keep your boats at home.",
    [P_DRAGON] = "A dragon: it flies, burns and hoards.",
    [P_VISITOR] = "Star Visitors: cold lights that burn whoever they find.",
    [P_TITAN] = "A Titan you lead: click to move it, Option-click to stomp.",
    [P_PHOENIX] = "A phoenix: it burns where it flies, and is reborn once.",
};

const char *const fw_building_names[BL_COUNT] = {
    "", "a hut", "a house", "a great hall", "a tower", "ruins", "a tumour", "a shrine", "a temple", "a cathedral",
    "a granary", "a mine", "a lumber camp", "a smithy", "barracks", "a market", "a dock", "a library", "a wall",
    "a windmill", "a barn", "a well", "a tavern", "a smokehouse", "a healer's house", "a monument",
    "a great work, half built", "a great work", "a manor", "a keep", "a fountain", "an arena", "a lighthouse", "a garden", "a gate",
    "a burnt-out shell",
};
const char *const fw_job_names[JOB_COUNT] = {
    "", "farmer", "woodcutter", "miner", "builder", "smith", "priest", "soldier", "trader", "fisher", "hunter", "scholar",
};
const char *const fw_resource_names[RES_COUNT] = { "food", "wood", "stone", "iron", "gold", "weapons", "armour" };
const char *const fw_weapon_names[WP_COUNT] = { "", "club", "spear", "axe", "sword", "bow", "staff", "hammer" };
const char *const fw_material_names[MAT_COUNT] = { "wooden", "stone", "bronze", "iron", "steel", "star-metal" };
const char *const fw_culture_tenet_names[FW_CULTURE_TENETS] = {
    "martial", "mercantile", "pious", "builders", "seafaring", "scholarly", "wary of strangers", "wandering",
};
const char *const fw_doctrine_names[FW_DOCTRINES] = {
    "peace", "zeal", "self-denial", "charity", "the end of days", "the ancestors",
};
const char *const fw_plot_names[PL_COUNT] = {
    "", "a coup", "an assassination", "a secession", "a holy war", "a betrayal", "a schism", "a union",
};
const char *const fw_era_names[ERA_COUNT] = {
    "the Age of Dawn", "the Age of Embers", "the Age of Frost", "the Age of Plagues", "the Age of Wonders",
    "the Age of Twilight", "the Age of Faith", "the Age of Chaos",
};
const char *const fw_era_text[ERA_COUNT] = {
    "A gentle age: the world grows.",
    "Fires spread and kings are quick to war.",
    "Winters bite: ice creeps from the poles and harvests are thin.",
    "Sickness breeds in crowded towns.",
    "Builders build twice as fast; heroes and great works abound.",
    "The nights are long: the dead walk and monsters roam.",
    "Prayers are many and gods are close: faith flows freely.",
    "Bandits and plots everywhere; loyalties break.",
};
const char *const fw_law_names[LAW_COUNT] = {
    "Natural disasters", "Plagues arise", "Eras change", "Outlaws and barbarians", "The Forsaken",
    "Plots and schemes", "Kings make war", "Peoples grow", "Monsters breed", "Animals breed",
};
const char *const fw_law_help[LAW_COUNT] = {
    "Storms and fires come of themselves", "Crowded towns breed sickness",
    "The ages of the world turn", "The restless take to the roads",
    "Betrayed faithful turn on their god", "Coups, murders and secessions",
    "Kingdoms go to war on their own", "Children are born and towns grow",
    "Monsters wake and multiply", "The wild breeds and spreads",
};

/* ------------------------------------------------------ faith and plagues */

const char *const fw_family_names[FAM_COUNT] = {
    "Earth", "Storm", "Fire", "Sky", "Plague", "Life", "Host",
};

const char *const fw_evolution_names[FAM_COUNT][3][2] = {
    { { "Fault Lines", "Gentle Hands" }, { "Living Peak", "Deep Veins" }, { "Sundering", "Island Birth" } },
    { { "Chain Bolts", "Monsoon" }, { "Twin Funnels", "Calm Eye" }, { "Tempest", "Healing Rain" } },
    { { "Wildfire", "Purging Flame" }, { "Firestorm", "Ember Seeds" }, { "Hellmouth", "Forge Fire" } },
    { { "Meteor Shower", "Iron Star" }, { "Falling Sky", "Star Gift" }, { "Second Sun", "Clean Sun" } },
    { { "Airborne", "Waterborne" }, { "Virulent", "Lingering" }, { "Risen Dead", "Raving" } },
    { { "Birthright", "Miracle Cure" }, { "Prophets", "Creeping Curse" }, { "Golden Age", "Discord" } },
    { { "Champions", "Wild Hearts" }, { "Legions", "Apex" }, { "Chosen People", "Colossus" } },
};

const char *const fw_evolution_text[FAM_COUNT][3][2] = {
    { { "Earthquakes tear a crack of lava across the land.",
        "Shaping powers reach one tile further." },
      { "Your volcanoes grow taller and hotter with every eruption.",
        "Raised hills and mountains reveal ore and gold." },
      { "Earthquakes are larger and split the land down to the sea.",
        "Raising land in the sea makes green islands." } },
    { { "Lightning leaps to three more creatures.",
        "Rain falls twice as wide and greens burnt ground." },
      { "Every tornado comes as a pair.",
        "Your tornadoes spare the towns that worship you." },
      { "Tornadoes throw lightning as they go.",
        "Rain heals the living and can cure the plague." } },
    { { "Fire burns longer and spreads from a wider brush.",
        "Fire purges corruption and burns out the plague." },
      { "Fire throws embers on the wind.",
        "Fire on ash plants a new forest." },
      { "Lava opens a gate for demons.",
        "Lava leaves ore when it cools." } },
    { { "A meteor brings two more with it.",
        "Meteor craters hold ore and gold." },
      { "Meteors strike with a wider blast.",
        "Towns near a meteor gather its gold and give thanks." },
      { "The Sunfall burns half again as wide.",
        "The Sunfall leaves no fallout." } },
    { { "Your plagues reach two tiles.",
        "Your plagues spread through a town's wells." },
      { "Your plagues are far deadlier.",
        "Your plagues last longer and spread more easily." },
      { "Those your plagues kill rise as zombies.",
        "Your plagues drive the sick mad." } },
    { { "Blessed parents have blessed children.",
        "Healing gives lasting immunity to the plague it cured." },
      { "The blessed preach, and their towns give you Grace.",
        "Curses spread from the cursed to those close by." },
      { "A blessing on a town fills its granary and its hearts.",
        "Madness on a town turns it against its king, and spreads." } },
    { { "The peoples you make start as brave, strong veterans.",
        "The animals you make breed quickly." },
      { "You make twice as many at once.",
        "The monsters you make are tougher and seasoned." },
      { "The peoples you make are blessed, and their towns worship you.",
        "Your dragons, visitors and Titans are titanic." } },
};

const char fw_evolution_cost_kind[FAM_COUNT][3][2] = {
    { { 'd', 'g' }, { 'd', 'g' }, { 'd', 'g' } },
    { { 'd', 'g' }, { 'd', 'g' }, { 'd', 'g' } },
    { { 'd', 'g' }, { 'd', 'g' }, { 'd', 'g' } },
    { { 'd', 'g' }, { 'd', 'g' }, { 'd', 'g' } },
    { { 'd', 'd' }, { 'd', 'd' }, { 'd', 'd' } },
    { { 'g', 'g' }, { 'g', 'd' }, { 'g', 'd' } },
    { { 'g', 'g' }, { 'd', 'd' }, { 'g', 'd' } },
};

const char *const fw_prayer_names[PR_COUNT] = { "", "rain and harvest", "healing", "deliverance", "victory" };
const char *const fw_gene_names[FW_GENES] = { "airborne", "waterborne", "carried by beasts", "raises the dead",
                                               "brings madness", "resists cures" };

/* plague names: a word for how it looks, and one for what it is; a strain
   that mutates keeps what it is and changes how it looks */
void fw_strain_name(uint32_t r, const char *parent, char *out, int cap)
{
    static const char *const look[16] = { "Grey", "Red", "Weeping", "Black", "Pale", "Sleeping", "Marsh",
                                          "Burning", "Silent", "Yellow", "Crawling", "Hollow", "Bitter",
                                          "Winter", "Shaking", "Ashen" };
    static const char *const what[12] = { "Cough", "Fever", "Pox", "Rot", "Sweat", "Blight", "Ague", "Shakes",
                                          "Flux", "Wasting", "Plague", "Murrain" };
    const char *noun = what[(r >> 8) % 12];
    if (parent) {
        const char *sp = strchr(parent, ' ');
        if (sp) noun = sp + 1;
    }
    snprintf(out, (size_t)cap, "%s %s", look[r % 16], noun);
}


const char *fw_god_name(int god)
{
    static const char *const n[FW_MAX_GODS] = { "the Gold god", "the Azure god", "the Crimson god",
                                                "the Verdant god", "the Violet god", "the Ivory god",
                                                "the Amber god", "the Slate god" };
    return god >= 0 && god < FW_MAX_GODS ? n[god] : "a god";
}

/* ---------------------------------------------------------------- words */

/* each people's pool of syllables; a language picks twelve of its people's
   forty-eight, and a dialect swaps a few */
static const char *const kPool[FW_RACES][FW_SYLLABLE_POOL] = {
    { "a", "e", "i", "o", "u", "an", "en", "or", "el", "ar", "is", "ul", "ed", "om", "ir", "us",
      "ka", "lo", "mi", "ne", "ra", "si", "ta", "vo", "ba", "de", "fu", "ga", "ho", "ji", "ku", "le",
      "ma", "no", "pe", "qu", "ri", "so", "tu", "ve", "wa", "xe", "ya", "zo", "al", "em", "in", "on" },
    /* Folk: plain and homely */
    { "al", "bert", "cor", "dan", "ed", "fre", "gar", "hal", "ian", "jon", "mar", "ned", "os", "ric", "tom", "wyn",
      "ben", "bry", "cas", "del", "el", "fen", "gil", "hen", "ivo", "kel", "lan", "mer", "nor", "per", "rod", "sam",
      "tad", "ulf", "ver", "wil", "ash", "bel", "cot", "dun", "est", "ford", "ham", "ley", "mon", "ton", "wick", "by" },
    /* Sylvans: long and soft */
    { "ae", "lith", "ien", "sar", "thal", "wen", "ys", "lir", "mir", "nae", "riel", "sil", "van", "ela", "fin", "or",
      "aer", "bel", "cae", "dhel", "ea", "fael", "gal", "hir", "ith", "lae", "mel", "nim", "oth", "quel", "rin", "sae",
      "tir", "ui", "vae", "wyl", "ael", "ion", "eth", "ira", "lune", "myr", "nia", "ora", "sel", "thae", "via", "yr" },
    /* Stoutkin: hard and short */
    { "dur", "gim", "thor", "bal", "kaz", "brom", "dum", "grun", "hild", "mok", "rin", "dak", "orm", "zul", "bor", "tak",
      "bar", "dim", "dor", "frak", "gar", "gol", "hrom", "kar", "khaz", "lok", "marn", "nar", "rok", "skar", "throm", "ulf",
      "von", "baz", "durn", "grim", "hak", "krag", "mund", "nok", "rag", "storm", "tor", "ug", "vrak", "zar", "drum", "gund" },
    /* Grimlings: harsh */
    { "gra", "zug", "mog", "kra", "ruk", "gor", "snag", "urk", "bash", "drok", "lug", "nar", "skra", "tuk", "vor", "zag",
      "ak", "bog", "dag", "splug", "ghaz", "grub", "hruk", "jag", "krug", "mak", "nog", "ogg", "rak", "skab", "thrag", "uzg",
      "vug", "wak", "yag", "zog", "blug", "dregg", "gnash", "hurg", "krak", "lurg", "murk", "nurg", "rot", "skul", "trog", "gul" },
    /* Orcs: from the chest */
    { "ar", "garsh", "hor", "kur", "mar", "tar", "vol", "dur", "gan", "ro", "sha", "thok", "ur", "var", "zor", "bra",
      "dra", "kar", "ghor", "lak", "mur", "nag", "org", "rukh", "sar", "tor", "ukh", "vash", "yar", "gul", "hak", "jor",
      "kesh", "lor", "mok", "neth", "osh", "rag", "sul", "tash", "uth", "wor", "zan", "bol", "dakh", "gorm", "khar", "rend" },
    /* Ogres: few sounds, said twice */
    { "bo", "ba", "bub", "dum", "dob", "gog", "gum", "gob", "hum", "hob", "lum", "lob", "mog", "mum", "mub", "bob",
      "og", "om", "olo", "pum", "pog", "rum", "rob", "tum", "tog", "ub", "ug", "um", "wom", "wub", "bog", "bom",
      "du", "dugg", "gub", "hoom", "lug", "mo", "mugg", "nog", "omp", "pob", "rugg", "thum", "tub", "umba", "bam", "zub" },
    /* Skyborn: high, with air in them */
    { "ai", "mei", "ri", "sha", "wi", "ya", "ze", "phi", "si", "tia", "hi", "iri", "aia", "kiri", "swee", "whi",
      "ae", "cir", "el", "eya", "fae", "hae", "ila", "ki", "lii", "nai", "oui", "pii", "qui", "rii", "sia", "tsi",
      "uia", "vi", "wai", "xi", "yri", "zeph", "alae", "cie", "ei", "fli", "isk", "kae", "lys", "ni", "seri", "tee" },
    /* Merfolk: round, like something said under water */
    { "blu", "olo", "mua", "loa", "nalu", "ula", "wa", "moa", "lulu", "oro", "nui", "ama", "kai", "lua", "mele", "noa",
      "ohe", "pua", "sho", "ulu", "wel", "alo", "bay", "cala", "dula", "ebb", "fal", "glo", "hoo", "ino", "jua", "kelo",
      "lagu", "maru", "neru", "ola", "pelu", "rolo", "sola", "tua", "undu", "vola", "wave", "yolu", "zula", "aqua", "delu", "meri" },
};

void fw_word(const FwWorld *w, int language, int race, uint32_t r, int syllables, char *out, int cap)
{
    char buf[48] = "";
    int was = -1;
    const FwLanguage *L = language > 0 && language <= FW_MAX_LANGUAGES && w->lang[language - 1].alive ? &w->lang[language - 1] : NULL;
    if (L) race = L->race;
    if (race < 0 || race >= FW_RACES)
        race = 0;
    for (int i = 0; i < syllables; i++) {
        int s = L ? L->syl[r % FW_LANG_SYLLABLES] : (int)(r % FW_SYLLABLE_POOL);
        if (s == was) s = (s + 1) % FW_SYLLABLE_POOL;          /* not the same sound twice running */
        was = s;
        strncat(buf, kPool[race][s], sizeof buf - strlen(buf) - 1);
        r = (uint32_t)fw_mix(r + 77);
    }
    if (buf[0] >= 'a' && buf[0] <= 'z')
        buf[0] = (char)(buf[0] - 32);
    snprintf(out, (size_t)cap, "%s", buf);
}

/* ---- each people names in a way of its own (as well as with sounds of its own):

   Folk        a plain name and a trade or a field: Tilda Millward; Barley Bridge
   Sylvans     a long soft name and something seen at dusk: Naelith Dewfall; Moonmere
   Stoutkin    a hard name and what the family is proud of: Grundak Ironbeard; Kazhold
   Grimlings   one syllable and an insult worn with pride: Snag Potlicker; Muckhole
   Orcs        a name and a deed: Kurgash Shieldbreaker; Red Volgan
   Ogres       the same sound twice, and no more than that: Dob-Dob Stewbelly; Big Rock
   Skyborn     a call, with a breath in it: Kiri'ai Cloudcrest; High Seri
   Merfolk     round, doubled like waves: Lua-Lua Tidesinger; Moa Lagoon            */

/* (one draw to a statement: C leaves the order of a call's arguments open,
   and every machine must come to the same names) */
static uint32_t next(uint32_t *r) { *r = (uint32_t)fw_mix(*r + 77); return *r >> 5; }

static const char *const kFirst[2][32] = {                /* the Folk's own */
    { "Alda", "Tilda", "Greta", "Maud", "Edda", "Cora", "Rosa", "Agnes", "Dora", "Elsie", "Gwen", "Isolde", "Joan", "Mabel", "Nell", "Sybil",
      "Ailith", "Marjory", "Tess", "Peg", "Lena", "Vera", "Ida", "Constance", "Hazel", "Wenna", "Bettany", "Ursa", "Lettice", "Merrin", "Odile", "Hild" },
    { "Bram", "Dunstan", "Finn", "Hal", "Jory", "Kit", "Ned", "Oswin", "Piers", "Sam", "Ulric", "Wat", "Bennet", "Clement", "Fulk", "Hugh",
      "Lucan", "Osric", "Ralf", "Tom", "Wendel", "Barnaby", "Hob", "Walter", "Aldous", "Corin", "Edmund", "Garrick", "Jasper", "Rowan", "Tobias", "Wystan" },
};
static const char *const kHead[FW_RACES][12] = {          /* family names: what */
    { "" },
    { "Mill", "Ash", "Oak", "Fen", "Hay", "Black", "Long", "Thorn", "Under", "Hazel", "Stone", "Wheat" },
    { "Dew", "Silver", "Moon", "Fern", "Star", "Leaf", "Willow", "Mist", "Dawn", "Song", "Thistle", "Rain" },
    { "Iron", "Stone", "Copper", "Coal", "Hammer", "Granite", "Gold", "Deep", "Flint", "Anvil", "Slate", "Brass" },
    { "Rat", "Mud", "Snot", "Pot", "Bone", "Toad", "Bug", "Rust", "Soot", "Flea", "Rag", "Spit" },
    { "Red", "Skull", "Shield", "Axe", "Wolf", "War", "Black", "Storm", "Scar", "Fire", "Gate", "Oath" },
    { "Rock", "Stew", "Hill", "Log", "Thump", "Ham", "Cave", "Barrel", "Pudding", "Boulder", "Mutton", "Mud" },
    { "Wind", "Cloud", "High", "White", "Sun", "Feather", "Far", "Gale", "Swift", "Sky" , "Frost", "Dawn" },
    { "Tide", "Pearl", "Reef", "Foam", "Kelp", "Salt", "Coral", "Wave", "Shell", "Deep", "Moon", "Sand" },
};
static const char *const kTail[FW_RACES][10] = {
    { "" },
    { "ward", "wood", "man", "field", "croft", "worth", "ley", "wright", "hill", "brook" },
    { "fall", "song", "leaf", "light", "whisper", "bough", "weaver", "shade", "step", "bloom" },
    { "braid", "fist", "beard", "heart", "back", "hand", "brow", "delver", "arm", "kettle" },
    { "licker", "biter", "foot", "nose", "poke", "thief", "belly", "ear", "chewer", "sniffer" },
    { "tusk", "breaker", "fang", "hide", "howl", "jaw", "eye", "banner", "splitter", "born" },
    { "belly", "foot", "head", "eater", "sitter", "thumper", "knuckle", "snore", "bottom", "lifter" },
    { "wing", "rider", "call", "crest", "fall", "dancer", "glass", "eye", "plume", "drift" },
    { "singer", "comb", "drift", "fin", "keeper", "gleam", "diver", "tail", "whisper", "glow" },
};

/* what no mouth would do is mended: three vowels in a row (four for those
   who sing), four consonants, the same letter three times */
static void mend(char *s, int vowels)
{
    int v = 0, c = 0, o = 0;
    for (int i = 0; s[i]; i++) {
        char ch = (char)(s[i] | 32);
        int is = strchr("aeiouy", ch) != NULL, letter = ch >= 'a' && ch <= 'z';
        v = is ? v + 1 : 0, c = letter && !is ? c + 1 : 0;
        if (v > vowels || c > 3 || (ch == 'h' && o && (s[o - 1] | 32) == 'h') || (o > 1 && (s[o - 1] | 32) == ch && (s[o - 2] | 32) == ch)) continue;
        s[o++] = s[i];
    }
    s[o] = 0;
}

static void word_of(const FwWorld *w, int language, int race, uint32_t *r, int syllables, char *out, int cap)
{
    fw_word(w, language, race, next(r), syllables, out, cap);
    mend(out, race == K_SKY || race == K_MER ? 3 : 2);
}

/* a word twice, with a hyphen */
static void twice(char *s, int cap)
{
    char once[16];
    snprintf(once, sizeof once, "%s", s);
    snprintf(s, (size_t)cap, "%.7s-%.7s", once, once);
}

/* a family's name (16 letters at most) */
/* two parts as one word, never with the same letter thrice */
static void joined(const char *head, const char *tail, char *out, int cap)
{
    size_t n = strlen(head);
    char h = n ? head[n - 1] : 0;
    int run = tail[0] == h && (tail[0] == tail[1] || (n > 1 && head[n - 2] == h));
    snprintf(out, (size_t)cap, "%s%s", head, run ? tail + 1 : tail);
}

void fw_family_name(uint32_t r, int race, char *out, int cap)
{
    race = race > 0 && race < FW_RACES ? race : 1;
    const char *head = kHead[race][next(&r) % 12], *tail = kTail[race][next(&r) % 10];
    for (int k = 0; k < 6 && !strcasecmp(head, tail); k++) tail = kTail[race][next(&r) % 10];       /* not Songsong */
    joined(head, tail, out, cap);
}

static void first_name(const FwWorld *w, int lang, int race, uint32_t r, char *out, int cap)
{
    char a[10], b[10];
    switch (race) {
    case K_FOLK:
        if (next(&r) % 10 < 7) {
            uint32_t which = next(&r);
            snprintf(out, (size_t)cap, "%s", kFirst[which >> 5 & 1][which % 32]);
            return;
        }
        word_of(w, lang, race, &r, 2, out, cap);
        return;
    case K_GRIM:
        word_of(w, lang, race, &r, 1, out, cap);
        return;
    case K_OGRE:
        word_of(w, lang, race, &r, 1, out, cap);
        if (next(&r) % 3) twice(out, cap);
        return;
    case K_SKY:
        word_of(w, lang, race, &r, 1, a, sizeof a);
        word_of(w, lang, race, &r, 1, b, sizeof b);
        b[0] = (char)(b[0] | 32);
        snprintf(out, (size_t)cap, "%s%s%s", a, next(&r) % 2 ? "\'" : "", b);
        return;
    case K_MER:
        word_of(w, lang, race, &r, 1, out, cap);
        if (next(&r) % 3 == 0) twice(out, cap);
        else {
            word_of(w, lang, race, &r, 1, a, sizeof a);
            a[0] = (char)(a[0] | 32);
            strncat(out, a, (size_t)cap - strlen(out) - 1);
            mend(out, 3);
        }
        return;
    case K_SYLVAN:
        word_of(w, lang, race, &r, 2 + (int)(next(&r) % 3 == 0), out, cap);
        return;
    }
    word_of(w, lang, race, &r, 2, out, cap);
}

void fw_creature_name(const FwWorld *w, const FwCreature *c, char *out, int cap)
{
    if (FW_IS_PERSON(c->kind)) {
        char first[24], last[24];
        int lang = c->culture && w->cul[c->culture - 1].alive ? w->cul[c->culture - 1].language : 0;
        first_name(w, lang, c->kind, (uint32_t)fw_mix(c->id * 2654435761u), first, sizeof first);
        if (c->clan && w->clan[c->clan - 1].alive)
            snprintf(last, sizeof last, "%s", w->clan[c->clan - 1].name);
        else
            fw_family_name((uint32_t)fw_mix(c->id ^ 0x9e3779b9u), c->kind, last, sizeof last);
        snprintf(out, (size_t)cap, "%s %s", first, last);
    } else if (FW_IS_GREAT(c->kind) || c->kind == K_SERPENT || c->kind == K_SANDWORM) {
        char n[24];
        fw_word(w, 0, 0, (uint32_t)fw_mix(c->id), 3, n, sizeof n);
        mend(n, 2);
        snprintf(out, (size_t)cap, "%s the %s", n, fw_kind_names[c->kind]);
    } else {
        snprintf(out, (size_t)cap, "%s %s", strchr("aeiouAEIOU", fw_kind_names[c->kind][0]) ? "an" : "a", fw_kind_names[c->kind]);
    }
}

/* a town's name, 15 letters at most */
void fw_place_name(const FwWorld *w, uint32_t r, int race, int language, char *out, int cap)
{
    static const char *const folk[20] = { "Ash", "Oak", "Mill", "Fen", "Marsh", "Thorn", "Elder", "Hazel", "Brook", "Alder", "Heath", "Barley", "Swan", "Crow",
                                          "Long", "Whit", "Cold", "Hart", "Rowan", "Down" };
    static const char *const folk2[16] = { "ford", "by", "wick", "ton", "ham", "bury", "mere", "stead", "ley", " Bridge", "field", "worth", "den", "cott", " Cross", " Green" };
    static const char *const sylvan[10] = { "Moon", "Silver", "Fern", "Star", "Willow", "Mist", "Dew", "Birch", "Lark", "Evening" };
    static const char *const sylvan2[10] = { "mere", "glade", "dell", "wood", "bower", "shade", "song", "hollow", "water", "leaf" };
    static const char *const stout[10] = { "hold", "deep", "forge", "helm", "gate", "delve", "vault", "hall", "hammer", "stair" };
    static const char *const grim[14] = { "Muck", "Rot", "Grub", "Snag", "Bog", "Filth", "Soot", "Toad", "Rat", "Slag", "Gutter", "Sludge", "Stink", "Lurk" };
    static const char *const grim2[10] = { "hole", "pit", "gulch", "heap", "warren", "ditch", "den", "burrow", "skull", "sump" };
    static const char *const orc[8] = { "Red ", "Black ", "Iron ", "High ", "Old ", "Burnt ", "Broken ", "Grey " };
    static const char *const orc2[8] = { "gar", "tusk", "dun", "krag", "rukh", "gath", "mor", "thok" };
    static const char *const ogre[8] = { "Big", "Old", "Flat", "Fat", "Far", "Wet", "Good", "Our" };
    static const char *const ogre2[10] = { "Rock", "Hill", "Cave", "Log", "Stew", "Bog", "Bones", "Hole", "Mud", "Tree" };
    static const char *const sky[8] = { "spire", "aerie", "crest", "loft", "perch", "wing", "gale", "reach" };
    static const char *const mer[8] = { "Reef", "Lagoon", "Tide", "Shoal", "Cay", "Sound", "Deep", "Bay" };
    char a[24], b[24];
    int how;
    uint32_t p, q;
    race = race > 0 && race < FW_RACES ? race : 1;
    how = (int)(next(&r) % 10);
    p = next(&r), q = next(&r);
    switch (race) {
    case K_FOLK:
        if (how < 7) joined(folk[p % 20], folk2[q % 16], out, cap);
        else word_of(w, language, race, &r, 1, a, sizeof a), snprintf(out, (size_t)cap, "%s%s", a, folk2[q % 9]);
        return;
    case K_SYLVAN:
        if (how < 5) joined(sylvan[p % 10], sylvan2[q % 10], out, cap);
        else word_of(w, language, race, &r, 2 + how % 2, out, cap);
        return;
    case K_STOUT:
        word_of(w, language, race, &r, 1, a, sizeof a);
        if (how < 8) snprintf(out, (size_t)cap, "%s%s", a, stout[p % 10]);
        else {
            word_of(w, language, race, &r, 1, b, sizeof b);
            for (int k = 0; k < 6 && !strcmp(a, b); k++) word_of(w, language, race, &r, 1, b, sizeof b);
            snprintf(out, (size_t)cap, "%s %s", a, b);
        }
        return;
    case K_GRIM:
        snprintf(out, (size_t)cap, "%s%s", grim[p % 14], grim2[q % 10]);
        return;
    case K_ORC:
        word_of(w, language, race, &r, how < 4 ? 1 : 2, a, sizeof a);
        if (how < 4) snprintf(out, (size_t)cap, "%s%s", a, orc2[p % 8]);
        else if (how < 7) snprintf(out, (size_t)cap, "%s%s", orc[p % 8], a);
        else snprintf(out, (size_t)cap, "%s", a);
        return;
    case K_OGRE:
        if (how < 6) snprintf(out, (size_t)cap, "%s %s", ogre[p % 8], ogre2[q % 10]);
        else word_of(w, language, race, &r, 1, out, cap), twice(out, cap);
        return;
    case K_SKY:
        word_of(w, language, race, &r, how < 5 ? 1 : 2, a, sizeof a);
        if (how < 5) snprintf(out, (size_t)cap, "%s%s", a, sky[p % 8]);
        else snprintf(out, (size_t)cap, "%s%s", how < 8 ? "High " : "", a);
        return;
    default:
        word_of(w, language, race, &r, 1, a, sizeof a);
        if (how < 6) snprintf(out, (size_t)cap, "%s %s", a, mer[p % 8]);
        else snprintf(out, (size_t)cap, "%s", a), twice(out, cap);
        return;
    }
}

/* a kingdom's name, 19 letters at most; it reads well without an article */
void fw_realm_name(const FwWorld *w, uint32_t r, int race, int language, char *out, int cap)
{
    static const char *const end[FW_RACES][4] = {
        { "", "", "", "" }, { "shire", "mark", "land", "reach" }, { "avel", "ondel", "enwood", "aris" }, { "heim", "gard", "krath", "mount" },
        { "murk", "grot", "muck", "scrap" }, { "ghar", "mokh", "uk", "azh" }, { "land", "mound", "place", "lump" }, { "aile", " Heights", "essa", " Skies" }, { "nui", " Deeps", "mere", " Waters" },
    };
    char a[24];
    race = race > 0 && race < FW_RACES ? race : 1;
    word_of(w, language, race, &r, race == K_STOUT || race == K_GRIM || race == K_OGRE ? 1 : 1 + (int)(next(&r) % 2), a, sizeof a);
    {
        const char *e = end[race][next(&r) % 4];
        size_t n = strlen(a);
        /* two sounds that would run together become one */
        if (n > 1 && a[n - 1] == 'h' && !strcmp(e, "shire")) e = "mark";
        else if (n > 1 && (a[n - 1] == e[0] || (a[n - 1] == 'h' && e[0] == 's'))) a[n - 1] = 0;
        snprintf(out, (size_t)cap, "%s%s", a, e);
    }
}

void fw_creed_name(const FwWorld *w, uint32_t r, int god, int language, char *out, int cap)
{
    char word[20];
    fw_word(w, language, 0, r >> 3, 2, word, sizeof word);
    switch (r % 6) {
    case 0: snprintf(out, (size_t)cap, "The Way of %s", word); break;
    case 1: snprintf(out, (size_t)cap, "The Covenant of %s", fw_deity_name(w, god)); break;
    case 2: snprintf(out, (size_t)cap, "Church of %s", fw_deity_name(w, god)); break;
    case 3: snprintf(out, (size_t)cap, "The %s Faith", word); break;
    case 4: snprintf(out, (size_t)cap, "The House of %s", word); break;
    default: snprintf(out, (size_t)cap, "The Order of %s", word); break;
    }
}
