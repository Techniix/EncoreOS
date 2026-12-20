// SPDX-License-Identifier: GPL-2.0-or-later
//! The boot service: the systems this PC can start, and starting another
//! one, from Mac OS (owner request 2026-12-19: "an applet that lets you
//! pick which system to start ... detect other operating systems").
//!
//! On a UEFI PC the firmware keeps the list: one Boot#### variable per
//! entry (a description and a device path), BootOrder (the default first)
//! and BootCurrent (the one running now). Restarting into another system
//! once sets BootNext, which the firmware uses for one start and then
//! clears; making one the default moves it to the front of BootOrder.
//! Nothing else is written. Entries that are not systems (network boot,
//! the firmware's own setup and shells, removable-media fallbacks with no
//! name) are left out of the list but never removed.
//!
//! PCs started the old (BIOS) way have no such list; there the list is
//! empty and Mac OS says why.

use std::fs;
use std::path::{Path, PathBuf};

/// The EFI global variable GUID, which Boot####, BootOrder, BootNext and
/// BootCurrent use.
const GLOBAL: &str = "8be4df61-93ca-11d2-aa0d-00e098032b8c";
/// non-volatile, boot-service and runtime access
const ATTRS: u32 = 0x7;

#[derive(Debug, Clone, PartialEq)]
pub struct System {
    /// the Boot#### number, as four hex digits
    pub id: String,
    pub name: String,
    /// windows, linux, encoreos, mac, other
    pub kind: String,
    pub current: bool,
    pub default: bool,
}

fn var(dir: &Path, name: &str) -> PathBuf {
    dir.join(format!("{name}-{GLOBAL}"))
}

/// A variable's data, without efivarfs' 4-byte attribute header.
fn read_var(dir: &Path, name: &str) -> Option<Vec<u8>> {
    let b = fs::read(var(dir, name)).ok()?;
    (b.len() >= 4).then(|| b[4..].to_vec())
}

fn u16s(b: &[u8]) -> Vec<u16> {
    b.chunks_exact(2).map(|c| u16::from_le_bytes([c[0], c[1]])).collect()
}

/// An EFI_LOAD_OPTION's description (UTF-16, after the attributes and
/// the device path length) and whether it is active.
fn load_option(b: &[u8]) -> Option<(String, bool)> {
    if b.len() < 8 {
        return None;
    }
    let attrs = u32::from_le_bytes([b[0], b[1], b[2], b[3]]);
    let desc: Vec<u16> = u16s(&b[6..]).into_iter().take_while(|&c| c != 0).collect();
    Some((String::from_utf16_lossy(&desc), attrs & 1 != 0))
}

fn kind_of(name: &str) -> Option<&'static str> {
    let n = name.to_lowercase();
    let skip = ["pxe", "network", "ipv4", "ipv6", "http boot", "setup", "shell", "diagnostic",
                "boot menu", "firmware", "uefi onboard", "recovery", "boot from file"];
    if skip.iter().any(|s| n.contains(s)) {
        return None;
    }
    Some(if n.contains("windows") {
        "windows"
    } else if n.contains("encoreos") {
        "encoreos"
    } else if n.contains("mac os") || n.contains("macos") {
        "mac"
    } else if ["ubuntu", "fedora", "debian", "linux", "arch", "mint", "opensuse", "pop!_os", "manjaro",
               "grub", "systemd-boot", "elementary", "zorin", "nixos", "gentoo", "void"]
        .iter()
        .any(|s| n.contains(s))
    {
        "linux"
    } else {
        "other"
    })
}

/// The systems the firmware can start, in its order (the default first).
pub fn systems(efivars: &Path) -> Vec<System> {
    let order = read_var(efivars, "BootOrder").map(|b| u16s(&b)).unwrap_or_default();
    let current = read_var(efivars, "BootCurrent").and_then(|b| u16s(&b).first().copied());
    let mut out = Vec::new();
    for (i, n) in order.iter().enumerate() {
        let id = format!("{n:04X}");
        let Some((name, active)) = read_var(efivars, &format!("Boot{id}")).and_then(|b| load_option(&b)) else {
            continue;
        };
        let Some(kind) = kind_of(&name) else { continue };
        if !active || name.trim().is_empty() {
            continue;
        }
        out.push(System {
            id,
            name: name.trim().to_string(),
            kind: kind.into(),
            current: current == Some(*n),
            default: i == 0,
        });
    }
    out
}

/// efivarfs makes existing variables immutable files; the flag is lifted
/// before writing (what chattr -i does), so a slip elsewhere cannot
/// delete a firmware variable.
fn make_writable(p: &Path) {
    use std::os::fd::AsRawFd;
    const FS_IOC_GETFLAGS: libc::c_ulong = 0x8008_6601;
    const FS_IOC_SETFLAGS: libc::c_ulong = 0x4008_6602;
    const FS_IMMUTABLE_FL: libc::c_int = 0x10;
    let Ok(f) = fs::File::open(p) else { return };
    let mut flags: libc::c_int = 0;
    // SAFETY: both ioctls take a pointer to an int on Linux
    unsafe {
        if libc::ioctl(f.as_raw_fd(), FS_IOC_GETFLAGS as _, &mut flags) == 0 && flags & FS_IMMUTABLE_FL != 0 {
            flags &= !FS_IMMUTABLE_FL;
            libc::ioctl(f.as_raw_fd(), FS_IOC_SETFLAGS as _, &flags);
        }
    }
}

/// Writes a variable through efivarfs (attributes, then the data).
fn write_var(efivars: &Path, name: &str, data: &[u8]) -> Result<(), String> {
    let p = var(efivars, name);
    if p.exists() {
        make_writable(&p);
    }
    let mut b = ATTRS.to_le_bytes().to_vec();
    b.extend_from_slice(data);
    fs::write(&p, b).map_err(|e| e.to_string())
}

fn parse_id(id: &str) -> Option<u16> {
    (id.len() == 4).then(|| u16::from_str_radix(id, 16).ok()).flatten()
}

/// Start `id` at the next start only.
pub fn set_next(efivars: &Path, id: &str) -> Result<(), String> {
    let n = parse_id(id).ok_or("no such system")?;
    if !systems(efivars).iter().any(|s| s.id == id) {
        return Err("no such system".into());
    }
    write_var(efivars, "BootNext", &n.to_le_bytes())
}

/// Start `id` by default: first in BootOrder, the others kept in order.
pub fn set_default(efivars: &Path, id: &str) -> Result<(), String> {
    let n = parse_id(id).ok_or("no such system")?;
    if !systems(efivars).iter().any(|s| s.id == id) {
        return Err("no such system".into());
    }
    let order = read_var(efivars, "BootOrder").map(|b| u16s(&b)).unwrap_or_default();
    let mut new = vec![n];
    new.extend(order.into_iter().filter(|&x| x != n));
    let bytes: Vec<u8> = new.iter().flat_map(|x| x.to_le_bytes()).collect();
    write_var(efivars, "BootOrder", &bytes)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn opt(name: &str, active: bool) -> Vec<u8> {
        let mut b = vec![0, 0, 0, 0];
        b.extend_from_slice(&(if active { 1u32 } else { 0 }).to_le_bytes());
        b.extend_from_slice(&4u16.to_le_bytes()); // device path length
        for c in name.encode_utf16().chain(std::iter::once(0)) {
            b.extend_from_slice(&c.to_le_bytes());
        }
        b.extend_from_slice(&[0x7f, 0xff, 4, 0]); // end of device path
        b
    }

    fn put(dir: &Path, name: &str, data: &[u8]) {
        let mut b = ATTRS.to_le_bytes().to_vec();
        b.extend_from_slice(data);
        fs::write(var(dir, name), b).unwrap();
    }

    fn pc() -> PathBuf {
        let d = std::env::temp_dir().join(format!("encored-boot-{}-{}", std::process::id(),
            std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap().as_nanos()));
        fs::create_dir_all(&d).unwrap();
        // a laptop: Windows first, network boot, EncoreOS on a stick (running), Ubuntu
        put(&d, "Boot0000", &opt("Windows Boot Manager", true)[4..]);
        put(&d, "Boot0001", &opt("UEFI: PXE IPv4 Realtek", true)[4..]);
        put(&d, "Boot0003", &opt("EncoreOS", true)[4..]);
        put(&d, "Boot0004", &opt("ubuntu", true)[4..]);
        put(&d, "Boot0005", &opt("Old Linux", false)[4..]);
        put(&d, "BootOrder", &[0, 0, 1, 0, 3, 0, 4, 0, 5, 0]);
        put(&d, "BootCurrent", &[3, 0]);
        d
    }

    #[test]
    fn lists_systems() {
        let d = pc();
        let s = systems(&d);
        let got: Vec<(&str, &str, &str, bool, bool)> =
            s.iter().map(|s| (s.id.as_str(), s.name.as_str(), s.kind.as_str(), s.current, s.default)).collect();
        assert_eq!(got, [
            ("0000", "Windows Boot Manager", "windows", false, true),
            ("0003", "EncoreOS", "encoreos", true, false),
            ("0004", "ubuntu", "linux", false, false),
        ]);
    }

    #[test]
    fn next_and_default() {
        let d = pc();
        set_next(&d, "0000").unwrap();
        assert_eq!(read_var(&d, "BootNext").unwrap(), [0, 0]);
        assert!(set_next(&d, "0001").is_err()); // not a system
        assert!(set_next(&d, "zz").is_err());
        set_default(&d, "0004").unwrap();
        assert_eq!(u16s(&read_var(&d, "BootOrder").unwrap()), [4, 0, 1, 3, 5]);
        assert!(systems(&d)[0].default && systems(&d)[0].id == "0004");
    }

    #[test]
    fn bios_pc_has_no_list() {
        assert!(systems(Path::new("/nonexistent/efivars")).is_empty());
    }
}
