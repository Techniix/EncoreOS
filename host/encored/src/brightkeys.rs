// SPDX-License-Identifier: GPL-2.0-or-later
//! Keys that Mac OS has no meaning for: the keyboard's light, the
//! microphone's off key, and brightness keys, a laptop's or a keyboard's (for an external monitor). Mac OS never sees them as anything it
//! knows, so encored acts on them itself: each press moves the backlight
//! (power::set_brightness) by a tenth, as a PowerBook's keys did.
//!
//! The keys come from whichever input devices report KEY_BRIGHTNESSDOWN
//! or KEY_BRIGHTNESSUP (the keyboard, or ACPI's "Video Bus"); encored reads
//! them without taking them (no grab), so nothing else changes. When the
//! backlight in use is ACPI's own ("firmware"), the kernel already acts
//! on the keys (video.brightness_switch_enabled), so encored leaves them.
//! The devices are looked for again every 30 s (keyboards come and go).

use std::fs::File;
use std::io::Read;
use std::os::unix::io::AsRawFd;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

const EV_KEY: u16 = 1;
pub const KEY_BRIGHTNESSDOWN: u16 = 224;
pub const KEY_BRIGHTNESSUP: u16 = 225;
/// The keyboard's own light, and a laptop's key that turns the microphone off.
const KEY_KBDILLUMTOGGLE: u16 = 228;
const KEY_KBDILLUMDOWN: u16 = 229;
const KEY_KBDILLUMUP: u16 = 230;
const KEY_MICMUTE: u16 = 248;
const KEYS: [u16; 6] = [KEY_BRIGHTNESSDOWN, KEY_BRIGHTNESSUP, KEY_KBDILLUMTOGGLE, KEY_KBDILLUMDOWN, KEY_KBDILLUMUP, KEY_MICMUTE];

#[derive(Debug, PartialEq, Clone, Copy)]
pub enum Act {
    Screen(i32),
    Keyboard(i32),
    KeyboardSwitch,
    MicrophoneSwitch,
}

/// struct input_event on 64-bit Linux: timeval (16), type, code (2 each), value (4)
const EVENT_SIZE: usize = 24;

/// What a key press (value 1) in one input_event asks for, or auto-repeat
/// (2) of a key that goes up or down.
pub fn act(ev: &[u8]) -> Option<Act> {
    if ev.len() < EVENT_SIZE {
        return None;
    }
    let kind = u16::from_ne_bytes([ev[16], ev[17]]);
    let code = u16::from_ne_bytes([ev[18], ev[19]]);
    let value = i32::from_ne_bytes([ev[20], ev[21], ev[22], ev[23]]);
    if kind != EV_KEY || !(value == 1 || value == 2) {
        return None;
    }
    match code {
        KEY_BRIGHTNESSDOWN => Some(Act::Screen(-1)),
        KEY_BRIGHTNESSUP => Some(Act::Screen(1)),
        KEY_KBDILLUMDOWN => Some(Act::Keyboard(-1)),
        KEY_KBDILLUMUP => Some(Act::Keyboard(1)),
        KEY_KBDILLUMTOGGLE if value == 1 => Some(Act::KeyboardSwitch),
        KEY_MICMUTE if value == 1 => Some(Act::MicrophoneSwitch),
        _ => None,
    }
}

/// Whether a device's key bitmap (EVIOCGBIT(EV_KEY)) has one of these keys.
pub fn has_keys(bits: &[u8]) -> bool {
    let has = |k: u16| bits.get(k as usize / 8).is_some_and(|b| b & (1 << (k % 8)) != 0);
    KEYS.into_iter().any(has)
}

/// The next level for a press: the next tenth up or down from where it
/// is, 5 % at the bottom.
pub fn next_level(percent: u64, dir: i32) -> u64 {
    if dir < 0 {
        (percent.saturating_sub(1) / 10 * 10).max(5)
    } else {
        ((percent / 10 + 1) * 10).min(100)
    }
}

/// The keyboard's light in /sys/class/leds ("tpacpi::kbd_backlight"), with
/// its level and how many it has.
fn keyboard_light(sysfs: &Path) -> Option<(PathBuf, i64, i64)> {
    let led = std::fs::read_dir(sysfs.join("class/leds")).ok()?.flatten().map(|e| e.path())
        .find(|p| p.to_string_lossy().ends_with("kbd_backlight"))?;
    let n = |f: &str| std::fs::read_to_string(led.join(f)).ok()?.trim().parse::<i64>().ok();
    let (now, max) = (n("brightness")?, n("max_brightness")?);
    Some((led, now, max))
}

/// Up and down in four steps or as many as it has; the switch turns it off,
/// or on as it was. None: the PC has no such light, or its firmware changed
/// it already.
fn change_light(sysfs: &Path, act: Act, last: &mut Option<i64>) -> Option<i64> {
    let (led, now, max) = keyboard_light(sysfs)?;
    let to = match act {
        Act::Keyboard(d) => (now + i64::from(d) * (max / 4).max(1)).clamp(0, max),
        _ if now > 0 => {
            *last = Some(now);
            0
        }
        _ => last.unwrap_or((max / 2).max(1)),
    };
    (to != now).then(|| std::fs::write(led.join("brightness"), to.to_string()).ok().map(|()| to)).flatten()
}

/// For the Control Strip: sets the light to a level if one is given, and
/// says how many it has above off and which it is at. At most ten levels are
/// offered, as some have 255 steps.
pub fn light_level(sysfs: &Path, set: Option<u64>) -> Option<(u64, u64)> {
    let (led, now, max) = keyboard_light(sysfs)?;
    if max < 1 {
        return None;
    }
    let levels = if max <= 10 { max } else { 4 };
    let now = match set {
        Some(l) => {
            let l = i64::try_from(l).unwrap_or(levels).min(levels);
            let to = (l * max + levels / 2) / levels;
            std::fs::write(led.join("brightness"), to.to_string()).ok()?;
            to
        }
        None => now.clamp(0, max),
    };
    // a light that is on is not shown as off, however weak it is
    let at = ((now * levels + max / 2) / max).max(i64::from(now > 0));
    Some((levels as u64, at as u64))
}

/// Off or on for every program, and the light in the key where it has one.
fn switch_microphone(sysfs: &Path, last: &mut Option<u32>) {
    let Some(now) = crate::sound::microphone() else { return };
    let to = if now > 0 { *last = Some(now); 0 } else { last.unwrap_or(100) };
    if crate::sound::set_microphone(to).is_ok() {
        for led in std::fs::read_dir(sysfs.join("class/leds")).into_iter().flatten().flatten().map(|e| e.path()) {
            if led.to_string_lossy().ends_with("::micmute") {
                let _ = std::fs::write(led.join("brightness"), if to == 0 { "1" } else { "0" });
            }
        }
    }
}

fn key_bits(f: &File) -> Option<Vec<u8>> {
    let mut bits = vec![0u8; 96];
    // EVIOCGBIT(EV_KEY, len) = _IOC(_IOC_READ, 'E', 0x20 + EV_KEY, len)
    let req: u64 = (2u64 << 30) | ((bits.len() as u64) << 16) | ((b'E' as u64) << 8) | (0x20 + EV_KEY as u64);
    // SAFETY: the kernel writes at most bits.len() bytes into bits
    let n = unsafe { libc::ioctl(f.as_raw_fd(), req as _, bits.as_mut_ptr()) };
    (n >= 0).then_some(bits)
}

fn devices(dir: &Path) -> Vec<(PathBuf, File)> {
    let Ok(rd) = std::fs::read_dir(dir) else { return Vec::new() };
    rd.flatten()
        .filter(|e| e.file_name().to_string_lossy().starts_with("event"))
        .filter_map(|e| File::open(e.path()).ok().map(|f| (e.path(), f)))
        .filter(|(_, f)| key_bits(f).is_some_and(|b| has_keys(&b)))
        .collect()
}

fn firmware_backlight(sysfs: &Path) -> bool {
    let Ok(rd) = std::fs::read_dir(sysfs.join("class/backlight")) else { return false };
    let kinds: Vec<String> = rd.flatten()
        .map(|e| std::fs::read_to_string(e.path().join("type")).unwrap_or_default().trim().to_string())
        .collect();
    // the one power::backlight picks: firmware first
    kinds.iter().any(|k| k == "firmware")
}

/// Watches these keys for as long as encored runs.
pub fn spawn(sysfs: PathBuf) {
    if !crate::is_the_pc() {
        return; // test runs: the PC's own keyboards are not ours
    }
    std::thread::spawn(move || {
        let (mut light, mut level) = (None, None);
        loop {
            watch(&sysfs, &mut light, &mut level);
        }
    });
}

/// Half a minute with the keyboards there are now.
fn watch(sysfs: &Path, light: &mut Option<i64>, level: &mut Option<u32>) {
    let screen = crate::power::brightness(sysfs).is_some() && !firmware_backlight(sysfs);
    let devs = devices(Path::new("/dev/input"));
    let until = Instant::now() + Duration::from_secs(30);
    if devs.is_empty() {
        std::thread::sleep(Duration::from_secs(30));
        return;
    }
    let mut fds: Vec<libc::pollfd> = devs.iter()
        .map(|(_, f)| libc::pollfd { fd: f.as_raw_fd(), events: libc::POLLIN, revents: 0 }).collect();
    let mut files: Vec<File> = devs.into_iter().map(|(_, f)| f).collect();
    while Instant::now() < until {
        // SAFETY: fds is a valid array of pollfd for the call
        let n = unsafe { libc::poll(fds.as_mut_ptr(), fds.len() as _, 1000) };
        if n <= 0 {
            continue;
        }
        for (i, p) in fds.iter_mut().enumerate() {
            if p.revents & (libc::POLLERR | libc::POLLHUP) != 0 {
                p.fd = -1; // gone; found again at the next look
                continue;
            }
            if p.revents & libc::POLLIN == 0 {
                continue;
            }
            let mut buf = [0u8; EVENT_SIZE * 16];
            let Ok(n) = files[i].read(&mut buf) else { p.fd = -1; continue };
            for ev in buf[..n].chunks(EVENT_SIZE) {
                match act(ev) {
                    Some(Act::Screen(d)) if screen => {
                        if let Some(now) = crate::power::brightness(sysfs) {
                            let _ = crate::power::set_brightness(sysfs, next_level(now, d));
                        }
                    }
                    Some(Act::MicrophoneSwitch) => switch_microphone(sysfs, level),
                    Some(a @ (Act::Keyboard(_) | Act::KeyboardSwitch)) => {
                        change_light(sysfs, a, light);
                    }
                    _ => {}
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn ev(kind: u16, code: u16, value: i32) -> Vec<u8> {
        let mut b = vec![0u8; 16];
        b.extend_from_slice(&kind.to_ne_bytes());
        b.extend_from_slice(&code.to_ne_bytes());
        b.extend_from_slice(&value.to_ne_bytes());
        b
    }

    #[test]
    fn brightness_key_events() {
        assert_eq!(act(&ev(EV_KEY, KEY_BRIGHTNESSUP, 1)), Some(Act::Screen(1)));
        assert_eq!(act(&ev(EV_KEY, KEY_BRIGHTNESSDOWN, 2)), Some(Act::Screen(-1))); // held: repeats
        assert_eq!(act(&ev(EV_KEY, KEY_BRIGHTNESSUP, 0)), None);    // release
        assert_eq!(act(&ev(EV_KEY, 30, 1)), None);                  // A
        assert_eq!(act(&ev(4, KEY_BRIGHTNESSUP, 1)), None);         // EV_MSC
        assert_eq!(act(&[0u8; 10]), None);
        assert_eq!(act(&ev(EV_KEY, KEY_MICMUTE, 1)), Some(Act::MicrophoneSwitch));
        assert_eq!(act(&ev(EV_KEY, KEY_MICMUTE, 2)), None);       // held: once is enough
    }

    #[test]
    fn keyboard_lights() {
        let d = std::env::temp_dir().join(format!("kbdlight-{}", std::process::id()));
        let led = d.join("class/leds/tpacpi::kbd_backlight");
        let (up, down, switch) = (Act::Keyboard(1), Act::Keyboard(-1), Act::KeyboardSwitch);
        assert_eq!(change_light(&d, up, &mut None), None);
        std::fs::create_dir_all(&led).unwrap();
        for (max, want) in [("2", [1, 2, -1, 0, 2, 1]), ("100", [25, 50, 75, 0, 75, 50])] {
            std::fs::write(led.join("brightness"), "0\n").unwrap();
            std::fs::write(led.join("max_brightness"), max).unwrap();
            let mut last = None;
            let got: Vec<i64> = [up, up, up, switch, switch, down].into_iter().map(|a| change_light(&d, a, &mut last).unwrap_or(-1)).collect();
            assert_eq!(got, want);
        }
        // the Control Strip's levels: a light with three, and one with 255 steps
        for (max, now, want) in [("3", "2", (3, 2)), ("255", "255", (4, 4)), ("255", "10", (4, 1)), ("255", "0", (4, 0)), ("1", "1", (1, 1))] {
            std::fs::write(led.join("brightness"), now).unwrap();
            std::fs::write(led.join("max_brightness"), max).unwrap();
            assert_eq!(light_level(&d, None), Some(want));
            for l in 0..=want.0 {
                assert_eq!(light_level(&d, Some(l)), Some((want.0, l)));
                assert_eq!(light_level(&d, None), Some((want.0, l)));
            }
            assert_eq!(light_level(&d, Some(99)), Some((want.0, want.0)));
        }
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn key_bitmaps_and_levels() {
        let mut bits = vec![0u8; 96];
        assert!(!has_keys(&bits));
        bits[KEY_BRIGHTNESSUP as usize / 8] |= 1 << (KEY_BRIGHTNESSUP % 8);
        assert!(has_keys(&bits));
        assert!(!has_keys(&[0u8; 4]));
        assert_eq!(next_level(50, 1), 60);
        assert_eq!(next_level(53, -1), 50);
        assert_eq!(next_level(100, 1), 100);
        assert_eq!(next_level(10, -1), 5);
        assert_eq!(next_level(5, -1), 5);
        assert_eq!(next_level(5, 1), 10);
    }
}
