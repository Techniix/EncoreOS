# SPDX-License-Identifier: GPL-2.0-or-later
"""'vers' resource decoder (Inside Macintosh: Macintosh Toolbox
Essentials, 7-70). Layout: major (BCD u8), minor+bugfix (BCD nibbles),
stage (u8: 0x20 dev, 0x40 alpha, 0x60 beta, 0x80 final), non-release
revision (u8), region code (u16), short version (Str255), long version
(Str255)."""

from __future__ import annotations

from dataclasses import dataclass

STAGES = {0x20: "d", 0x40: "a", 0x60: "b", 0x80: ""}


def _bcd(b: int) -> int:
    return (b >> 4) * 10 + (b & 0x0F)


@dataclass(frozen=True)
class Version:
    major: int
    minor: int
    bugfix: int
    stage: str
    revision: int
    region: int
    short: str
    long: str

    @property
    def numeric(self) -> str:
        out = f"{self.major}.{self.minor}"
        if self.bugfix:
            out += f".{self.bugfix}"
        if self.stage:
            out += f"{self.stage}{self.revision}"
        return out


def parse_vers(raw: bytes) -> Version:
    if len(raw) < 7:
        raise ValueError("'vers' resource too short")
    major = _bcd(raw[0])
    minor, bugfix = raw[1] >> 4, raw[1] & 0x0F
    stage = STAGES.get(raw[2], "?")
    revision = _bcd(raw[3])
    region = int.from_bytes(raw[4:6], "big")
    slen = raw[6]
    short = raw[7:7 + slen].decode("mac_roman", "replace")
    lat = 7 + slen
    llen = raw[lat] if lat < len(raw) else 0
    long = raw[lat + 1:lat + 1 + llen].decode("mac_roman", "replace")
    return Version(major, minor, bugfix, stage, revision, region, short, long)
