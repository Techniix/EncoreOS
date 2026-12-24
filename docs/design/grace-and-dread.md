# Grace & Dread: a god game for EncoreOS

*Owner requests, 2026-12-20: a god simulator in the spirit of WorldBox,
as the showcase of native x86-64 applications; open source, Mac OS 9 in
look and behaviour; multiplayer a must-have, so built for it from the
start; as many of the genre's features as possible, and ideas from its
popular mods, while staying distinctly our own; evolving plagues,
disasters and powers through a "God Power" system without taking away
the god's control; benevolent acts that earn faith; peoples that lean
towards certain gods; a cooperative mode and a mode with a winner.*

Grace & Dread is original: its code, rules, names and pixel art are
EncoreOS's own (MIT). Nothing is taken from WorldBox (closed source) or
from its mods, which are built on WorldBox's own code; where a feature
answers the same wish, the design and the code are ours. All the art is
drawn by code (`render.c`), so every asset is reproducible.

Version 0.3 is in `apps/gracedread`: `sim.h`/`sim.c` (the rules and
creatures), `society.c` (towns, jobs, buildings, cultures, languages,
creeds, clans, kingdoms), `politics.c` (alliances, plots, armies,
outlaws, the Forsaken, eras), `names.c` (every name and text table),
`world.c` (worlds, descriptions, chronicle texts, saving), `render.c`
(the land, light, objects and interface), `art.c` (pictures of people,
creatures, buildings, trees, peaks and portraits), `present.c` (the map
through a native surface), `net.c` (network games), `main.c` (the Mac
OS 9 side).

## Version 0.3

*Owner request, 2026-12-20: cultures, languages, religions and
families; new powers and units; scheming; alliances; eras; armies and
chaos; barbarians and outlaws; betrayed followers turning on their god;
weapons and gear; professions, resources and town buildings (temples
above all); far more creatures; more ways to lead a people; more visual depth
and an interface that pops.* Done in five stages (`PROJECT.md`):

- **Society.** Twelve crafts, seven goods, eighteen buildings (shrine,
  temple and cathedral among them); cultures with tenets that split;
  languages whose syllables drift and name every person and place;
  creeds with doctrines, missionaries and schisms; clans and dynasties.
  Leading a people: a Prophet the god anoints, a Beacon its faithful
  gather at, Flatten Land, Grace that grows with followers.
- **Politics and chaos.** Alliances; plots (coups, assassinations,
  secession, holy wars, betrayal, union); armies with captains that
  march and besiege; outlaws and barbarian bands; the Forsaken, made
  when a god keeps striking its own faithful; eight ages of the world;
  ten World Laws; the Reckoning.
- **Creatures and gear.** 43 kinds (sixteen animals with habitats and a
  balanced food chain, twelve monsters, five great ones, caravans);
  weapons of six materials up to star metal from meteor craters, armour,
  named legendary weapons; 81 powers.
- **Seeing it.** Per-pixel light (hillshade, time of day, lamps, era
  tint), terraced cliffs, wandering coasts, textured ground, water with
  depth, ripples, surf and coral; upright buildings, trees and peaks
  sorted by depth, all casting shadows from the sun; day and night;
  snow, rain and clouds; people drawn from parts with their craft, gear
  and rank.
- **The interface.** The Inspector with painted portraits and a follow
  camera; nameplates; great events as alerts; History graphs; World
  Laws; shaded icons and help in the palette.

## The world

Four sizes (256x160 to 1024x640 tiles) from a seed: deep and shallow
sea, beaches, grassland, forest, swamp, hills, mountains, snow, ice,
lava, rock, ash and farmland, in six biomes (temperate, desert, tundra,
jungle, savanna, corrupted) set by latitude and wetness. Hills hold ore
and gold. Land changes on its own: fire spreads (faster in dry lands),
ash and rock regrow, rain puts out fires and greens the ground, acid
rain withers it, ice melts outside the tundra, lava cools, corruption
creeps.

## Life

| Kind | What it does |
|---|---|
| Four peoples: Folk, Sylvans, Stoutkin, Grimlings | Wander, found villages, farm, build huts, houses, halls, towers and shrines, gather food, wood, stone and gold, lay roads to their capital, send settlers by land and by boat |
| Persons | First and last names from their people's syllables; traits (strong, fast, wise, brave, greedy, peaceful, tough, lucky, giant) inherited from two parents with the odd new one; levels from kills; legends at level 7 |
| Kingdoms | Banners (two colours, eight patterns), a capital, a ruler who is succeeded by the eldest of the capital; diplomacy (war where borders touch, more likely between peoples and under a greedy ruler, peace from war weariness, alliances of one people); rebellion when far towns lose loyalty; conquest of near-empty towns held by enemy soldiers |
| Animals | Sheep and deer graze and breed; wolves and bears hunt them, and people when hungry |
| Monsters | Skeletons, zombies (their victims rise), demons (set fires; bred by corruption), Rimewalkers (freeze sea and land) |
| Great ones | Dragons (fly, breathe fire), Star Visitors (fly, beam), the Titan (one, led by its god: click to move, Option-click to stomp) |
| Things | Boats with settlers; tornadoes that lift and throw what they meet and grow over open sea; meteors and the Sunfall, which fall where they were aimed and leave craters, fire and fallout; volcanoes that erupt now and then |

## Powers

Forty-five, in six tabs of the palette, with four brush sizes:

| Tab | Powers |
|---|---|
| Land | Raise and lower land, water, sand, forest, lava, volcano, earthquake, six biome seeds (corruption among them) |
| Sky | Rain, acid rain, fire, lightning, tornado, meteor, the Sunfall |
| Fate | Plague, blessing, curse, madness, healing light, harvest bounty |
| Peoples | The four peoples, sheep, deer, wolves, bears |
| Monsters | Skeletons, zombies, demons, Rimewalkers, a dragon, Star Visitors, the Titan |
| Hands | Inspect, the divine magnet (pick creatures up, put them down elsewhere), erase |

## Faith: Grace and Dread

Every god (each player in a network game) earns two kinds of faith from
the peoples who see its hand:

- **Grace** from kindness: rain, forest, blessing, healing, a harvest
  bounty near a town (once in a while per town, so it cannot be farmed),
  and above all **answered prayers**. Towns in trouble pray: for rain and
  harvest (famine, fire), healing (plague), deliverance (monsters in
  town) or victory (a long war). A prayer shows as a column of light;
  answering it with a fitting power in time (smiting the monsters with
  lightning answers deliverance) gives much Grace and wins the town.
- **Dread** from wrath seen by a town: fire, meteors, quakes, plagues,
  curses, monsters loosed.
- **Patrons.** Every town worships at most one god, with a faith of 0 to
  100. Another god's kindness wears that faith down and converts the
  town when it runs out; a god's wrath on its own faithful shakes them.
  Devout towns raise a **shrine** that gives their god Grace; faith fades
  without one.
- **Leanings.** Each people takes to some families of powers more than
  others (`fw_affinity`): Folk love Life and rain, Sylvans the Storm,
  Stoutkin the Earth, Grimlings Fire and the Host, and Grimlings watch
  wrath on others in awe. Faith gained, prayers answered and shrine Grace
  are scaled by the leaning: from half to double. A god's **aspect** is
  the family it uses most, so its shrines give more among the peoples
  who love that family. This is what makes gods different without
  limiting any of them: the same world rewards a rain god among the Folk
  and a fire god among the Grimlings.

## Evolution: powers that grow

Using a family of powers builds **mastery**. With enough (40, 160, 480
uses) a god spends Grace or Dread (40, 150, 400) to evolve the family,
choosing one of two branches at each of three tiers. Wrathful branches
cost Dread, kind ones Grace. The Evolution window shows them all.

| Family | Tier 1 | Tier 2 | Tier 3 |
|---|---|---|---|
| Earth | Fault Lines / Gentle Hands | Living Peak / Deep Veins | Rift / Island Birth |
| Storm | Chain Bolts / Monsoon | Twin Funnels / Calm Eye | Tempest / Healing Rain |
| Fire | Wildfire / Purging Flame | Firestorm / Ember Seeds | Hellmouth / Forge Fire |
| Sky | Meteor Shower / Iron Star | Falling Sky / Star Gift | Second Sun / Clean Sun |
| Plague | Airborne / Waterborne | Virulent / Lingering | Risen Dead / Fever |
| Life | Birthright / Miracle Cure | Prophets / Creeping Curse | Golden Age / Discord |
| Host | Champions / Wild Hearts | Legions / Apex | Chosen People / Leviathan |

What each does is in `world.c` (`fw_evolution_text`) and in the window.
**Control is never taken away:** every base power is always there and
costs nothing; evolution only adds. In a sandbox world with **Almighty**
on, every evolution is free and a branch can be changed at any time.

## Plagues and disasters that evolve by themselves

- **Strains.** Every plague is a strain with a genome: how infectious,
  how deadly, how long, and genes (airborne, waterborne, carried by
  beasts, raises the dead, brings madness, resists cures). A god's Plague
  evolutions set the genome a strain starts with. Strains mutate as they
  spread; a child keeps its parent's kind of sickness and changes its
  look (the Black Cough becomes the Pale Cough). Immunity holds against a
  strain and its children unless the child shifted; immunity pressure
  makes shifts; a strain that is cured often tends to learn to resist
  cures. Crowded towns breed plagues of their own now and then. The wise
  recover sooner. The Chronicle tells of outbreaks, mutations that
  matter, strains that become endemic and strains that die out.
- **Disasters.** Tornadoes feed on open sea and grow; a volcano made by a
  god with Living Peak grows taller and hotter with each eruption.

## Ways to play

| Mode | |
|---|---|
| Sandbox | Every god for itself, no winner; Almighty may be on |
| Co-op | The players are one pantheon: they share Grace, Dread, mastery and evolutions |
| Ascension | Rival gods. The great powers rest between uses (a clock sweeps over a resting button; painted powers stay open for a moment once used). The first god whose faith holds 60% of the world's towns (at least six) for 2,000 ticks ascends and wins; the world goes on, the gods' powers stilled. Only the kings decide their wars |

The balance rests on a few rules: faith from kindness is limited per
town and time, answered prayers are worth most, wrath earns Dread but
loses the god its own faithful, leanings reward playing to a people,
and in Ascension the great powers rest.

## Mac OS 9 first

Menus: File (New World with size, seed, mode and Almighty; Open, Save,
Save As; Host, Join and Leave Network Game; Quit), World (pause,
speeds, zoom, map overlays for kingdoms, faith and plagues, the
minimap), Gods (Evolution, Chronicle, Kingdoms; Declare War and Make
Peace between two kingdoms chosen in the Kingdoms window), Brush. A
Platinum palette with tabs and buttons that press in; the Chronicle and
Kingdoms windows drawn in Geneva with QuickDraw; the Evolution window
of cards; Standard File for worlds (type `FwLd`, creator `EnFm`), which
open with a double-click. Keys: arrows scroll, = and - zoom, 1 to 4
pick the brush, Tab the next tab, K, F and L the overlays, M the
minimap, Space pauses, Command-drag moves the map.

## Built for multiplayer

Multiplayer is lockstep, as in RTS games: a world is far too large to
send each tick but cheap to simulate.

- **Deterministic rules.** Integer arithmetic only, random numbers from
  a hash of (seed, tick, place or creature), a fixed order of updates:
  the same world and commands give the same world after every tick, on
  any number of cores (`tests/simtest.c`).
- **Commands.** Every change a player makes (a power, an evolution, war
  and peace, the Titan, the magnet) is a command for a tick, never a
  direct edit; single player is the same path.
- **Snapshots and hashes.** A world travels as `fw_save`'s compact
  snapshot (tiles in runs), which is also the file format; a hash every
  64 ticks detects a desync (`tests/simtest.c` also checks that a loaded
  snapshot keeps step).
- **Network games** (`net.c`): TCP on the LAN, port 47250. The host is
  the clock and the relay; each joining player is told its number,
  which is its god. Up to eight gods.

## Speed: what x86-64 brings

The land runs on every core in bands; creatures decide in parallel from
the previous tick's world and act in creature order, so the result is
identical whatever the number of cores. The map is drawn on every core
too, at the screen's real resolution, into shared-memory buffers of a
**native surface**: EncoreOS's window server composes it into the Mac
window, so the world moves at full frame rate while Mac OS draws the
frame, palette and menus (without a surface it falls back to
`EncoreDrawPixels`). Particles (embers, smoke, rain, bolts, shock rings,
faith rising from towns, prayer light), screen shake and flashes live
only in the renderer, fed by the effects each tick reports, so they
never touch the rules. `tests/rendertest.c` draws a world to image files
to look at the art without EncoreOS.

## Version 1.0: Pantheon

*Owner decision, 2026-12-23: finish this version as a game of its own, an
homage to what inspired the modern Firmament (Techniix/Firmament, 3D and
huge, with RTS and tower defence) without being the same; more appeal and
features, a slightly better look rather than high definition, and
multiplayer that holds somebody's interest for a few hours.*

**The path.** The modern version is about watching a huge world and
commanding in it. This one is about *being a god among gods*, in a match
of an evening: you choose who you are, want something at every moment,
meet others who want it too, and it ends with a story to tell. No build
queues, no orders to armies: gods act on mortals, never as one.

What is there already (faith, prayers, evolution, plots, eras, plagues,
lockstep) stays; each part below gives it a reason.

| Part | What it adds to an evening |
| --- | --- |
| **Eight gods** | A gift that is always on, one signature power, a leaning towards a people: a different way to play each time |
| **Computer gods** | Rivals and partners in three strengths; they use the same commands as players, so every machine works them out alike and nothing more is sent |
| **Tasks** | Three at a time from a deck fitted to the world ("End the plague in Dunton", "Have a town of ours outlive an eruption"): something to do in every minute, and Glory for it |
| **World events** | Every few minutes something falls, wanders or wakes that all gods want or fear, announced to all: the reason to meet |
| **Matches** | A length, standings, a last act that makes the end tense, and a closing page with awards (the kindest, the most feared, the greatest liar) |
| **Between gods** | Pacts, gifts, betrayal with a price; signs on the map and chat |
| **Rifts** | The firmament is the vault of the sky; a rift is a crack in it. They open at night, so there is a rhythm: build by day, hold through the night. Waves go for shrines, towns and the faithful. Wrath cracks the sky more often. A god's power around a rift, or a hero sent into it, seals it and leaves a relic. Off, Rare, Nightly or Relentless |
| **Wards** | Defence done like a god: three for each god (a storm god's spire, an earth god's standing stones, a forest god's thorns). Neighbours combine: a spire beside a tide pool shocks everything in the water. The peoples add their own walls, towers and soldiers |

**Modes** (owner, 2026-12-23):

| Mode | |
| --- | --- |
| **Free Play** | The god simulator. One god, or All Gods: every power and ward at once. No winner, nothing locked; rifts, disasters and wars each have a switch |
| **The Long Night** | Alone or together against worse and worse ages and rifts; hold until dawn |
| **Trials** | About a dozen set challenges (save a plague town, rule by kindness alone); they teach the game as well |
| **Pantheon** | The match, against computer gods, friends or both |

**Glory** decides matches: from tasks, events, answered prayers, wonders
and faithful towns, so that one way of playing does not beat all others.
In Ascension, holding 60 % of the towns still wins at once.

Order of work: gods, tasks, events, Glory and matches in the rules, with
computer gods, tested without a screen by letting them play whole matches;
then lobby and what players do together; then first steps, look and sound.

## Next

**0.4, a high-definition look** (owner decision, 2026-12-20): the owner's
two concept pictures set the target. The engine learns to load art
packs (PNG sprite sheets and a description) and draws the land with
edge-matching 32-pixel tiles when zoomed in, the code-drawn art staying
for the zoomed-out view and as the fallback; the art is drawn for
EncoreOS from the concept pictures' style and palette (not cut from
them), so it can ship under the project's licence. Rivers and
waterfalls join the world rules.

Sounds; a floating palette window; player names and colours on
commands, chat, LAN game discovery, the host pausing everyone, joining
again after leaving; the magnet and Titan shown more clearly; more
balance passes from playing; per-person detail in Inspect windows.

### The lively world (2026-12-23)

| People | Home | Ways | Day | First people of |
| --- | --- | --- | --- | --- |
| Folk | plains, woods | good at everything, best at farming | up early, bed after dusk | Solenne |
| Sylvans | woods | woodland, long lives, few births | little sleep, song in the evening | Ysolde |
| Stoutkin | hills | miners; work until it is done | long shifts, then the tavern together | Brannoc |
| Grimlings | sand, swamp, grass | many and quick; dash and stop | sleep through the noon | Ombrine |
| Orcs | dry and open land | strong, poor farmers; a won fight is a prayer | short hard work, wrestling between | Kazmar |
| Ogres | heights, cold land | few and huge; eat for two and a half | naps, long suppers | Pim |
| Skyborn | heights | fly over anything; fragile, few | mornings of work, afternoons on the wind | Vorr |
| Merfolk | shores | swim; homes in the shallows, fish above all | song to the tide at dusk | Maren |

Old friends and old rivals (`fw_race_like`) weigh on wars and alliances:
Sylvans and Orcs, Stoutkin and Grimlings, Ogres and Skyborn do not get on.

A townsperson's day (`day_of_life`): to work, at work, carrying what was
made to where it is kept, rest, company in the evening, sleep at home.
Children play. The rules move everyone a tile at a time; the picture lets
them travel evenly and hop, each kind with a gait of its own, and needs no
network for it.

Buildings have the room their picture takes (`kRoom`), so none stands on
another; public buildings come once to a town, a second well and tavern
to a large one in another quarter; fields lie together; towns keep 21
tiles apart, so there is country between them.

### Towns, borders and temperaments (2026-12-23, evening)

`plan.c` lays towns out. A plan follows from the people (five styles: straight
streets, close blocks, crooked lanes, terraces between avenues, rings) and one
of eight variants picked by the town's place. It marks the square, streets,
lots and gardens within 13 tiles; `site` scores every tile of it for a
building: homes from the middle outwards on lots, public buildings round the
square, workshops across the town from the fields, mill and barn by the
fields, a fishery or lighthouse by the dock. `plan_path` finds the cheapest
way from a new door to the square, preferring what is paved, then what is
planned to be. Fields are strips of four by three; a city's lie beyond its
wall. Large towns and capitals wall themselves in, one whole side at a time,
with gates on the roads and towers at the corners; a capital by water digs a
moat (river tiles, which roads bridge).

Homes grow from hut to house to manor, halls to keeps. Each people has its own
architecture (`art/tools/towns.py`), roofs always in the kingdom's colour. The
gods are told by an emblem on a shield before a town's name; in a match the
border has the god's colour too.

A town may only be founded `settle_gap` tiles from others: 31 between towns of
one people, 36 between strangers, 44 to 52 between peoples who dislike each
other. If their towns are close all the same, they warn each other
(`EV_BORDER`), guards fight trespassers, and war becomes likelier the closer
they are.

In the picture a person leans from foot to foot, turns like a card, breathes,
and has one of ten temperaments (steady, cheerful, slow and thoughtful, proud,
a dreamer, restless, always dancing, a joker, a grumbler, everyone's friend),
dealt in different shares to each people. Two who talk face each other and
take turns. Blows make one lunge and the other reel (`FX_BLOW`), and the
fallen lie where they fell for three seconds (`FX_FALL`).
