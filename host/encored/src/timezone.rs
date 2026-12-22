// SPDX-License-Identifier: GPL-2.0-or-later
//! The PC's time zone, kept in step with Mac OS's Date & Time control
//! panel (PROJECT.md: "Date & Time made real").
//!
//! Mac OS keeps where the computer is as a MachineLocation (Inside
//! Macintosh: Operating System Utilities, "Location Manager"): latitude
//! and longitude as Fract values (fractions of 90 degrees; north and east
//! positive) and gmtDelta, the offset from GMT in seconds in the low
//! three bytes, with the high byte's top bit set while daylight saving is
//! in effect. Choosing a city in Date & Time ("Set Time Zone...") writes
//! it. Linux keeps a tz database zone name (/etc/localtime).
//!
//! Mac to PC: when the Mac's location is a zone's principal city (within
//! about 60 km: Date & Time's cities are mostly those), that zone, even
//! if its offset differs from the Mac's (Mac OS 9's city list keeps the
//! rules of 2001; British Columbia, for one, has changed since). Else the
//! zone of tzdata's zone1970.tab whose principal city is nearest, among
//! the zones whose offset now is the Mac's, then those an hour off (Mac
//! OS 9's idea of daylight saving may lag); the nearest of all when none
//! has it. Mac OS is then told the zone's real offset.
//! PC to Mac: the zone's principal city's coordinates and its offset now.
//!
//! The place Mac OS chose is kept, too ("time-place"), and given back
//! exactly at the next start: a city that shares its zone with a larger one
//! stays the person's city, and Mac OS 9.2.2's network time calls a zone
//! "not valid" unless the place is one of its own cities to the last bit
//! (tzdata puts Chicago a few kilometres from where Mac OS does).
//!
//! The zone is kept as the "time-zone" setting; the initramfs links
//! /etc/localtime to it before the system starts (iso/init) and encored
//! re-links it when it changes. Linux reads /etc/localtime again on its
//! own, so every program (encored's mac_now included) follows at once.

use crate::within::Within;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone, PartialEq)]
pub struct Zone {
    pub name: String,
    pub lat: f64,
    pub lon: f64,
}

/// "+4230+00131" or "+404251-0740023" (degrees, minutes[, seconds]).
fn coords(s: &str) -> Option<(f64, f64)> {
    let b = s.as_bytes();
    let split = b.iter().skip(1).position(|&c| c == b'+' || c == b'-')? + 1;
    let part = |p: &str, degdigits: usize| -> Option<f64> {
        let sign = if p.starts_with('-') { -1.0 } else { 1.0 };
        let d = &p[1..];
        if d.len() < degdigits + 2 || !d.bytes().all(|c| c.is_ascii_digit()) {
            return None;
        }
        let deg: f64 = d[..degdigits].parse().ok()?;
        let min: f64 = d[degdigits..degdigits + 2].parse().ok()?;
        let sec: f64 = if d.len() >= degdigits + 4 { d[degdigits + 2..degdigits + 4].parse().ok()? } else { 0.0 };
        Some(sign * (deg + min / 60.0 + sec / 3600.0))
    };
    Some((part(&s[..split], 2)?, part(&s[split..], 3)?))
}

/// The "time-place" setting: the zone, then the place's latitude and
/// longitude as Mac OS keeps them (Fract bits, hexadecimal).
pub fn place_text(zone: &str, lat: u32, lon: u32) -> String {
    format!("{zone} {lat:08x} {lon:08x}")
}

/// The place kept for this zone; None when the zone was changed elsewhere.
pub fn place_in(text: &str, zone: &str) -> Option<(u32, u32)> {
    let mut f = text.split(' ');
    if f.next()? != zone {
        return None;
    }
    let mut n = || u32::from_str_radix(f.next()?, 16).ok();
    Some((n()?, n()?))
}

/// The zones of zone1970.tab (one per region with its own clock history).
pub fn zones(zoneinfo: &Path) -> Vec<Zone> {
    let Ok(text) = std::fs::read_to_string(zoneinfo.join("zone1970.tab")) else { return Vec::new() };
    text.lines()
        .filter(|l| !l.starts_with('#'))
        .filter_map(|l| {
            let f: Vec<&str> = l.split('\t').collect();
            let (lat, lon) = coords(f.get(1)?)?;
            Some(Zone { name: f.get(2)?.to_string(), lat, lon })
        })
        .collect()
}

/// A zone name that can only name a file under zoneinfo.
pub fn valid_name(name: &str) -> bool {
    !name.is_empty() && name.len() <= 64 && !name.starts_with('/')
        && name.split('/').all(|p| !p.is_empty() && p != "." && p != "..")
        && name.bytes().all(|c| c.is_ascii_alphanumeric() || b"/_-+".contains(&c))
}

/// The zone's offset from UTC now, in seconds east (from the zone file,
/// through the C library, in a child so encored's own TZ is untouched).
pub fn offset_now(zoneinfo: &Path, zone: &str) -> Option<i64> {
    offset_at(zoneinfo, zone, None)
}

/// The zone's standard (winter) offset: the smaller of mid-January's and
/// mid-July's this year, so either hemisphere's summer time is left out.
pub fn std_offset(zoneinfo: &Path, zone: &str) -> Option<i64> {
    let now = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).ok()?.as_secs() as i64;
    let year_start = now - now % (365 * 86400);
    let jan = offset_at(zoneinfo, zone, Some(year_start + 15 * 86400))?;
    let jul = offset_at(zoneinfo, zone, Some(year_start + 196 * 86400))?;
    Some(jan.min(jul))
}

fn offset_at(zoneinfo: &Path, zone: &str, at: Option<i64>) -> Option<i64> {
    if !valid_name(zone) || !zoneinfo.join(zone).is_file() {
        return None;
    }
    let mut cmd = std::process::Command::new("date");
    if let Some(t) = at {
        cmd.arg("-d").arg(format!("@{t}"));
    }
    let out = cmd
        .arg("+%z")
        .env("TZ", format!(":{}", zoneinfo.join(zone).display()))
        .output_within(10)
        .ok()?;
    let s = String::from_utf8_lossy(&out.stdout);
    let s = s.trim();
    if s.len() != 5 {
        return None;
    }
    let sign = if s.starts_with('-') { -1 } else { 1 };
    let h: i64 = s[1..3].parse().ok()?;
    let m: i64 = s[3..5].parse().ok()?;
    Some(sign * (h * 3600 + m * 60))
}

fn distance(a: (f64, f64), b: (f64, f64)) -> f64 {
    let (la1, lo1, la2, lo2) = (a.0.to_radians(), a.1.to_radians(), b.0.to_radians(), b.1.to_radians());
    let h = ((la2 - la1) / 2.0).sin().powi(2) + la1.cos() * la2.cos() * ((lo2 - lo1) / 2.0).sin().powi(2);
    2.0 * h.sqrt().asin()
}

/// The zone for a place and an offset (seconds east), as described above.
/// `offset` gives a zone's offset now (a lookup in tests).
pub fn pick(zones: &[Zone], lat: f64, lon: f64, gmt: i64, offset: &dyn Fn(&str) -> Option<i64>) -> Option<String> {
    let d = |z: &Zone| distance((lat, lon), (z.lat, z.lon));
    let mut by_dist: Vec<&Zone> = zones.iter().collect();
    by_dist.sort_by(|a, b| d(a).partial_cmp(&d(b)).unwrap());
    // the city itself (0.0095 rad is about 60 km)
    if let Some(z) = by_dist.first().filter(|z| d(z) < 0.0095) {
        return Some(z.name.clone());
    }
    // offsets only for the nearest few (each check runs `date`): the
    // nearest with exactly the Mac's offset, else one an hour off
    let near: Vec<(&Zone, Option<i64>)> = by_dist.iter().take(24).map(|z| (*z, offset(&z.name))).collect();
    near.iter()
        .find(|(_, o)| *o == Some(gmt))
        .or_else(|| near.iter().find(|(_, o)| matches!(o, Some(o) if (o - gmt).abs() == 3600)))
        .map(|(z, _)| z.name.clone())
        .or_else(|| by_dist.first().map(|z| z.name.clone()))
}

/// MachineLocation fields from and to degrees and seconds.
pub fn fract_to_degrees(f: i32) -> f64 {
    f as f64 / (1u32 << 30) as f64 * 90.0
}
pub fn degrees_to_fract(d: f64) -> i32 {
    (d / 90.0 * (1u32 << 30) as f64).round().clamp(i32::MIN as f64, i32::MAX as f64) as i32
}
/// gmtDelta: signed seconds in the low 24 bits
pub fn gmt_delta_seconds(raw: u32) -> i64 {
    let v = (raw & 0x00ff_ffff) as i32;
    (if v & 0x0080_0000 != 0 { v - 0x0100_0000 } else { v }) as i64
}
pub fn gmt_delta_raw(seconds: i64, dst: bool) -> u32 {
    (seconds as i32 as u32 & 0x00ff_ffff) | if dst { 0x8000_0000 } else { 0 }
}

/// The zone /etc/localtime names now ("Etc/UTC" when it names none).
pub fn current(localtime: &Path) -> String {
    std::fs::read_link(localtime)
        .ok()
        .and_then(|t| {
            let s = t.to_string_lossy().to_string();
            s.find("zoneinfo/").map(|i| s[i + 9..].to_string())
        })
        .filter(|z| valid_name(z))
        .unwrap_or_else(|| "Etc/UTC".into())
}

/// Point /etc/localtime at the zone (a new link renamed over the old one).
pub fn apply(localtime: &Path, zoneinfo: &Path, zone: &str) -> std::io::Result<()> {
    if !valid_name(zone) || !zoneinfo.join(zone).is_file() {
        return Err(std::io::Error::new(std::io::ErrorKind::InvalidInput, "no such time zone"));
    }
    let tmp = localtime.with_extension("encoreos-new");
    let _ = std::fs::remove_file(&tmp);
    std::os::unix::fs::symlink(zoneinfo.join(zone), &tmp)?;
    std::fs::rename(&tmp, localtime)?;
    // /etc/timezone too, for programs that read the name from there
    if let Some(dir) = localtime.parent() {
        let _ = std::fs::write(dir.join("timezone"), format!("{zone}\n"));
    }
    Ok(())
}

/// Where the zone files and /etc/localtime are (stand-ins in tests).
pub fn paths() -> (PathBuf, PathBuf) {
    let zi = std::env::var_os("ENCORED_ZONEINFO").map(PathBuf::from).unwrap_or_else(|| "/usr/share/zoneinfo".into());
    let lt = std::env::var_os("ENCORED_LOCALTIME").map(PathBuf::from).unwrap_or_else(|| "/etc/localtime".into());
    (zi, lt)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn table() -> Vec<Zone> {
        let z = |n: &str, c: &str| { let (lat, lon) = coords(c).unwrap(); Zone { name: n.into(), lat, lon } };
        vec![z("America/New_York", "+404251-0740023"), z("America/Chicago", "+415100-0873900"),
             z("America/Toronto", "+4339-07923"), z("America/Bogota", "+0436-07405"),
             z("Europe/London", "+513030-0000731"), z("Europe/Paris", "+4852+00220"),
             z("Africa/Lagos", "+0627+00324"), z("Asia/Tokyo", "+353916+1394441")]
    }
    fn off(z: &str) -> Option<i64> {
        Some(match z {
            "America/New_York" | "America/Toronto" | "America/Bogota" => -5 * 3600,
            "America/Chicago" => -6 * 3600,
            "Europe/London" => 0,
            "Europe/Paris" | "Africa/Lagos" => 3600,
            "Asia/Tokyo" => 9 * 3600,
            _ => return None,
        })
    }

    #[test]
    fn reads_coordinates() {
        let (lat, lon) = coords("+404251-0740023").unwrap();
        assert!((lat - 40.714).abs() < 0.01 && (lon + 74.006).abs() < 0.01);
        let (lat, lon) = coords("-3352+15113").unwrap();
        assert!((lat + 33.87).abs() < 0.01 && (lon - 151.22).abs() < 0.01);
        assert!(coords("+40x2-07400").is_none());
    }

    #[test]
    fn picks_the_nearest_zone_with_the_offset() {
        let t = table();
        // Boston, EST: New York (Toronto is further)
        assert_eq!(pick(&t, 42.36, -71.06, -5 * 3600, &off).as_deref(), Some("America/New_York"));
        // a city between Chicago and Toronto but on Eastern time: Toronto
        assert_eq!(pick(&t, 42.3, -83.0, -5 * 3600, &off).as_deref(), Some("America/Toronto"));
        // the same place on Central time: Chicago
        assert_eq!(pick(&t, 42.3, -83.0, -6 * 3600, &off).as_deref(), Some("America/Chicago"));
        // Madrid with Mac OS's daylight hour already added: Paris
        assert_eq!(pick(&t, 40.4, -3.7, 2 * 3600, &off).as_deref(), Some("Europe/Paris"));
        // an offset nobody has: the nearest
        assert_eq!(pick(&t, 35.0, 139.0, 3 * 3600, &off).as_deref(), Some("Asia/Tokyo"));
        // the city itself, whatever offset Mac OS 9 thinks it has
        assert_eq!(pick(&t, 43.65, -79.38, -6 * 3600, &off).as_deref(), Some("America/Toronto"));
    }

    #[test]
    fn location_fields() {
        assert_eq!(degrees_to_fract(90.0), 1 << 30);
        assert!((fract_to_degrees(degrees_to_fract(-74.006)) + 74.006).abs() < 1e-6);
        assert_eq!(gmt_delta_seconds(gmt_delta_raw(-5 * 3600, true)), -5 * 3600);
        assert_eq!(gmt_delta_raw(-5 * 3600, true) >> 31, 1);
        assert_eq!(gmt_delta_seconds(gmt_delta_raw(9 * 3600, false)), 9 * 3600);
    }

    #[test]
    fn names_and_links() {
        assert!(valid_name("America/Argentina/Buenos_Aires") && valid_name("Etc/GMT+5"));
        assert!(!valid_name("../etc/passwd") && !valid_name("/etc/passwd") && !valid_name("A/./B") && !valid_name(""));
        let d = std::env::temp_dir().join(format!("encored-tz-{}", std::process::id()));
        let zi = d.join("zoneinfo");
        std::fs::create_dir_all(zi.join("Europe")).unwrap();
        std::fs::write(zi.join("Europe/Paris"), b"TZif").unwrap();
        let lt = d.join("localtime");
        assert_eq!(current(&lt), "Etc/UTC");
        apply(&lt, &zi, "Europe/Paris").unwrap();
        assert_eq!(current(&lt), "Europe/Paris");
        assert_eq!(std::fs::read_to_string(d.join("timezone")).unwrap(), "Europe/Paris\n");
        assert!(apply(&lt, &zi, "Europe/Nowhere").is_err());
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn real_offsets() {
        let zi = Path::new("/usr/share/zoneinfo");
        if !zi.join("Asia/Tokyo").exists() { return; }
        assert_eq!(offset_now(zi, "Asia/Tokyo"), Some(9 * 3600));
        assert_eq!(std_offset(zi, "America/New_York"), Some(-5 * 3600));
        assert_eq!(std_offset(zi, "Australia/Sydney"), Some(10 * 3600));
        assert_eq!(offset_now(zi, "Nowhere/Else"), None);
        assert!(zones(zi).iter().any(|z| z.name == "Europe/Paris"));
    }

    #[test]
    fn the_place_chosen_in_mac_os_comes_back_exactly() {
        let t = place_text("America/Chicago", 0x1dbf_86a3, 0xc199_999a);
        assert_eq!(place_in(&t, "America/Chicago"), Some((0x1dbf_86a3, 0xc199_999a)));
        assert_eq!(place_in(&t, "Europe/Paris"), None);
        assert_eq!(place_in("America/Chicago zz", "America/Chicago"), None);
    }
}
