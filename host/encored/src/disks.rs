// SPDX-License-Identifier: GPL-2.0-or-later
//! The `disks` service: what the Install EncoreOS app shows as possible
//! destinations (docs/design/boot-experience.md). Read-only: it lists the
//! PC's disks from sysfs and recognises the systems already on them from
//! each partition's first bytes, so the installer can dim and protect
//! them. Nothing here writes to a disk.
//!
//! The sysfs and /dev roots are parameters (State holds them, /sys and
//! /dev normally), so tests can use a fake tree.

use std::fs::File;
use std::io::Read;
use std::path::{Path, PathBuf};

/// Disks an installer may offer: SATA/USB (sd*), NVMe (nvme*n*), virtio
/// (vd*) and SD/eMMC (mmcblk*), not CD drives, loop, RAM or zram devices.
fn is_disk_name(n: &str) -> bool {
    let digits_after = |p: &str| n.strip_prefix(p).is_some_and(|r| !r.is_empty());
    (n.starts_with("sd") && n.len() >= 3 && n[2..].chars().all(|c| c.is_ascii_lowercase()))
        || (n.starts_with("vd") && n.len() >= 3 && n[2..].chars().all(|c| c.is_ascii_lowercase()))
        || (n.starts_with("nvme") && n.contains('n') && !n.contains('p') && digits_after("nvme"))
        || (n.starts_with("mmcblk") && !n.contains('p') && !n.contains("boot") && !n.contains("rpmb"))
}

pub fn list(sysfs: &Path) -> Vec<String> {
    let mut v: Vec<String> = std::fs::read_dir(sysfs.join("block"))
        .map(|d| d.filter_map(|e| e.ok()).map(|e| e.file_name().to_string_lossy().into_owned()).collect())
        .unwrap_or_default();
    v.retain(|n| is_disk_name(n));
    v.sort();
    v
}

pub struct Info {
    pub size_mb: u64,
    pub model: String,
    pub removable: bool,
    pub systems: Vec<String>,
    /// largest gap not covered by a partition, in MB (a whole empty disk
    /// counts as one gap; the first MiB and the GPT's backup at the end
    /// are left out)
    pub free_mb: u64,
}

fn read_trim(p: PathBuf) -> String {
    std::fs::read_to_string(p).map(|s| s.trim().to_string()).unwrap_or_default()
}

/// What a partition holds, from its first 4 KB: Windows (NTFS boot
/// sector, or an EFI partition with Microsoft's boot manager is left to
/// the NTFS one), EncoreOS (ext4 labelled ENCOREOS-DATA), Linux (other
/// ext2/3/4, btrfs, xfs, swap), Mac (HFS or HFS+).
fn system_on(head: &[u8]) -> Option<&'static str> {
    if head.len() < 4096 { return None; }
    if &head[3..11] == b"NTFS    " { return Some("Windows"); }
    if head[1080] == 0x53 && head[1081] == 0xef {
        // ext2/3/4 superblock magic; volume label at 1024 + 120
        let label = &head[1144..1160];
        let end = label.iter().position(|&b| b == 0).unwrap_or(16);
        return Some(if &label[..end] == b"ENCOREOS-DATA" { "EncoreOS" } else { "Linux" });
    }
    if &head[1024..1026] == b"BD" || &head[1024..1026] == b"H+" || &head[1024..1026] == b"HX" {
        return Some("Mac");
    }
    if &head[0..4] == b"XFSB" || &head[4086..4096] == b"SWAPSPACE2" { return Some("Linux"); }
    None
}

pub fn info(sysfs: &Path, dev: &Path, disk: &str) -> Option<Info> {
    if !list(sysfs).iter().any(|d| d == disk) { return None; }
    let blk = sysfs.join("block").join(disk);
    let sectors: u64 = read_trim(blk.join("size")).parse().unwrap_or(0);
    let model = read_trim(blk.join("device/model"));
    let removable = read_trim(blk.join("removable")) == "1";
    let mut parts: Vec<String> = std::fs::read_dir(&blk)
        .map(|d| d.filter_map(|e| e.ok()).map(|e| e.file_name().to_string_lossy().into_owned())
            .filter(|n| n.starts_with(disk) && n.len() > disk.len()).collect())
        .unwrap_or_default();
    parts.sort();
    // partitions as (start, length) in 512-byte sectors, from sysfs
    let mut used: Vec<(u64, u64)> = parts.iter()
        .filter_map(|p| {
            let start = read_trim(blk.join(p).join("start")).parse().ok()?;
            let len = read_trim(blk.join(p).join("size")).parse().ok()?;
            Some((start, len))
        })
        .collect();
    used.sort();
    let (mut at, mut gap) = (2048u64, 0u64);               // after the first MiB
    let end = sectors.saturating_sub(34);                  // before the backup GPT
    for (s, l) in &used {
        if *s > at { gap = gap.max(s - at); }
        at = at.max(s + l);
    }
    if end > at { gap = gap.max(end - at); }
    let mut systems: Vec<String> = Vec::new();
    if parts.is_empty() {
        // no partition table: a file system may fill the whole disk
        let mut head = vec![0u8; 4096];
        if File::open(dev.join(disk)).and_then(|mut f| f.read_exact(&mut head)).is_ok() {
            if let Some(s) = system_on(&head) {
                systems.push(s.to_string());
                gap = 0;
            } else if head.iter().any(|&b| b != 0) {
                gap = 0;    // something unknown is there: not free space
            }
        } else {
            gap = 0;        // cannot look: never offer it as free
        }
    }
    for p in parts {
        let mut head = vec![0u8; 4096];
        let ok = File::open(dev.join(&p)).and_then(|mut f| f.read_exact(&mut head)).is_ok();
        let found = if ok { system_on(&head) } else { None };
        if let Some(s) = found.filter(|s| !systems.iter().any(|x| x == s)) {
            systems.push(s.to_string());
        }
    }
    Some(Info { size_mb: sectors * 512 / (1024 * 1024), model, removable, systems, free_mb: gap * 512 / (1024 * 1024) })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names() {
        for n in ["sda", "sdab", "vda", "nvme0n1", "mmcblk0"] { assert!(is_disk_name(n), "{n}"); }
        for n in ["sda1", "sr0", "loop0", "ram0", "zram0", "nvme0n1p1", "mmcblk0p1", "mmcblk0boot0", "dm-0"] {
            assert!(!is_disk_name(n), "{n}");
        }
    }

    #[test]
    fn recognises_systems() {
        let mut h = vec![0u8; 4096];
        h[3..11].copy_from_slice(b"NTFS    ");
        assert_eq!(system_on(&h), Some("Windows"));
        let mut h = vec![0u8; 4096];
        h[1080] = 0x53; h[1081] = 0xef;
        assert_eq!(system_on(&h), Some("Linux"));
        h[1144..1157].copy_from_slice(b"ENCOREOS-DATA");
        assert_eq!(system_on(&h), Some("EncoreOS"));
        let mut h = vec![0u8; 4096];
        h[1024..1026].copy_from_slice(b"H+");
        assert_eq!(system_on(&h), Some("Mac"));
        assert_eq!(system_on(&vec![0u8; 4096]), None);
    }
}
