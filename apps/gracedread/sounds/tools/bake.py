#!/usr/bin/env python3
"""Bakes Grace & Dread's effects and background sounds.

Each effect is laid together from recordings (see ../README.md for where they
come from) and from what tones.c works out, given a little room, made as loud
as it should be, and written to ../NAME-TAKE.ogg; ../bank.h lists them for
bank.c.

    cc -O2 -o tones tones.c -lm && mkdir raw && ./tones raw
    python3 bake.py --oculus Meta-open-sound/corpora/oculus-audio-pack/ogg \\
        --kenney FOLDER_WITH_THE_KENNEY_PACKS --raw raw

Needs numpy, scipy, soundfile and ffmpeg.

SPDX-License-Identifier: MIT
"""
import argparse
import math
import pathlib
import subprocess
import tempfile

import numpy as np
import scipy.signal as sig
import soundfile as sf

RATE = 44100

# name: (mean loudness of its loudest quarter second in dB, room 0..1, takes);
# a take is a list of layers: (source, gain dB, start in s, speed, longest s)
# sources: s: worked out, k: Kenney, otherwise the Oculus Audio Pack
SOUNDS = {
    # the desk: buttons, pages, talk
    "TICK": (-30, .05, [["UIClick_WoodOpen_OS_01"]]),
    "NO": (-26, .05, [["UIAlert_WoodError_OS_01"]]),
    "PAGE": (-27, .08, [["k:bookFlip1"], ["k:bookFlip2"], ["k:bookFlip3"]]),
    "TALK": (-30, .1, [["s:TALK"]]),
    "COIN": (-28, .15, [["k:handleCoins"], ["k:handleCoins2"]]),
    # powers
    "WARD": (-20, .35, [["s:WARD", ("k:impactMining_000", -4, 0, .7)], ["s:WARD", ("k:impactMining_002", -4, 0, .65)]]),
    "KIND": (-24, .5, [["s:KIND", ("UIClick_MagicalConfirm_OS_01", -6, .05)]]),
    "BOOM": (-14, .5, [["s:BOOM", ("k:impactSoft_heavy_000", 0, 0, .5), ("WOODImpt_LargeWoodDrop_OS_01", -3, .08, .55)],
                       ["s:BOOM2", ("k:impactSoft_heavy_002", 0, 0, .45), ("WOODImpt_LargeWoodDrop_OS_01", -4, .12, .48)],
                       [("s:BOOM", 0, 0, .85), ("k:impactMining_004", -2, 0, .4), ("k:impactPlank_medium_002", -6, .2, .5)]]),
    "THUNDER": (-15, .7, [["s:THUNDER", ("k:impactPlank_medium_000", -3, 0, .6)], ["s:THUNDER2", ("k:impactPlank_medium_003", -4, .1, .5)],
                          [("s:THUNDER2", 0, 0, .82)]]),
    "WAVE": (-15, .4, [["s:WAVE", ("WATRWave_OceanWaves_LOOP_01", 2, 0, .8, 4)]]),
    "SPLASH": (-26, .15, [["s:SPLASH", ("BOATRow_RowboatOarRowing_OS_01", 2)], ["s:SPLASH", ("BOATRow_RowboatOarRowing_OS_03", 2)],
                          [("s:SPLASH", 0, 0, 1.2), ("BOATRow_RowboatOarRowing_OS_04", 2)]]),
    "MAGIC": (-22, .4, [["MAGSpel_MagicSpell_OS_01"], ["MAGSpel_MagicSpell_OS_02"]]),
    "EVOLVE": (-24, .4, [["UIMisc_Powerup_OS_01", ("s:KIND", -8, .1)], ["UIMisc_Powerup_OS_02", ("s:KIND", -8, .1)]]),
    # what comes from below
    "OMEN": (-20, .8, [["s:OMEN", ("DSGNDron_DroneCreepy_OS_01", -6, 0, 1, 4)], ["s:OMEN", ("DSGNDron_DroneCreepy_OS_02", -6, 0, 1, 4)]]),
    "RIFT": (-15, .7, [["s:RIFT", ("DSGNImpt_ImpactCreepyReverb_OS_01", -2, .1), ("CREAMnstr_CreatureCreepyReverb_OS_01", -8, .7)],
                       ["s:RIFT", ("DSGNImpt_ImpactCreepyReverb_OS_02", -2, .1), ("CREAMnstr_CreatureCreepyReverb_OS_02", -8, .7)]]),
    "SEALED": (-18, .6, [["s:SEALED", ("DOORMetl_HatchClose_OS_01", -6, .4, .7)]]),
    "HEART": (-21, .3, [["s:HEART"]]),
    "TAKEN": (-21, .7, [["s:TAKEN", ("VOXWhsp_WhispersCreepyReverb_OS_01", -5, .2, 1, 4)]]),
    "ROAR": (-20, .45, [["CREAMnstr_CreatureCreepy_OS_01"], ["CREAMnstr_CreatureCreepy_OS_02"], ["CREAMnstr_CreatureCreepy_OS_03"],
                        [("CREAHmn_OgreLaugh_OS_01", 0, 0, .85)], [("CREAHmn_TrollLaugh_OS_02", 0, 0, .9)]]),
    "BEASTFALL": (-23, .35, [["CREAHmn_OgreDeath_OS_01"], ["CREAHmn_TrollDeath_OS_01"], ["CREAHmn_OgreDeath_OS_03"], ["CREAHmn_TrollDeath_OS_02"]]),
    "GIANT": (-18, .6, [[("CREAHmn_GiantEffort_OS_01", 0, 0, .75), ("s:BOOM2", -8, .1)], [("CREAHmn_GiantLaugh_OS_02", 0, 0, .75)]]),
    # what the world is told
    "PRAYER": (-27, .6, [["s:PRAYER"], [("s:PRAYER", 0, 0, 1.122)], [("s:PRAYER", 0, 0, .891)]]),
    "HORN": (-20, .7, [["s:HORN"], [("s:HORN", 0, 0, .891)]]),
    "OLD": (-20, .8, [["s:OLD", ("k:impactBell_heavy_001", -10, .5, .5)]]),
    "SAINT": (-22, .7, [["s:SAINT", ("UIMisc_BelltreeUp_OS_01", -8, .6)]]),
    "JOINT": (-18, .6, [["s:JOINT", ("MUSCStngr_LevelUpOrchestral_OS_02", -2, .1)]]),
    "ERA": (-20, .4, [["MUSCStngr_LevelUpOrchestral_OS_01"]]),
    "WON": (-17, .3, [["MUSCStngr_VictoryOrchestral_OS_01"]]),
    "LOST": (-18, .3, [["MUSCStngr_LossOrchestral_OS_01"]]),
    "DAWN": (-27, .3, [["AMBForst_ForestBirds_OS_01"], ["AMBForst_ForestBirds_OS_02"], ["AMBForst_ForestBirds_OS_03"]]),
    "DUSK": (-24, .8, [["s:DUSK", ("k:impactBell_heavy_000", -8, 0, .6)]]),
    # daily life, small and near
    "BLADE": (-25, .2, [["WEAPSwrd_SwordClash_OS_01"], ["WEAPSwrd_Sword_OS_01"], ["WEAPSwrd_Sword_OS_02"], ["k:impactMetal_medium_000"],
                        ["k:impactMetal_medium_002"], ["WEAPSwrd_SwordScrape_OS_01"]]),
    "HIT": (-27, .15, [["k:impactPunch_medium_000"], ["k:impactPunch_medium_001"], ["k:impactPunch_medium_003"], ["FGHTImpt_PunchRegular_OS_02"]]),
    "FALL": (-28, .25, [["VOXMale_Male01Hurt_OS_01"], ["VOXFem_Female01Hurt_OS_02"], ["VOXMale_Male02Hurt_OS_01"], ["VOXFem_Female02Hurt_OS_01"], ["VOXMale_Male01Hurt_OS_03"]]),
    "HAMMER": (-28, .2, [["k:impactWood_medium_000", ("k:impactWood_medium_001", 0, .32), ("k:impactWood_medium_002", 0, .66)],
                         ["k:impactWood_heavy_001", ("k:impactWood_medium_003", 0, .4)], ["k:impactPlank_medium_001", ("k:impactPlank_medium_004", -2, .35)]]),
    "SAW": (-31, .2, [[("TOOLHand_WoodCutSaw_OS_01", 0, 0, 1, 2.5)]]),
    "AXE": (-27, .3, [["k:chop"], [("WEAPAxe_WoodCutAxe_OS_01", 0, 0, 1, 2.6)]]),
    "ANVIL": (-28, .35, [[("METLImpt_HammerAnvilAmbient_OS_01", 0, 0, 1, 2.6)], ["METLImpt_HammerAnvil_OS_01"]]),
    "PICK": (-28, .3, [["k:impactMining_001"], ["k:impactMining_003"]]),
    "SHEEP": (-29, .2, [["ANMLFarm_Sheep_OS_01"], ["ANMLFarm_Sheep_OS_02"]]),
    "PIG": (-31, .2, [["ANMLFarm_PigSqueal_OS_01"], ["ANMLFarm_PigSqueal_OS_02"]]),
    "HORSE": (-29, .25, [["ANMLHors_HorseNeigh_OS_01"], ["ANMLHors_HorseNeighAmbient_OS_01"]]),
    "HOUND": (-29, .25, [["ANMLDog_DogBark_OS_01"], ["ANMLDog_DogBark_OS_02"], ["ANMLDog_DogAttention_OS_01"]]),
    "FOWL": (-31, .2, [["BIRDFowl_Chicken_OS_01"], ["BIRDFowl_Duck_OS_01"]]),
    "DOOR": (-31, .2, [["k:doorOpen_1"], ["k:doorClose_2"], ["k:creak2"]]),
}
# the background, loops of two channels: (source, mean loudness in dB[, calls
# laid over it here and there, how many, and what lies below this many Hz
# taken out of them])
BEDS = {
    "BIRDS": ("WINDVege_LightWindTreesBirds_LOOP_01", -33, "AMBForst_ForestBirds_OS_0", 7, 1200),
    "WOODS": ("AMBForst_Forest_LOOP_01", -32, "AMBForst_ForestBirds_OS_0", 12, 500),
    "NIGHT": ("AMBForst_Night_LOOP_01", -34),
    "SEA": ("WATRWave_OceanWaves_LOOP_01", -31),
    "BROOK": ("WATRFlow_CreekInWoods_LOOP_01", -34),
    "FARM": ("AMBFarm_FarmGeneric_LOOP_01", -33),
    "TOWN": ("CRWDConv_Restaurant_LOOP_01", -35),
    "RAIN": ("RAINVege_ForestRain_LOOP_01", -31),
    "WIND": ("s:WIND", -31),
    "FIRE": ("s:FIRE", -30),
    "BELOW": ("DSGNDron_DroneCreepy_OS_02", -32),
}

ap = argparse.ArgumentParser()
ap.add_argument("--oculus", type=pathlib.Path, required=True)
ap.add_argument("--kenney", type=pathlib.Path, required=True)
ap.add_argument("--raw", type=pathlib.Path, required=True)
A = ap.parse_args()
OUT = pathlib.Path(__file__).resolve().parent.parent
KENNEY = {p.stem.lower().replace("_", ""): p for p in A.kenney.rglob("*.ogg")}


def load(src):
    if src.startswith("s:"):
        x, r = np.fromfile(A.raw / (src[2:] + ".raw"), "<i2").astype(np.float32)[:, None] / 32768, 22050
    else:
        p = KENNEY[src[2:].lower().replace("_", "")] if src.startswith("k:") else A.oculus / (src + ".ogg")
        x, r = sf.read(p, dtype="float32", always_2d=True)
    return x, r


def at_rate(x, r, speed=1.0):
    a, b = round(RATE / 100), round(r * speed / 100)
    return sig.resample_poly(x, a, b, axis=0).astype(np.float32)


def room(x, wet, rng=np.random.default_rng(5)):
    """a small stone hall: early echoes, then noise that dies away and dulls"""
    if wet <= 0:
        return x
    n = int(RATE * (.35 + 1.5 * wet))
    t = np.arange(n) / RATE
    ir = rng.standard_normal(n) * np.exp(-t * (7 - 3.6 * wet)) * np.minimum(1, t / .012)
    b, a = sig.butter(1, 3600 / (RATE / 2))
    ir = sig.lfilter(b, a, ir)
    for d, g in ((.011, .5), (.019, .4), (.031, .32), (.047, .25)):
        ir[int(d * RATE)] += g * 6
    ir /= math.sqrt((ir ** 2).sum())
    tail = sig.fftconvolve(x, ir)
    y = np.concatenate([x, np.zeros(n - 1, np.float32)])
    return y + tail * wet * .55


def bite(x):
    """overtones for small loudspeakers, which have nothing below 200 Hz: the
    low part driven hard, what that makes above it laid over the whole"""
    b, a = sig.butter(2, 260 / (RATE / 2))
    low = sig.filtfilt(b, a, x)
    y = np.tanh(low / (abs(low).max() + 1e-9) * 5 + .6) - math.tanh(.6)
    y = sig.lfilter(*sig.butter(2, [170 / (RATE / 2), 1500 / (RATE / 2)], "band"), y)
    return x + y * math.sqrt((x ** 2).max()) / (abs(y).max() + 1e-9) * .8


def loudest(x, sec=.25):
    m = np.convolve(x ** 2, np.ones(int(RATE * sec)) / int(RATE * sec), "same") if len(x) > RATE * sec else np.array([(x ** 2).mean()])
    return math.sqrt(m.max()) + 1e-9


def write(path, x, q):
    with tempfile.NamedTemporaryFile(suffix=".wav") as f:
        sf.write(f.name, x, RATE, subtype="FLOAT")
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", f.name, "-map_metadata", "-1", "-c:a", "libvorbis", "-q:a", str(q), str(path)], check=True)


for old in OUT.glob("*.ogg"):
    old.unlink()
rows = []
for name, (level, wet, takes) in SOUNDS.items():
    for k, layers in enumerate(takes):
        mix = np.zeros(1, np.float32)
        for layer in layers:
            src, gain, start, speed, longest = (tuple(layer) if isinstance(layer, tuple) else (layer,)) + (None, 0, 0, 1, 12)[len(layer) if isinstance(layer, tuple) else 1:]
            x, r = load(src)
            x = at_rate(x.mean(1), r, speed)[: int(longest * RATE)]
            loud = np.flatnonzero(abs(x) > .004)
            x = x[max(0, loud[0] - 60): loud[-1] + 400] if len(loud) else x
            x = x / loudest(x) * 10 ** (gain / 20)
            fade = min(len(x) // 3, 1500)
            x[-fade:] *= np.linspace(1, 0, fade)
            s = int(start * RATE)
            if len(mix) < s + len(x):
                mix = np.pad(mix, (0, s + len(x) - len(mix)))
            mix[s: s + len(x)] += x
        y = room(mix, wet)
        if name in ("HEART", "PICK") or (name == "HIT" and k == 3):
            y = bite(y)
        y = y / loudest(y) * 10 ** (level / 20)
        y = np.tanh(y / .8) * .8                           # no peak beyond what fits
        keep = np.flatnonzero(abs(y) > 10 ** (level / 20) * .012)
        y = y[: keep[-1] + 1]
        fade = min(len(y) // 4, 6000)
        y[-fade:] *= np.linspace(1, 0, fade)
        file = f"{name.lower()}-{k + 1}.ogg"
        write(OUT / file, y, 1)
        rows.append((name, file, len(y) / RATE, 20 * math.log10(abs(y).max())))
for name, (src, level, *calls) in BEDS.items():
    x, r = load(src)
    x = at_rate(x, r)[: 62 * RATE]
    if calls:
        rng = np.random.default_rng(11)
        x = np.repeat(x, 2, 1) if x.shape[1] == 1 else x
        x = x / math.sqrt((x ** 2).mean()) * .18
        cut = sig.butter(3, calls[2] / (RATE / 2), "high")
        for k in range(calls[1]):
            y, r = load(f"{calls[0]}{k % 3 + 1}")
            y = sig.lfilter(*cut, at_rate(y.mean(1), r, float(rng.uniform(.9, 1.12))))
            fade = min(len(y) // 4, 9000)
            y[:fade] *= np.linspace(0, 1, fade)
            y[-fade:] *= np.linspace(1, 0, fade)
            y = y / loudest(y) * rng.uniform(.5, 1.25)
            pan, at = rng.uniform(.15, .85), int((k + rng.uniform(0, .6)) / calls[1] * (len(x) - len(y)))
            x[at: at + len(y), 0] += y * math.sqrt(1 - pan)
            x[at: at + len(y), 1] += y * math.sqrt(pan)
    if x.shape[1] == 1:                                    # two ears: the same loop, half of it later
        x = np.concatenate([x, np.roll(x, len(x) // 2, 0)], 1)
    n = RATE                                               # the end is laid over the beginning
    ramp = np.sqrt(np.linspace(0, 1, n))[:, None]
    x[:n] = x[:n] * ramp + x[-n:] * ramp[::-1]
    x = x[:-n][: 60 * RATE] if len(x) < 62 * RATE else np.concatenate([x[60 * RATE - n: 60 * RATE] * ramp[::-1] + x[:n] * ramp, x[n: 60 * RATE - n]])
    x = x / math.sqrt((x ** 2).mean() + 1e-12) * 10 ** (level / 20)
    x = np.tanh(x / .5) * .5
    file = f"bed-{name.lower()}.ogg"
    write(OUT / file, x, 0)
    rows.append(("BED_" + name, file, len(x) / RATE, 20 * math.log10(abs(x).max())))
with open(OUT / "bank.h", "w") as f:
    f.write("/* made by tools/bake.py: NAME(name, takes), SOUND(name, take, file) and BED(name, file) */\n")
    for name, (_, _, takes) in SOUNDS.items():
        f.write(f"NAME({name}, {len(takes)})\n")
    for name, file, *_ in rows:
        f.write(f'BED({name[4:]}, "{file}")\n' if name.startswith("BED_") else f'SOUND({name}, {file.split("-")[1][:-4]}, "{file}")\n')
for r in rows:
    print("%-14s %-18s %5.1f s  peak %5.1f dB" % r)
