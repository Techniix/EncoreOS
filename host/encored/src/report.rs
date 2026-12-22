// SPDX-License-Identifier: GPL-2.0-or-later
//! `system.save_report`: a text report about the PC and EncoreOS, saved
//! to a USB stick, for when something does not work on a real PC (no
//! sound, a missing disk, a display problem) and the person testing has
//! no other way to get logs off the machine: EncoreOS has no shell and no
//! login, by design.
//!
//! Only on the person's request (EncoreOS control panel, Startup, "Save a
//! Report to a USB Stick..."), only to a removable USB disk with a FAT,
//! exFAT or NTFS file system that is not already in use, and only one new
//! file in its top folder. The report holds hardware names, driver and
//! system logs and EncoreOS's settings: no files of the person's, no
//! network names or passwords (Wi-Fi profiles are never read).

use crate::within::Within;
use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::process::Command;

/// A partition (or whole stick) the report can go on.
#[derive(Debug, PartialEq)]
pub struct Target {
    pub dev: PathBuf,
    pub fstype: &'static str,
}

/// The file system on a block device, from its boot sector.
pub fn fs_of(sector: &[u8]) -> Option<&'static str> {
    if sector.len() < 512 || sector[510] != 0x55 || sector[511] != 0xAA {
        return None;
    }
    if &sector[3..11] == b"EXFAT   " {
        return Some("exfat");
    }
    if &sector[3..11] == b"NTFS    " {
        return Some("ntfs3");
    }
    if &sector[0x52..0x5A] == b"FAT32   " || &sector[0x36..0x3B] == b"FAT16" || &sector[0x36..0x3B] == b"FAT12" {
        return Some("vfat");
    }
    None
}

fn read(p: &Path) -> String {
    std::fs::read_to_string(p).unwrap_or_default().trim().to_string()
}

/// USB disks that can take the report: removable or on the USB bus, their
/// partitions (or the whole disk when it has none) with a file system we
/// can write, not mounted, not the EncoreOS media itself.
pub fn targets(sysfs: &Path, dev: &Path, mounts: &str, avoid: &[String]) -> Vec<Target> {
    let mut out = Vec::new();
    let Ok(entries) = std::fs::read_dir(sysfs.join("block")) else { return out };
    let mut disks: Vec<String> = entries.flatten().map(|e| e.file_name().to_string_lossy().into_owned()).collect();
    disks.sort();
    for disk in disks {
        if !disk.starts_with("sd") || avoid.iter().any(|a| a == &disk) {
            continue;
        }
        let d = sysfs.join("block").join(&disk);
        let usb = std::fs::canonicalize(d.join("device")).map(|p| p.to_string_lossy().contains("/usb")).unwrap_or(false);
        if read(&d.join("removable")) != "1" && !usb {
            continue;
        }
        let mut parts: Vec<String> = std::fs::read_dir(&d)
            .map(|r| r.flatten().map(|e| e.file_name().to_string_lossy().into_owned()).filter(|n| n.starts_with(&disk)).collect())
            .unwrap_or_default();
        parts.sort();
        if parts.is_empty() {
            parts.push(disk.clone());
        }
        for p in parts {
            let node = dev.join(&p);
            if mounts.lines().any(|l| l.split_whitespace().next() == Some(&node.to_string_lossy())) {
                continue;
            }
            let mut sector = vec![0u8; 512];
            let ok = std::fs::File::open(&node)
                .and_then(|mut f| std::io::Read::read_exact(&mut f, &mut sector))
                .is_ok();
            if let (true, Some(fs)) = (ok, fs_of(&sector)) {
                out.push(Target { dev: node, fstype: fs });
            }
        }
    }
    out
}

fn run(out: &mut String, title: &str, prog: &str, args: &[&str], max: usize) {
    let _ = writeln!(out, "\n===== {title} ({prog} {}) =====", args.join(" "));
    match Command::new(prog).args(args).env("LC_ALL", "C").output_within(20) {
        Ok(o) => {
            let mut t = String::from_utf8_lossy(&o.stdout).into_owned();
            t.push_str(&String::from_utf8_lossy(&o.stderr));
            if t.len() > max {
                // keep the end: the latest lines say the most
                let cut = t.len() - max;
                let cut = (cut..t.len()).find(|&i| t.is_char_boundary(i)).unwrap_or(t.len());
                t = format!("[... {cut} bytes left out ...]\n{}", &t[cut..]);
            }
            out.push_str(&t);
        }
        Err(e) => {
            let _ = writeln!(out, "(not available: {e})");
        }
    }
}

fn file(out: &mut String, title: &str, path: &str) {
    let _ = writeln!(out, "\n===== {title} ({path}) =====");
    out.push_str(&std::fs::read_to_string(path).unwrap_or_else(|e| format!("(not available: {e})\n")));
}

/// PCI and USB devices from sysfs: ids, class and the driver in use.
fn devices(sysfs: &Path) -> String {
    let mut s = String::new();
    let _ = writeln!(s, "\n===== PCI devices (vendor:device class driver) =====");
    if let Ok(r) = std::fs::read_dir(sysfs.join("bus/pci/devices")) {
        let mut v: Vec<_> = r.flatten().map(|e| e.path()).collect();
        v.sort();
        for p in v {
            let drv = std::fs::read_link(p.join("driver")).ok()
                .and_then(|l| l.file_name().map(|n| n.to_string_lossy().into_owned()))
                .unwrap_or_else(|| "-".into());
            let _ = writeln!(s, "{} {}:{} {} {}", p.file_name().unwrap_or_default().to_string_lossy(),
                             read(&p.join("vendor")).trim_start_matches("0x"), read(&p.join("device")).trim_start_matches("0x"),
                             read(&p.join("class")), drv);
        }
    }
    let _ = writeln!(s, "\n===== USB devices (vendor:product name) =====");
    if let Ok(r) = std::fs::read_dir(sysfs.join("bus/usb/devices")) {
        let mut v: Vec<_> = r.flatten().map(|e| e.path()).filter(|p| p.join("idVendor").exists()).collect();
        v.sort();
        for p in v {
            let _ = writeln!(s, "{} {}:{} {} {}", p.file_name().unwrap_or_default().to_string_lossy(),
                             read(&p.join("idVendor")), read(&p.join("idProduct")),
                             read(&p.join("manufacturer")), read(&p.join("product")));
        }
    }
    let _ = writeln!(s, "\n===== Displays (connector status modes) =====");
    if let Ok(r) = std::fs::read_dir(sysfs.join("class/drm")) {
        let mut v: Vec<_> = r.flatten().map(|e| e.path()).filter(|p| p.join("status").exists()).collect();
        v.sort();
        for p in v {
            let modes = read(&p.join("modes")).lines().take(3).collect::<Vec<_>>().join(" ");
            let edid = std::fs::read(p.join("edid")).unwrap_or_default();
            let size = if edid.len() > 22 { format!("{}x{} cm", edid[21], edid[22]) } else { "-".into() };
            let _ = writeln!(s, "{} {} {} {}", p.file_name().unwrap_or_default().to_string_lossy(), read(&p.join("status")), size, modes);
        }
    }
    s
}

/// The report's text.
pub fn text(sysfs: &Path, settings_dir: &Path) -> String {
    let mut out = String::from("EncoreOS report: hardware, drivers and logs from this start of EncoreOS.\n");
    file(&mut out, "EncoreOS", "/etc/os-release");
    file(&mut out, "Kernel command line", "/proc/cmdline");
    run(&mut out, "Kernel", "uname", &["-a"], 4096);
    file(&mut out, "Memory", "/proc/meminfo");
    out.push_str(&devices(sysfs));
    // touchpads, mice and keyboards: which the kernel found, and whether
    // EncoreOS's touchpad helper took them (encoreos-touchpad@*)
    file(&mut out, "Input devices", "/proc/bus/input/devices");
    run(&mut out, "Touchpad helper", "systemctl", &["status", "--no-pager", "-n", "40", "encoreos-touchpad@*"], 32 << 10);
    run(&mut out, "Linux apps' window server", "systemctl",
        &["status", "--no-pager", "-n", "40", "encoreos-linux-apps", "encoreos-afp"], 32 << 10);
    file(&mut out, "Sound cards", "/proc/asound/cards");
    run(&mut out, "Sound (PipeWire)", "wpctl", &["status"], 32 << 10);
    run(&mut out, "Network devices", "nmcli", &["-t", "-f", "DEVICE,TYPE,STATE", "device"], 8 << 10);
    run(&mut out, "Disks", "lsblk", &["-o", "NAME,SIZE,TYPE,FSTYPE,LABEL,MOUNTPOINT,MODEL,TRAN"], 16 << 10);
    file(&mut out, "Mounts", "/proc/mounts");
    out.push_str(&format!("\n===== EncoreOS settings ({}) =====\n", settings_dir.join("settings.conf").display()));
    out.push_str(&std::fs::read_to_string(settings_dir.join("settings.conf")).unwrap_or_else(|_| "(none saved)\n".into()));
    run(&mut out, "Services that failed", "systemctl", &["--failed", "--no-pager"], 8 << 10);
    run(&mut out, "Kernel messages", "dmesg", &[], 2 << 20);
    run(&mut out, "System log since start", "journalctl", &["-b", "--no-pager", "-o", "short-monotonic"], 6 << 20);
    out
}

/// Save the report on the first usable USB stick; returns the stick's
/// device and the file name.
pub fn save(sysfs: &Path, dev: &Path, settings_dir: &Path, run_dir: &Path) -> Result<(String, String), (String, String)> {
    let mounts = std::fs::read_to_string("/proc/mounts").unwrap_or_default();
    // the EncoreOS media itself (where the Mac OS disc was found) stays out
    let avoid: Vec<String> = std::fs::read_to_string(run_dir.join("macdisc"))
        .ok()
        .and_then(|t| t.split_whitespace().next().map(|d| d.trim_start_matches("/dev/").to_string()))
        .into_iter()
        .collect();
    let list = targets(sysfs, dev, &mounts, &avoid);
    let Some(t) = list.first() else {
        return Err(("no-stick".into(),
                    "Plug in a USB stick formatted as FAT, exFAT or NTFS, then try again.".into()));
    };
    let mnt = run_dir.join("report-stick");
    let _ = std::fs::create_dir_all(&mnt);
    let m = Command::new("mount").args(["-t", t.fstype, "-o", "rw,noatime"]).arg(&t.dev).arg(&mnt).output_within(20);
    match m {
        Ok(o) if o.status.success() => {}
        Ok(o) => return Err(("mount".into(), String::from_utf8_lossy(&o.stderr).trim().to_string())),
        Err(e) => return Err(("mount".into(), e.to_string())),
    }
    let stamp = Command::new("date").arg("+%Y-%m-%d %H%M").output_within(20).ok()
        .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string())
        .unwrap_or_else(|| "now".into());
    let name = format!("EncoreOS Report {stamp}.txt");
    let body = text(sysfs, settings_dir).replace('\n', "\r\n");     // readable in Notepad too
    let w = std::fs::write(mnt.join(&name), body);
    let _ = Command::new("sync").status();
    let u = Command::new("umount").arg(&mnt).status();
    match (w, u) {
        (Ok(()), Ok(s)) if s.success() => Ok((t.dev.to_string_lossy().into_owned(), name)),
        (Err(e), _) => Err(("io".into(), e.to_string())),
        _ => Err(("io".into(), "the stick could not be put away; wait a moment before removing it".into())),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sector(at: usize, sig: &[u8]) -> Vec<u8> {
        let mut s = vec![0u8; 512];
        s[at..at + sig.len()].copy_from_slice(sig);
        s[510] = 0x55;
        s[511] = 0xAA;
        s
    }

    #[test]
    fn file_systems_by_boot_sector() {
        assert_eq!(fs_of(&sector(0x52, b"FAT32   ")), Some("vfat"));
        assert_eq!(fs_of(&sector(0x36, b"FAT16   ")), Some("vfat"));
        assert_eq!(fs_of(&sector(3, b"EXFAT   ")), Some("exfat"));
        assert_eq!(fs_of(&sector(3, b"NTFS    ")), Some("ntfs3"));
        assert_eq!(fs_of(&sector(3, b"MSDOS5.0")), None);
        assert_eq!(fs_of(&vec![0u8; 512]), None);
    }

    #[test]
    fn report_text_has_every_section() {
        let t = text(Path::new("/sys"), Path::new("/nonexistent"));
        for s in ["Memory", "PCI devices", "USB devices", "Displays", "Sound cards", "EncoreOS settings", "Kernel messages", "System log"] {
            assert!(t.contains(&format!("===== {s}")), "{s} missing");
        }
        assert!(t.contains("(none saved)"));
    }

    #[test]
    fn only_free_usb_sticks_with_a_known_file_system() {
        let root = std::env::temp_dir().join(format!("encored-report-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let b = root.join("sys/block");
        // sdb: a USB stick with one FAT32 partition; sdc: removable, mounted;
        // sda: internal disk; sdd: the EncoreOS media; sde: stick, ext4
        for (d, rem) in [("sda", "0"), ("sdb", "1"), ("sdc", "1"), ("sdd", "1"), ("sde", "1")] {
            std::fs::create_dir_all(b.join(d)).unwrap();
            std::fs::write(b.join(d).join("removable"), rem).unwrap();
        }
        std::fs::create_dir_all(b.join("sdb/sdb1")).unwrap();
        std::fs::create_dir_all(b.join("sdc/sdc1")).unwrap();
        std::fs::create_dir_all(root.join("dev")).unwrap();
        std::fs::write(root.join("dev/sda"), sector(0x52, b"FAT32   ")).unwrap();
        std::fs::write(root.join("dev/sdb1"), sector(0x52, b"FAT32   ")).unwrap();
        std::fs::write(root.join("dev/sdc1"), sector(3, b"EXFAT   ")).unwrap();
        std::fs::write(root.join("dev/sdd"), sector(0x52, b"FAT32   ")).unwrap();
        std::fs::write(root.join("dev/sde"), vec![0u8; 512]).unwrap();
        let mounts = format!("{} /media/x exfat rw 0 0\n", root.join("dev/sdc1").display());
        let t = targets(&root.join("sys"), &root.join("dev"), &mounts, &["sdd".to_string()]);
        assert_eq!(t, vec![Target { dev: root.join("dev/sdb1"), fstype: "vfat" }]);
    }
}
