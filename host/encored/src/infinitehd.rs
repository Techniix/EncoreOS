// SPDX-License-Identifier: GPL-2.0-or-later
//! Infinite HD on request (owner's choice, 2026-12-19): the classic
//! software collection of Mihai Parparita's Infinite Mac, downloaded from
//! infinitemac.org when the person turns it on, never shipped with
//! EncoreOS. The download itself is tools/encoreos/infinitehd.py, run by
//! encoreos-infinite-hd.service; this starts and stops it and reports its
//! progress (status.json). The session puts the finished disk in Mac OS at
//! its next start.
//!
//! It needs EncoreOS installed: 2 GB do not fit in the memory of a live
//! start, so without the data partition on a disk it says so instead.

use std::path::Path;
use std::process::Command;

pub struct Status {
    pub state: String,
    pub percent: u64,
    pub message: String,
}

/// The data directory is on a real disk (not RAM), with room for the disk.
fn room(dir: &Path) -> Result<(), (&'static str, &'static str)> {
    let mounts = std::fs::read_to_string("/proc/mounts").unwrap_or_default();
    let on_disk = mounts.lines().any(|l| {
        let f: Vec<&str> = l.split_whitespace().collect();
        f.len() > 2 && f[1] == "/var/lib/encoreos" && f[2] == "ext4"
    });
    if !on_disk && std::env::var_os("ENCORED_ANY_DISK").is_none() {
        return Err(("needs-install", "Infinite HD needs EncoreOS installed on this computer (2 GB of disk space)."));
    }
    let mut s: libc::statvfs = unsafe { std::mem::zeroed() };
    let c = std::ffi::CString::new(dir.to_string_lossy().as_bytes()).unwrap_or_default();
    // SAFETY: c is a valid C string and s a writable statvfs
    if unsafe { libc::statvfs(c.as_ptr(), &mut s) } == 0
        && (s.f_bavail as u64) * (s.f_frsize as u64) < 2_300_000_000
        && !dir.join("infinite-hd/infinite-hd.dsk.part").exists()
    {
        return Err(("no-space", "There is not enough free space for Infinite HD (about 2 GB)."));
    }
    Ok(())
}

pub fn status(dir: &Path) -> Status {
    let text = std::fs::read_to_string(dir.join("infinite-hd/status.json")).unwrap_or_default();
    let field = |k: &str| -> String {
        // status.json is written by our own tool: a flat object
        let key = format!("\"{k}\": ");
        text.find(&key)
            .map(|i| {
                let rest = &text[i + key.len()..];
                if let Some(r) = rest.strip_prefix('"') {
                    r.split('"').next().unwrap_or("").to_string()
                } else {
                    rest.split([',', '}']).next().unwrap_or("").trim().to_string()
                }
            })
            .unwrap_or_default()
    };
    let state = if text.is_empty() { "none".to_string() } else { field("state") };
    let (done, total) = (field("done").parse::<u64>().unwrap_or(0), field("total").parse::<u64>().unwrap_or(0));
    let percent = if state == "ready" { 100 } else if total > 0 { done * 100 / total } else { 0 };
    Status { state, percent, message: field("message") }
}

/// On: start (or resume) the download, when there is room. Off: stop it;
/// what was downloaded stays, so turning it on again carries on.
pub fn apply(dir: &Path, on: bool) {
    let sc = std::env::var("ENCORED_SYSTEMCTL").unwrap_or_else(|_| "systemctl".into());
    if !on {
        let _ = Command::new(&sc).args(["stop", "encoreos-infinite-hd.service"]).status();
        return;
    }
    if status(dir).state == "ready" {
        return;
    }
    let _ = std::fs::create_dir_all(dir.join("infinite-hd"));
    match room(dir) {
        Ok(()) => {
            let _ = Command::new(&sc).args(["start", "--no-block", "encoreos-infinite-hd.service"]).status();
        }
        Err((state, message)) => {
            let _ = std::fs::write(dir.join("infinite-hd/status.json"),
                format!("{{\"state\": \"{state}\", \"done\": 0, \"total\": 0, \"message\": \"{message}\"}}"));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_the_tools_status() {
        let d = std::env::temp_dir().join(format!("encored-ihd-{}", std::process::id()));
        std::fs::create_dir_all(d.join("infinite-hd")).unwrap();
        assert_eq!(status(&d).state, "none");
        std::fs::write(d.join("infinite-hd/status.json"),
            r#"{"state": "downloading", "done": 1318, "total": 5273, "message": "Downloading Infinite HD: 24%", "time": 1}"#).unwrap();
        let s = status(&d);
        assert_eq!((s.state.as_str(), s.percent, s.message.as_str()), ("downloading", 24, "Downloading Infinite HD: 24%"));
        std::fs::write(d.join("infinite-hd/status.json"),
            r#"{"state": "ready", "done": 5273, "total": 5273, "message": "Infinite HD is from Infinite Mac", "time": 2}"#).unwrap();
        assert_eq!(status(&d).percent, 100);
    }
}
