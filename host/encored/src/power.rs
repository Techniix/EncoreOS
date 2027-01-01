// SPDX-License-Identifier: GPL-2.0-or-later
//! The power service: the PC's battery and power settings, reachable from
//! Mac OS 9 (docs/design/host-settings-map.md, "Power" and "Battery").
//!
//! Status comes straight from the kernel's power_supply class, so no
//! UPower daemon is needed. Settings are applied by encored itself (it
//! runs as root):
//!
//! - `power-lid` (sleep, nothing, shut-down) and `power-button` (sleep,
//!   shut-down, nothing; shut-down is Mac OS's own shut-down alert) become
//!   a logind drop-in in /run, then logind is asked to reload;
//! - `power-profile` (quiet, balanced, performance) goes to ACPI
//!   platform_profile and each CPU's energy_performance_preference,
//!   whichever the PC has;
//! - `power-charge-limit` (0 = off, else 50-100 %) goes to every battery
//!   that has charge_control_end_threshold.
//!
//! Sleep runs `systemctl suspend` (ENCORED_SYSTEMCTL in tests).

use std::collections::BTreeMap;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

#[derive(Debug, Default, PartialEq)]
pub struct Status {
    /// 1 on mains power, 0 on battery; 1 for a PC with no battery
    pub ac: u64,
    pub batteries: u64,
    /// all batteries together, 0-100
    pub percent: u64,
    /// charging, discharging, full, not-charging, or none
    pub state: String,
    /// to empty when discharging, to full when charging; 0 when unknown
    pub minutes: u64,
    /// full capacity now against design capacity, 0-100; 0 when unknown
    pub health: u64,
    pub cycles: u64,
    /// the end threshold in force, 0 when off or not supported
    pub limit: u64,
    /// 1 if the batteries accept a charge limit
    pub can_limit: u64,
    /// quiet, balanced, performance, or empty when the PC has no profiles
    pub profile: String,
}

fn read(p: &Path) -> Option<String> {
    fs::read_to_string(p).ok().map(|s| s.trim().to_string())
}

fn num(dir: &Path, name: &str) -> Option<u64> {
    read(&dir.join(name)).and_then(|s| s.parse::<i64>().ok()).map(|v| v.unsigned_abs())
}

/// Energy-type figures (µWh, µW) where the battery reports them, else
/// charge-type ones (µAh, µA); the arithmetic below only takes ratios
/// between figures of the same kind.
fn figures(dir: &Path) -> (Option<u64>, Option<u64>, Option<u64>, Option<u64>) {
    if let Some(now) = num(dir, "energy_now") {
        (Some(now), num(dir, "energy_full"), num(dir, "energy_full_design"), num(dir, "power_now"))
    } else {
        (num(dir, "charge_now"), num(dir, "charge_full"), num(dir, "charge_full_design"), num(dir, "current_now"))
    }
}

fn supplies(sysfs: &Path) -> Vec<PathBuf> {
    let mut v: Vec<PathBuf> = fs::read_dir(sysfs.join("class/power_supply"))
        .map(|d| d.flatten().map(|e| e.path()).collect())
        .unwrap_or_default();
    v.sort();
    v
}

fn is_system_battery(dir: &Path) -> bool {
    // Mice, keyboards and gamepads report "Device" scope; their batteries
    // are shown by the Bluetooth panel, not as the PC's battery.
    read(&dir.join("type")).as_deref() == Some("Battery")
        && read(&dir.join("scope")).as_deref() != Some("Device")
        && read(&dir.join("present")).as_deref() != Some("0")
}

pub fn status(sysfs: &Path) -> Status {
    let mut st = Status { ac: 1, state: "none".into(), ..Default::default() };
    let mut saw_mains = false;
    let mut mains_online = false;
    let (mut now, mut full, mut design, mut rate) = (0u64, 0u64, 0u64, 0u64);
    let mut states = Vec::new();
    let mut caps = Vec::new();
    let mut limit = None;
    for dir in supplies(sysfs) {
        match read(&dir.join("type")).as_deref() {
            Some("Mains") | Some("USB") => {
                saw_mains = true;
                mains_online |= read(&dir.join("online")).as_deref() == Some("1");
            }
            Some("Battery") if is_system_battery(&dir) => {
                st.batteries += 1;
                let (n, f, d, r) = figures(&dir);
                if let (Some(n), Some(f)) = (n, f) {
                    now += n;
                    full += f;
                    design += d.unwrap_or(0);
                    rate += r.unwrap_or(0);
                } else if let Some(c) = num(&dir, "capacity") {
                    caps.push(c.min(100));
                }
                states.push(read(&dir.join("status")).unwrap_or_default().to_lowercase());
                st.cycles = st.cycles.max(num(&dir, "cycle_count").unwrap_or(0));
                if let Some(t) = num(&dir, "charge_control_end_threshold") {
                    st.can_limit = 1;
                    limit = Some(t);
                }
            }
            _ => {}
        }
    }
    if st.batteries == 0 {
        st.profile = profile(sysfs);
        return st;
    }
    st.percent = if full > 0 {
        (now * 100 + full / 2) / full
    } else {
        caps.iter().sum::<u64>().checked_div(caps.len() as u64).unwrap_or(0)
    }
    .min(100);
    if full > 0 && design > 0 {
        st.health = ((full * 100 + design / 2) / design).min(100);
    }
    st.state = if states.iter().any(|s| s == "charging") {
        "charging"
    } else if states.iter().any(|s| s == "discharging") {
        "discharging"
    } else if states.iter().all(|s| s == "full") {
        "full"
    } else {
        "not-charging"
    }
    .into();
    // A laptop that reports no mains supply is on mains unless a battery
    // says it is discharging.
    st.ac = if saw_mains { u64::from(mains_online) } else { u64::from(st.state != "discharging") };
    if rate > 0 {
        let hours = match st.state.as_str() {
            "discharging" => Some(now as f64 / rate as f64),
            "charging" => Some(full.saturating_sub(now) as f64 / rate as f64),
            _ => None,
        };
        // Rates from a battery that has just changed state can be wild;
        // anything beyond two days is not worth showing.
        if let Some(h) = hours.filter(|h| *h > 0.0 && *h < 48.0) {
            st.minutes = (h * 60.0).round() as u64;
        }
    }
    st.limit = match limit {
        Some(t) if t < 100 => t,
        _ => 0,
    };
    st.profile = profile(sysfs);
    st
}

/// ACPI platform profiles and cpufreq preferences, in EncoreOS's words.
fn profile(sysfs: &Path) -> String {
    if let Some(p) = read(&sysfs.join("firmware/acpi/platform_profile")) {
        return match p.as_str() {
            "low-power" | "quiet" | "cool" => "quiet",
            "performance" => "performance",
            _ => "balanced",
        }
        .into();
    }
    match read(&sysfs.join("devices/system/cpu/cpu0/cpufreq/energy_performance_preference")).as_deref() {
        Some("power") | Some("balance_power") => "quiet".into(),
        Some("performance") => "performance".into(),
        Some(_) => "balanced".into(),
        None => String::new(),
    }
}

fn write_profile(sysfs: &Path, want: &str) {
    let pp = sysfs.join("firmware/acpi/platform_profile");
    if pp.exists() {
        let choices = read(&sysfs.join("firmware/acpi/platform_profile_choices")).unwrap_or_default();
        let has = |c: &str| choices.split_whitespace().any(|x| x == c);
        let pick = match want {
            "quiet" => ["low-power", "quiet", "cool"].into_iter().find(|c| has(c)),
            "performance" => has("performance").then_some("performance"),
            _ => ["balanced", "balanced-performance"].into_iter().find(|c| has(c)),
        };
        if let Some(p) = pick {
            let _ = fs::write(&pp, p);
        }
    }
    let epp = match want {
        "quiet" => "power",
        "performance" => "performance",
        _ => "balance_performance",
    };
    if let Ok(cpus) = fs::read_dir(sysfs.join("devices/system/cpu")) {
        for c in cpus.flatten() {
            let f = c.path().join("cpufreq/energy_performance_preference");
            if f.exists() {
                let _ = fs::write(f, epp);
            }
        }
    }
}

fn write_limit(sysfs: &Path, limit: u64) {
    let limit = if limit == 0 { 100 } else { limit.clamp(50, 100) };
    for dir in supplies(sysfs) {
        if is_system_battery(&dir) {
            let f = dir.join("charge_control_end_threshold");
            if f.exists() {
                let _ = fs::write(f, limit.to_string());
            }
        }
    }
}

fn logind_action(v: Option<&String>, default: &'static str) -> &'static str {
    match v.map(String::as_str) {
        Some("sleep") => "suspend",
        Some("shut-down") => "poweroff",
        Some("nothing") => "ignore",
        _ => default,
    }
}

/// logind's lid and power-button policy, as a drop-in in /run (rebuilt at
/// every start from the saved settings). Returns the file's text.
pub fn logind_conf(settings: &BTreeMap<String, String>) -> String {
    let lid = logind_action(settings.get("power-lid"), "suspend");
    // "Shut down" leaves the key to Mac OS: logind ignores it, macrt passes
    // it on as the Mac's power key and Mac OS asks "Are you sure you want
    // to shut down your computer now?" as on a real Mac. Powering off from
    // under Mac OS would leave its disk unclean.
    let button = match settings.get("power-button").map(String::as_str) {
        Some("sleep") => "suspend",
        _ => "ignore",
    };
    format!(
        "# Written by encored from the EncoreOS Power settings\n[Login]\n\
         HandleLidSwitch={lid}\nHandleLidSwitchExternalPower={lid}\nHandleLidSwitchDocked=ignore\n\
         HandlePowerKey={button}\n"
    )
}

/// Applies every power setting. `logind_dir` is /run/systemd/logind.conf.d.
pub fn apply(settings: &BTreeMap<String, String>, sysfs: &Path, logind_dir: &Path, reload: bool) {
    if let Some(p) = settings.get("power-profile") {
        write_profile(sysfs, p);
    }
    if let Some(l) = settings.get("power-charge-limit").and_then(|v| v.parse::<u64>().ok()) {
        write_limit(sysfs, l);
    }
    let conf = logind_conf(settings);
    let path = logind_dir.join("90-encoreos-power.conf");
    if read(&path).as_deref() != Some(conf.trim()) {
        let _ = fs::create_dir_all(logind_dir);
        if fs::write(&path, conf).is_ok() && reload {
            // logind re-reads its configuration on SIGHUP.
            let _ = Command::new(systemctl()).args(["kill", "-s", "HUP", "systemd-logind"]).status();
        }
    }
}

fn systemctl() -> String {
    std::env::var("ENCORED_SYSTEMCTL").unwrap_or_else(|_| "systemctl".into())
}

/// The display's backlight (laptops; /sys/class/backlight): the device
/// desktop Linux would use, firmware first, then platform, then raw (as
/// systemd-backlight orders them).
fn backlight(sysfs: &Path) -> Option<std::path::PathBuf> {
    let dir = sysfs.join("class/backlight");
    let mut devs: Vec<(u8, std::path::PathBuf)> = fs::read_dir(&dir).ok()?.flatten().map(|e| {
        let kind = fs::read_to_string(e.path().join("type")).unwrap_or_default();
        let rank = match kind.trim() { "firmware" => 0, "platform" => 1, _ => 2 };
        (rank, e.path())
    }).filter(|(_, p)| num(p, "max_brightness").is_some_and(|m| m > 0)).collect();
    devs.sort();
    devs.into_iter().next().map(|(_, p)| p)
}

/// The display's brightness, 0-100 %: a laptop's backlight, else the external
/// monitors' (ddc.rs); None when nothing can be set.
pub fn brightness(sysfs: &Path) -> Option<u64> {
    let Some(b) = backlight(sysfs) else { return crate::ddc::brightness(sysfs) };
    let max = num(&b, "max_brightness")?;
    let now = num(&b, "brightness").unwrap_or(max);
    Some(((now * 100 + max / 2) / max).min(100))
}

/// Sets it to a percentage (at least 5 %, so the screen never
/// goes black from here).
pub fn set_brightness(sysfs: &Path, percent: u64) -> Result<u64, (String, String)> {
    let Some(b) = backlight(sysfs) else {
        let p = percent.clamp(5, 100);
        return if crate::ddc::set(sysfs, p) { Ok(p) } else { Err(("unavailable".to_string(), "This computer's display has no brightness control.".to_string())) };
    };
    let max = num(&b, "max_brightness").unwrap_or(1);
    let p = percent.clamp(5, 100);
    let raw = ((p * max + 50) / 100).max(1);
    fs::write(b.join("brightness"), format!("{raw}\n")).map_err(|e| ("io".to_string(), e.to_string()))?;
    Ok(p)
}

pub fn sleep() -> Result<(), (String, String)> {
    match Command::new(systemctl()).arg("suspend").output() {
        Ok(o) if o.status.success() => Ok(()),
        Ok(o) => Err(("failed".into(), format!(
            "The computer could not go to sleep. {}", String::from_utf8_lossy(&o.stderr).trim()))),
        Err(e) => Err(("failed".into(), format!("The computer could not go to sleep. {e}"))),
    }
}

/// Whether a sound is playing on any of the PC's sound cards (ALSA's
/// stream states), from Mac OS or a Linux app: music, a film or a game is
/// then in use even if nobody touches the keyboard.
pub fn sound_playing(proc_asound: &Path) -> bool {
    let dirs = |p: &Path, start: &str| -> Vec<PathBuf> {
        fs::read_dir(p).map(|d| d.flatten().map(|e| e.path())
            .filter(|x| x.file_name().is_some_and(|n| n.to_string_lossy().starts_with(start)))
            .collect()).unwrap_or_default()
    };
    dirs(proc_asound, "card").iter()
        .flat_map(|c| dirs(c, "pcm"))
        .filter(|p| p.to_string_lossy().ends_with('p'))         // playback
        .flat_map(|p| dirs(&p, "sub"))
        .any(|s| read(&s.join("status")).is_some_and(|t| t.lines().any(|l| l.trim() == "state: RUNNING")))
}

pub fn proc_asound() -> PathBuf {
    std::env::var_os("ENCORED_ASOUND").map(PathBuf::from).unwrap_or_else(|| "/proc/asound".into())
}

/// Arms (or clears) the hardware clock's alarm for `power-start-at`
/// ("HH:MM", or 0 for never), so that the PC starts by itself every day at
/// that time when it is off or asleep. Everything is in the clock's own
/// time, which EncoreOS keeps as local time (/etc/adjtime). Called now and
/// then, as an alarm is good for once.
pub fn arm_start(settings: &BTreeMap<String, String>, sysfs: &Path) {
    let rtc = sysfs.join("class/rtc/rtc0");
    let Some(now) = num(&rtc, "since_epoch") else { return };
    let armed = num(&rtc, "wakealarm");
    let want = settings.get("power-start-at").and_then(|v| start_minutes(v)).map(|m| {
        let at = now / 86400 * 86400 + m * 60;
        // not one that would go off while this is being written
        if at > now + 60 { at } else { at + 86400 }
    });
    if armed == want { return; }
    // an alarm set by someone else is left alone unless ours is wanted
    if want.is_none() && settings.get("power-start-at").is_none() { return; }
    let _ = fs::write(rtc.join("wakealarm"), "0\n");     // a clock with an alarm refuses another
    if let Some(at) = want { let _ = fs::write(rtc.join("wakealarm"), format!("{at}\n")); }
}

/// Minutes after midnight for "HH:MM".
fn start_minutes(v: &str) -> Option<u64> {
    let (h, m) = v.split_once(':')?;
    if h.len() != 2 || m.len() != 2 { return None; }
    let (h, m): (u64, u64) = (h.parse().ok()?, m.parse().ok()?);
    (h < 24 && m < 60).then_some(h * 60 + m)
}

/// Turns a laptop's panel light off or on (FB_BLANK values), leaving the
/// brightness alone. False on PCs without a backlight.
pub fn panel_light(sysfs: &Path, on: bool) -> bool {
    backlight(sysfs).is_some_and(|b| fs::write(b.join("bl_power"), if on { "0\n" } else { "4\n" }).is_ok())
}

/// Validates a power setting's value before it is stored.
pub fn valid(key: &str, v: &str) -> bool {
    match key {
        "power-lid" => matches!(v, "sleep" | "nothing" | "shut-down"),
        "power-start-at" => v == "0" || start_minutes(v).is_some(),
        "power-button" => matches!(v, "sleep" | "nothing" | "shut-down"),
        "power-profile" => matches!(v, "quiet" | "balanced" | "performance"),
        // what the battery Control Strip module shows beside the battery
        "power-strip-show" => matches!(v, "percent" | "time" | "nothing"),
        "disks-infinite-hd" | crate::firewall::KEY => matches!(v, "0" | "1"),
        "trackpad-tap" | "trackpad-natural" => matches!(v, "0" | "1"),
        "trackpad-speed" => matches!(v, "slow" | "medium" | "fast"),
        "power-charge-limit" => v == "0" || v.parse::<u64>().is_ok_and(|n| (50..=100).contains(&n)),
        _ => true,
    }
}

#[cfg(test)]
pub mod tests {
    use super::*;

    pub fn supply(root: &Path, name: &str, files: &[(&str, &str)]) {
        let d = root.join("class/power_supply").join(name);
        fs::create_dir_all(&d).unwrap();
        for (k, v) in files {
            fs::write(d.join(k), format!("{v}\n")).unwrap();
        }
    }

    fn tmp(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("encored-power-{name}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        fs::create_dir_all(&d).unwrap();
        d
    }

    #[test]
    fn desktop_without_battery() {
        let t = tmp("desktop");
        let s = status(&t);
        assert_eq!((s.ac, s.batteries, s.state.as_str(), s.profile.as_str()), (1, 0, "none", ""));
    }

    #[test]
    fn laptop_discharging_with_health_and_time() {
        let t = tmp("laptop");
        supply(&t, "AC", &[("type", "Mains"), ("online", "0")]);
        supply(&t, "BAT0", &[("type", "Battery"), ("present", "1"), ("status", "Discharging"),
            ("energy_now", "30000000"), ("energy_full", "50000000"), ("energy_full_design", "57000000"),
            ("power_now", "10000000"), ("cycle_count", "212"), ("charge_control_end_threshold", "80")]);
        // a wireless mouse's battery is not the PC's
        supply(&t, "hidpp_battery_0", &[("type", "Battery"), ("scope", "Device"), ("capacity", "5"),
            ("status", "Discharging")]);
        let s = status(&t);
        assert_eq!(s, Status { ac: 0, batteries: 1, percent: 60, state: "discharging".into(), minutes: 180,
            health: 88, cycles: 212, limit: 80, can_limit: 1, profile: String::new() });
    }

    #[test]
    fn starts_by_itself() {
        let t = std::env::temp_dir().join(format!("encored-rtc-{}", std::process::id()));
        let r = t.join("class/rtc/rtc0");
        fs::create_dir_all(&r).unwrap();
        let day = 20_800 * 86400u64;
        fs::write(r.join("since_epoch"), format!("{}\n", day + 9 * 3600)).unwrap();
        fs::write(r.join("wakealarm"), "\n").unwrap();
        let alarm = || read(&r.join("wakealarm")).unwrap();
        let mut s = BTreeMap::new();
        arm_start(&s, &t);
        assert_eq!(alarm(), "", "no setting: nothing is touched");
        s.insert("power-start-at".to_string(), "17:30".to_string());
        arm_start(&s, &t);
        assert_eq!(alarm(), (day + 17 * 3600 + 1800).to_string());
        s.insert("power-start-at".into(), "07:00".into());
        arm_start(&s, &t);
        assert_eq!(alarm(), (day + 86400 + 7 * 3600).to_string(), "tomorrow");
        s.insert("power-start-at".into(), "0".into());
        arm_start(&s, &t);
        assert_eq!(alarm(), "0");
        assert!(valid("power-start-at", "23:59") && valid("power-start-at", "0"));
        for bad in ["24:00", "7:00", "07:60", "x", ""] { assert!(!valid("power-start-at", bad), "{bad}"); }
    }

    #[test]
    fn idle_policy_pieces() {
        let t = std::env::temp_dir().join(format!("encored-idle-{}", std::process::id()));
        let _ = fs::remove_dir_all(&t);
        let sub = t.join("asound/card0/pcm0p/sub0");
        let mic = t.join("asound/card0/pcm0c/sub0");
        fs::create_dir_all(&sub).unwrap();
        fs::create_dir_all(&mic).unwrap();
        fs::write(sub.join("status"), "closed\n").unwrap();
        fs::write(mic.join("status"), "state: RUNNING\n").unwrap();
        assert!(!sound_playing(&t.join("asound")), "recording alone does not count");
        fs::write(sub.join("status"), "state: RUNNING\nowner_pid   : 700\n").unwrap();
        assert!(sound_playing(&t.join("asound")));
        assert!(!sound_playing(&t.join("nothing")));

        assert!(!panel_light(&t, false), "no backlight");
        let b = t.join("class/backlight/intel_backlight");
        fs::create_dir_all(&b).unwrap();
        fs::write(b.join("max_brightness"), "100\n").unwrap();
        assert!(panel_light(&t, false));
        assert_eq!(read(&b.join("bl_power")).unwrap(), "4");
    }

    #[test]
    fn backlight_brightness() {
        let t = std::env::temp_dir().join(format!("encored-bl-{}", std::process::id()));
        let raw = t.join("class/backlight/acpi_video0");
        let fw = t.join("class/backlight/intel_backlight");
        for (d, kind, max, now) in [(&raw, "raw", "15", "15"), (&fw, "firmware", "19393", "9696")] {
            fs::create_dir_all(d).unwrap();
            fs::write(d.join("type"), format!("{kind}\n")).unwrap();
            fs::write(d.join("max_brightness"), max).unwrap();
            fs::write(d.join("brightness"), now).unwrap();
        }
        assert_eq!(brightness(&t), Some(50));                  // the firmware one
        assert_eq!(set_brightness(&t, 80), Ok(80));
        assert_eq!(fs::read_to_string(fw.join("brightness")).unwrap(), "15514\n");
        assert_eq!(set_brightness(&t, 0), Ok(5));               // never black
        let none = t.join("none");
        assert_eq!(brightness(&none), None);
        assert!(set_brightness(&none, 50).is_err());
        fs::remove_dir_all(&t).unwrap();
    }

    #[test]
    fn charge_figures_and_two_batteries() {
        let t = tmp("two");
        supply(&t, "ADP1", &[("type", "Mains"), ("online", "1")]);
        supply(&t, "BAT0", &[("type", "Battery"), ("status", "Charging"), ("charge_now", "1000000"),
            ("charge_full", "4000000"), ("current_now", "1500000")]);
        supply(&t, "BAT1", &[("type", "Battery"), ("status", "Full"), ("charge_now", "2000000"),
            ("charge_full", "2000000"), ("current_now", "0")]);
        let s = status(&t);
        assert_eq!((s.ac, s.batteries, s.percent, s.state.as_str()), (1, 2, 50, "charging"));
        assert_eq!(s.minutes, 120); // 3 Ah missing at 1.5 A
        assert_eq!((s.health, s.limit, s.can_limit), (0, 0, 0));
    }

    #[test]
    fn capacity_only_battery_and_no_mains_supply() {
        let t = tmp("cap");
        supply(&t, "BAT0", &[("type", "Battery"), ("status", "Not charging"), ("capacity", "77")]);
        let s = status(&t);
        assert_eq!((s.ac, s.percent, s.state.as_str(), s.minutes), (1, 77, "not-charging", 0));
    }

    #[test]
    fn settings_reach_the_pc() {
        let t = tmp("apply");
        supply(&t, "BAT0", &[("type", "Battery"), ("status", "Full"), ("capacity", "100"),
            ("charge_control_end_threshold", "100")]);
        let acpi = t.join("firmware/acpi");
        fs::create_dir_all(&acpi).unwrap();
        fs::write(acpi.join("platform_profile"), "balanced\n").unwrap();
        fs::write(acpi.join("platform_profile_choices"), "low-power balanced performance\n").unwrap();
        let cpu = t.join("devices/system/cpu/cpu3/cpufreq");
        fs::create_dir_all(&cpu).unwrap();
        fs::write(cpu.join("energy_performance_preference"), "balance_performance\n").unwrap();

        let mut s = BTreeMap::new();
        s.insert("power-profile".to_string(), "quiet".to_string());
        s.insert("power-charge-limit".to_string(), "80".to_string());
        s.insert("power-lid".to_string(), "nothing".to_string());
        apply(&s, &t, &t.join("logind"), false);
        assert_eq!(read(&acpi.join("platform_profile")).unwrap(), "low-power");
        assert_eq!(read(&cpu.join("energy_performance_preference")).unwrap(), "power");
        let st = status(&t);
        assert_eq!((st.limit, st.profile.as_str()), (80, "quiet"));
        let conf = read(&t.join("logind/90-encoreos-power.conf")).unwrap();
        assert!(conf.contains("HandleLidSwitch=ignore\n") && conf.contains("HandlePowerKey=ignore"));

        s.insert("power-charge-limit".to_string(), "0".to_string());
        apply(&s, &t, &t.join("logind"), false);
        assert_eq!(status(&t).limit, 0);
    }

    #[test]
    fn values_are_checked() {
        assert!(valid("power-lid", "sleep") && !valid("power-lid", "hibernate"));
        assert!(valid("power-charge-limit", "0") && valid("power-charge-limit", "80"));
        assert!(!valid("power-charge-limit", "20") && !valid("power-charge-limit", "x"));
        assert!(valid("power-profile", "performance") && !valid("power-profile", ""));
    }
}
