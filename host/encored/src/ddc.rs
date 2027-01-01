// SPDX-License-Identifier: GPL-2.0-or-later
//! The brightness of external monitors, which have no backlight the kernel
//! knows: over DDC/CI (VESA's MCCS, feature 0x10), on the two wires of the
//! monitor's cable by which the PC reads its EDID.
//!
//! Only the buses of connected monitors are spoken to, never others of the
//! PC (/sys/class/drm/CONNECTOR/ddc, or the DisplayPort's own i2c-N), and
//! only after the monitor has answered what its brightness is. A monitor
//! takes a tenth of a second to answer and may not answer at all, so a
//! thread does the talking and the Mac gets what is known already.

use std::fs::{File, OpenOptions};
use std::io::{Read, Write};
use std::os::unix::io::AsRawFd;
use std::path::{Path, PathBuf};
use std::sync::Mutex;
use std::time::{Duration, Instant};

const I2C_SLAVE: u64 = 0x0703;
const ADDRESS: u64 = 0x37;
const BRIGHTNESS: u8 = 0x10;
/// A monitor that was plugged in, or changed by its own buttons
const LOOK_AGAIN: Duration = Duration::from_secs(60);

/// A message to the monitor: from the host (0x51), its length, and a
/// checksum that begins with the address it goes to.
fn message(body: &[u8]) -> Vec<u8> {
    let mut m = vec![0x51, 0x80 | body.len() as u8];
    m.extend_from_slice(body);
    m.push(m.iter().fold(0x6E, |a, b| a ^ b));
    m
}

/// The monitor's answer to "what is the brightness": (now, most).
fn answer(a: &[u8]) -> Option<(u16, u16)> {
    let a = a.get(..11)?;
    let sum = a.iter().fold(0x50, |x, b| x ^ b);
    if sum != 0 || a[..5] != [0x6E, 0x88, 0x02, 0, BRIGHTNESS] {
        return None;
    }
    let most = u16::from_be_bytes([a[6], a[7]]);
    let now = u16::from_be_bytes([a[8], a[9]]);
    (most > 0).then(|| (now.min(most), most))
}

/// The i2c buses of the external monitors that are connected.
fn buses(sysfs: &Path) -> Vec<String> {
    let mut found: Vec<String> = Vec::new();
    let Ok(rd) = std::fs::read_dir(sysfs.join("class/drm")) else { return found };
    let mut connectors: Vec<PathBuf> = rd.flatten().map(|e| e.path()).collect();
    connectors.sort();
    for c in connectors {
        let name = c.file_name().unwrap_or_default().to_string_lossy().into_owned();
        let built_in = ["-eDP-", "-LVDS-", "-DSI-"].iter().any(|k| name.contains(k));
        if built_in || std::fs::read_to_string(c.join("status")).is_ok_and(|s| s.trim() != "connected") || !c.join("status").exists() {
            continue;
        }
        let i2c = |n: &str| n.strip_prefix("i2c-").is_some_and(|d| !d.is_empty() && d.bytes().all(|b| b.is_ascii_digit()));
        // DisplayPort's bus is the connector's own; others name theirs
        let own = std::fs::read_dir(&c).into_iter().flatten().flatten()
            .map(|e| e.file_name().to_string_lossy().into_owned()).find(|n| i2c(n));
        let named = || std::fs::canonicalize(c.join("ddc")).ok()
            .and_then(|p| p.file_name().map(|n| n.to_string_lossy().into_owned())).filter(|n| i2c(n));
        if let Some(n) = own.or_else(named) {
            if !found.contains(&n) {
                found.push(n);
            }
        }
    }
    found
}

fn open(bus: &str) -> Option<File> {
    let f = OpenOptions::new().read(true).write(true).open(Path::new("/dev").join(bus)).ok()?;
    // SAFETY: I2C_SLAVE takes a plain number
    (unsafe { libc::ioctl(f.as_raw_fd(), I2C_SLAVE as _, ADDRESS) } >= 0).then_some(f)
}

fn read(f: &mut File) -> Option<(u16, u16)> {
    (0..3).find_map(|_| {
        f.write_all(&message(&[0x01, BRIGHTNESS])).ok()?;
        std::thread::sleep(Duration::from_millis(50));
        let mut a = [0u8; 11];
        f.read_exact(&mut a).ok()?;
        std::thread::sleep(Duration::from_millis(50));
        answer(&a)
    })
}

fn level(now: u16, most: u16) -> u64 {
    (u64::from(now) * 100 + u64::from(most) / 2) / u64::from(most)
}

#[derive(Default)]
struct State {
    percent: Option<u64>,
    want: Option<u64>,
    looked: Option<Instant>,
    busy: bool,
}

static STATE: Mutex<State> = Mutex::new(State { percent: None, want: None, looked: None, busy: false });

fn state() -> std::sync::MutexGuard<'static, State> {
    STATE.lock().unwrap_or_else(std::sync::PoisonError::into_inner)
}

/// Talks to the monitors until nothing more is wanted of them.
fn talk(sysfs: PathBuf) {
    loop {
        let want = state().want.take();
        let mut percent = None;
        for bus in buses(&sysfs) {
            let Some(mut f) = open(&bus) else { continue };
            let Some((now, most)) = read(&mut f) else { continue };
            let mut is = level(now, most);
            if let Some(w) = want {
                let v = ((w * u64::from(most) + 50) / 100) as u16;
                let [hi, lo] = v.to_be_bytes();
                if v == now || f.write_all(&message(&[0x03, BRIGHTNESS, hi, lo])).is_ok() {
                    is = w;
                }
                std::thread::sleep(Duration::from_millis(50));
            }
            percent = percent.or(Some(is));
        }
        let mut s = state();
        s.looked = Some(Instant::now());
        if s.want.is_none() {
            s.percent = percent;
            s.busy = false;
            return;
        }
    }
}

fn start(s: &mut State, sysfs: &Path) {
    if !s.busy && crate::is_the_pc() {
        s.busy = true;
        let sysfs = sysfs.to_path_buf();
        std::thread::spawn(move || talk(sysfs));
    }
}

/// The monitors' brightness as last heard, in percent; None when none has
/// one (or none has answered yet: called once as encored starts).
pub fn brightness(sysfs: &Path) -> Option<u64> {
    let mut s = state();
    if s.looked.is_none_or(|t| t.elapsed() > LOOK_AGAIN) {
        start(&mut s, sysfs);
    }
    s.percent
}

/// Sets all monitors that can be set; false without one.
pub fn set(sysfs: &Path, percent: u64) -> bool {
    let mut s = state();
    if s.percent.is_none() {
        return false;
    }
    s.percent = Some(percent);
    s.want = Some(percent);
    start(&mut s, sysfs);
    true
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn what_goes_over_the_wire() {
        // the examples every DDC/CI description has: get and set brightness
        assert_eq!(message(&[0x01, 0x10]), [0x51, 0x82, 0x01, 0x10, 0xAC]);
        assert_eq!(message(&[0x03, 0x10, 0x00, 0x32]), [0x51, 0x84, 0x03, 0x10, 0x00, 0x32, 0x9A]);
        let mut a = vec![0x6E, 0x88, 0x02, 0x00, 0x10, 0x00, 0x00, 0x64, 0x00, 0x32];
        a.push(a.iter().fold(0x50, |x, b| x ^ b));
        assert_eq!(a[10], 0xF2);
        assert_eq!(answer(&a), Some((50, 100)));
        for i in 0..11 {
            let mut bad = a.clone();
            bad[i] ^= 1;
            assert_eq!(answer(&bad), None, "{i}");
        }
        assert_eq!(answer(&a[..10]), None);
        // "not supported" (result 1), and a monitor that answers nothing yet
        let mut no = a.clone();
        no[3] = 1;
        no[10] ^= 1;
        assert_eq!(answer(&no), None);
        assert_eq!(answer(&[0x6E, 0x80, 0xBE, 0, 0, 0, 0, 0, 0, 0, 0]), None);
        assert_eq!((level(50, 100), level(255, 255), level(1, 3)), (50, 100, 33));
    }

    #[test]
    fn only_connected_monitors_buses() {
        let d = std::env::temp_dir().join(format!("ddc-{}", std::process::id()));
        let drm = d.join("class/drm");
        let c = |n: &str, status: &str| {
            std::fs::create_dir_all(drm.join(n)).unwrap();
            std::fs::write(drm.join(n).join("status"), status).unwrap();
            drm.join(n)
        };
        for b in ["i2c-3", "i2c-4", "i2c-9"] {
            std::fs::create_dir_all(d.join("devices").join(b)).unwrap();
        }
        let link = |c: &Path, b: &str| std::os::unix::fs::symlink(d.join("devices").join(b), c.join("ddc")).unwrap();
        link(&c("card0-HDMI-A-1", "connected\n"), "i2c-3");
        link(&c("card0-HDMI-A-2", "disconnected\n"), "i2c-4");
        link(&c("card0-eDP-1", "connected\n"), "i2c-9");
        let dp = c("card0-DP-1", "connected\n");
        link(&dp, "i2c-4");
        std::fs::create_dir_all(dp.join("i2c-7")).unwrap();
        c("card0-DVI-I-1", "connected\n");
        std::fs::create_dir_all(drm.join("card0")).unwrap();
        assert_eq!(buses(&d), ["i2c-7", "i2c-3"]);
        assert!(buses(Path::new("/nonexistent")).is_empty());
        std::fs::remove_dir_all(&d).unwrap();
    }
}
