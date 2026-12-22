// SPDX-License-Identifier: GPL-2.0-or-later
//! EncoreOS's own Mac programs, as this version of the system ships them
//! (/usr/share/encoreos/mac, MacBinary files laid out as on Macintosh HD).
//!
//! A new disk is made with them in place; a disk that is already there
//! keeps the programs of the version it was made with, so after an update
//! EncoreOS Disks compares them with this list and brings over the ones
//! that changed (os/pcdisks/programs.c). The PC never writes to Mac OS's
//! disk for this: Mac OS does it, while it runs.

use std::path::{Path, PathBuf};
use std::sync::OnceLock;

pub struct Program {
    /// where it belongs on the disk, colons between folders
    pub path: String,
    kind: [u8; 8],
    flags: u16,
    /// the data and the resource fork
    forks: [Vec<u8>; 2],
    crc: u32,
}

/// The CRC-32 of zlib and PNG.
pub fn crc32(mut crc: u32, data: &[u8]) -> u32 {
    crc = !crc;
    for b in data {
        crc ^= u32::from(*b);
        for _ in 0..8 {
            crc = if crc & 1 != 0 { (crc >> 1) ^ 0xEDB8_8320 } else { crc >> 1 };
        }
    }
    !crc
}

/// A MacBinary file's type and creator, Finder flags and forks.
fn macbinary(b: &[u8]) -> Option<([u8; 8], u16, [Vec<u8>; 2])> {
    let long = |o: usize| b.get(o..o + 4).map(|x| u32::from_be_bytes(x.try_into().unwrap()) as usize);
    if b.len() < 128 || b[0] != 0 || b[1] == 0 || b[1] > 63 || b[74] != 0 {
        return None;
    }
    let (dlen, rlen) = (long(83)?, long(87)?);
    let extra = usize::from(u16::from_be_bytes([b[120], b[121]]));      // MacBinary II's second header
    let data = 128 + extra.div_ceil(128) * 128;
    let rsrc = data + dlen.div_ceil(128) * 128;
    Some((b[65..73].try_into().ok()?, u16::from_be_bytes([b[73], b[101]]),
          [b.get(data..data.checked_add(dlen)?)?.to_vec(), b.get(rsrc..rsrc.checked_add(rlen)?)?.to_vec()]))
}

fn collect(dir: &Path, folder: &str, out: &mut Vec<Program>) {
    let mut names: Vec<_> = std::fs::read_dir(dir).into_iter().flatten().flatten().collect();
    names.sort_by_key(|e| e.file_name());
    for e in names {
        let Ok(name) = e.file_name().into_string() else { continue };
        if e.path().is_dir() {
            collect(&e.path(), &format!("{folder}{name}:"), out);
        } else if let Some(stem) = name.strip_suffix(".bin") {
            let Some((kind, flags, forks)) = std::fs::read(e.path()).ok().and_then(|b| macbinary(&b)) else { continue };
            // a text file is a program's settings, the person's once it is there
            if kind.starts_with(b"TEXT") || kind.starts_with(b"pref") {
                continue;
            }
            let crc = crc32(crc32(0, &forks[0]), &forks[1]);
            out.push(Program { path: format!("{folder}{stem}"), kind, flags, forks, crc });
        }
    }
}

pub fn load(dir: &Path) -> Vec<Program> {
    let mut v = Vec::new();
    collect(dir, "", &mut v);
    v
}

/// The system's programs, read once: they only change with the system.
pub fn all() -> &'static [Program] {
    static ALL: OnceLock<Vec<Program>> = OnceLock::new();
    ALL.get_or_init(|| load(&std::env::var_os("ENCORED_MAC_PROGRAMS").map(PathBuf::from)
        .unwrap_or_else(|| "/usr/share/encoreos/mac".into())))
}

const PAGE: usize = 24;
const PIECE: usize = 4096;

/// From number `from` on, up to 24 lines: path TAB type and creator (hex)
/// TAB Finder flags TAB data length TAB resource length TAB CRC-32 of both.
pub fn list(programs: &[Program], from: u64) -> Vec<String> {
    programs.iter().skip(from as usize).take(PAGE).map(|p| {
        let kind: String = p.kind.iter().map(|b| format!("{b:02x}")).collect();
        format!("{}\t{kind}\t{:04x}\t{}\t{}\t{:08x}", p.path, p.flags, p.forks[0].len(), p.forks[1].len(), p.crc)
    }).collect()
}

/// Up to 4096 bytes of a program's data (0) or resource (1) fork.
pub fn read(programs: &[Program], path: &str, fork: u64, offset: u64) -> Option<Vec<u8>> {
    let p = programs.iter().find(|p| p.path == path)?;
    let f = p.forks.get(fork as usize)?;
    let start = (offset as usize).min(f.len());
    Some(f[start..(start + PIECE).min(f.len())].to_vec())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn programs_are_listed_and_read() {
        assert_eq!(crc32(0, b"123456789"), 0xCBF4_3926);
        assert_eq!(crc32(crc32(0, b"1234"), b"56789"), 0xCBF4_3926);
        let t = std::env::temp_dir().join(format!("encored-programs-{}", std::process::id()));
        std::fs::create_dir_all(t.join("System Folder/Extensions")).unwrap();
        let mut b = vec![0u8; 128];
        b[1] = 4;
        b[2..6].copy_from_slice(b"Test");
        b[65..73].copy_from_slice(b"APPLEnXX");
        b[73] = 0x20;
        b[83..87].copy_from_slice(&5000u32.to_be_bytes());
        b[87..91].copy_from_slice(&3u32.to_be_bytes());
        b.extend(vec![7u8; 5000]);
        b.resize(128 + 5120, 0);
        b.extend(b"abc");
        std::fs::write(t.join("System Folder/Extensions/Test.bin"), &b).unwrap();
        let mut options = b.clone();
        options[65..69].copy_from_slice(b"TEXT");
        std::fs::write(t.join("Options.bin"), &options).unwrap();
        std::fs::write(t.join("ReadMe.txt"), "no program").unwrap();
        std::fs::write(t.join("Broken.bin"), &b[..200]).unwrap();
        let p = load(&t);
        assert_eq!(list(&p, 0).len(), 1);
        assert!(list(&p, 1).is_empty());
        let l = &list(&p, 0)[0];
        assert!(l.starts_with("System Folder:Extensions:Test\t4150504c456e5858\t2000\t5000\t3\t"), "{l}");
        assert_eq!(read(&p, "System Folder:Extensions:Test", 0, 4096).unwrap().len(), 904);
        assert_eq!(read(&p, "System Folder:Extensions:Test", 1, 0).unwrap(), b"abc");
        assert!(read(&p, "System Folder:Extensions:Test", 1, 99).unwrap().is_empty());
        assert!(read(&p, "../etc/passwd", 0, 0).is_none());
        assert!(read(&p, "System Folder:Extensions:Test", 2, 0).is_none());
        std::fs::remove_dir_all(t).unwrap();
    }
}
