// SPDX-License-Identifier: GPL-2.0-or-later
//! Brightness keys, a laptop's or a keyboard's (for an external monitor). Mac OS never sees them as anything it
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
/// struct input_event on 64-bit Linux: timeval (16), type, code (2 each), value (4)
const EVENT_SIZE: usize = 24;

/// A key press (value 1) or auto-repeat (2) of a brightness key in one
/// input_event: -1 down, +1 up, 0 anything else.
pub fn step(ev: &[u8]) -> i32 {
    if ev.len() < EVENT_SIZE {
        return 0;
    }
    let kind = u16::from_ne_bytes([ev[16], ev[17]]);
    let code = u16::from_ne_bytes([ev[18], ev[19]]);
    let value = i32::from_ne_bytes([ev[20], ev[21], ev[22], ev[23]]);
    if kind != EV_KEY || !(value == 1 || value == 2) {
        return 0;
    }
    match code {
        KEY_BRIGHTNESSDOWN => -1,
        KEY_BRIGHTNESSUP => 1,
        _ => 0,
    }
}

/// Whether a device's key bitmap (EVIOCGBIT(EV_KEY)) has a brightness key.
pub fn has_brightness_keys(bits: &[u8]) -> bool {
    let has = |k: u16| bits.get(k as usize / 8).is_some_and(|b| b & (1 << (k % 8)) != 0);
    has(KEY_BRIGHTNESSDOWN) || has(KEY_BRIGHTNESSUP)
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
        .filter(|(_, f)| key_bits(f).is_some_and(|b| has_brightness_keys(&b)))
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

/// Watches the brightness keys for as long as encored runs.
pub fn spawn(sysfs: PathBuf) {
    if !crate::is_the_pc() {
        return; // test runs: the PC's own keyboards are not ours
    }
    std::thread::spawn(move || loop {
        let devs = if crate::power::brightness(&sysfs).is_some() && !firmware_backlight(&sysfs) {
            devices(Path::new("/dev/input"))
        } else {
            Vec::new()
        };
        let until = Instant::now() + Duration::from_secs(30);
        if devs.is_empty() {
            std::thread::sleep(Duration::from_secs(30));
            continue;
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
                    let d = step(ev);
                    if d != 0 {
                        if let Some(now) = crate::power::brightness(&sysfs) {
                            let _ = crate::power::set_brightness(&sysfs, next_level(now, d));
                        }
                    }
                }
            }
        }
    });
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
        assert_eq!(step(&ev(EV_KEY, KEY_BRIGHTNESSUP, 1)), 1);
        assert_eq!(step(&ev(EV_KEY, KEY_BRIGHTNESSDOWN, 2)), -1); // held: repeats
        assert_eq!(step(&ev(EV_KEY, KEY_BRIGHTNESSUP, 0)), 0);    // release
        assert_eq!(step(&ev(EV_KEY, 30, 1)), 0);                  // A
        assert_eq!(step(&ev(4, KEY_BRIGHTNESSUP, 1)), 0);         // EV_MSC
        assert_eq!(step(&[0u8; 10]), 0);
    }

    #[test]
    fn key_bitmaps_and_levels() {
        let mut bits = vec![0u8; 96];
        assert!(!has_brightness_keys(&bits));
        bits[KEY_BRIGHTNESSUP as usize / 8] |= 1 << (KEY_BRIGHTNESSUP % 8);
        assert!(has_brightness_keys(&bits));
        assert!(!has_brightness_keys(&[0u8; 4]));
        assert_eq!(next_level(50, 1), 60);
        assert_eq!(next_level(53, -1), 50);
        assert_eq!(next_level(100, 1), 100);
        assert_eq!(next_level(10, -1), 5);
        assert_eq!(next_level(5, -1), 5);
        assert_eq!(next_level(5, 1), 10);
    }
}
