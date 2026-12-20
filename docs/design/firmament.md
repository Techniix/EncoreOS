# Firmament: a god game for EncoreOS

*Owner request, 2026-12-20: a god simulator in the spirit of WorldBox,
as the showcase of native x86-64 applications; open source, Mac OS 9 in
look and behaviour, multiplayer a must-have later, so built for it from
the start.*

Firmament is original: its code, rules, names and pixel art are
EncoreOS's own (MIT). Nothing is taken from WorldBox (closed source) or
from its mods, which are built on WorldBox's own code. Its art is drawn
by code (`apps/firmament/art.c`), like EncoreOS's icons, so every asset
is reproducible.

## The game

A world of a few hundred by a few hundred tiles: ocean, beaches,
grassland, forest, hills, mountains and snow, made from a seed. The
player is its god and has no units of their own, only powers:

| Group | Powers |
|---|---|
| Land | Raise land, lower land, plant forest, water, lava |
| Weather and wrath | Rain (puts out fire, greens the land), fire, lightning, meteor |
| Life | Four peoples (Folk, Sylvans, Stoutkin, Grimlings), sheep, wolves |
| Tools | Inspect (what is here), brush size |

People wander, settle, found villages, farm and build houses; a village
that grows sends settlers to found another, villages of one people form
a kingdom with a colour, and kingdoms of different peoples fight where
they meet. Fire spreads through grass and forest and burns houses; lava
burns and cools into rock; land regrows. The world runs on its own; the
player shapes it.

## Mac OS 9 first

Menus (File with New World, Open, Save, Save As, Quit; World with
Pause, speeds, zoom and the kingdom map; Powers; Brush), a Platinum
toolbar of powers in the window, Standard File for worlds, the About
box, Command keys, the default Apple menu items. A world is a document
(type `FwLd`, creator `EnFm`) that opens with a double-click.

## Built for multiplayer

Multiplayer will be lockstep, as in RTS games, because a world is far
too large to send each tick but cheap to simulate:

- **Deterministic simulation.** Integer arithmetic only (no floating
  point in the rules), random numbers from a hash of (seed, tick, place
  or creature), a fixed order of updates. Two machines with the same
  world and the same commands have the same world after every tick, on
  any number of cores.
- **Commands.** Every change a player makes is a command (power, place,
  brush, player, tick) applied at a tick boundary, never a direct edit.
  Single player is the same path with one player.
- **Ticks.** The world advances in fixed ticks (10 a second at normal
  speed); drawing is separate and may be slower or faster.
- **Snapshots and hashes.** A saved world is the whole state, so a
  joining player gets the current snapshot; a hash of the state every
  few ticks detects a desync.

Built (2026-12-20, `net.c`): lockstep over TCP on the LAN, port 47250,
the host being the clock and the relay (see `net.h`). Later, in order: (one machine hosts; the
host's tick schedule is the clock; commands are sent for tick N+k),
player colours on commands, chat, then over the internet. Gods may
compete (powers limited by mana) or cooperate.

## Speed: what x86-64 brings

The tile rules run on every core in horizontal bands; creatures decide
in parallel from the previous tick's world and their decisions are
applied in creature order, which keeps the result identical whatever
the number of cores. Drawing is in the program's own memory, then
`EncoreDrawPixels` (a GPU surface is a later step). The status line
shows creatures, villages, ticks a second and cores used.
