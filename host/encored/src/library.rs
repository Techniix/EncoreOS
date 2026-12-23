// SPDX-License-Identifier: GPL-2.0-or-later
//! The Software Library (owner request, 2026-12-19): classic Mac software
//! from the Macintosh Garden, through Infinite Mac's catalogue and proxy
//! (tools/encoreos/library.py does the work). Downloads land in
//! /var/lib/encoreos/Downloads, which pcdisks serves to Mac OS as the
//! "Downloads" disk.

use crate::within::Within;
use std::path::{Path, PathBuf};
use std::process::{Child, Stdio};
use std::sync::Mutex;

use crate::linuxwin::pytool;

pub fn downloads_dir(state_dir: &Path) -> PathBuf {
    state_dir.join("Downloads")
}

fn env(state_dir: &Path, c: &mut std::process::Command) {
    c.env("ENCOREOS_LIBRARY", state_dir.join("library"));
    c.env("ENCOREOS_DOWNLOADS", downloads_dir(state_dir));
}

pub struct Library {
    job: Mutex<Option<Child>>,     // an update or a download, one at a time
}

impl Library {
    pub fn new() -> Library {
        Library { job: Mutex::new(None) }
    }

    fn busy(&self) -> bool {
        let mut g = self.job.lock().unwrap();
        match g.as_mut() {
            Some(c) => match c.try_wait() {
                Ok(None) => true,
                _ => { *g = None; false }
            },
            None => false,
        }
    }

    fn start(&self, state_dir: &Path, args: &[&str]) -> Result<(), (String, String)> {
        if self.busy() {
            return Err(("busy".into(), "The Software Library is still busy with the last request; wait a moment.".into()));
        }
        let mut c = pytool("encoreos.library", args);
        env(state_dir, &mut c);
        let child = c.stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null())
            .spawn().map_err(|e| ("failed".to_string(), e.to_string()))?;
        *self.job.lock().unwrap() = Some(child);
        Ok(())
    }

    /// Search; while the catalogue is first being fetched, error "updating".
    pub fn search(&self, state_dir: &Path, words: &str) -> Result<Vec<String>, (String, String)> {
        if words.trim().is_empty() || words.len() > 100 {
            return Err(("bad-args".into(), "Type a few words to search for.".into()));
        }
        if !state_dir.join("library/index.json").exists() || !state_dir.join("library/details.json").exists() {
            if !self.busy() {
                self.start(state_dir, &["update"])?;
            }
            return Err(("updating".into(), "Getting the Macintosh Garden's catalogue (about 25 MB, once a week)...".into()));
        }
        let mut c = pytool("encoreos.library", &["search", words]);
        env(state_dir, &mut c);
        let out = c.output_within(90).map_err(|e| ("failed".to_string(), e.to_string()))?;
        if !out.status.success() {
            return Err(("failed".into(), "The library could not be searched.".into()));
        }
        // a weekly refresh, in the background
        if !self.busy() {
            let _ = self.start(state_dir, &["update"]);
        }
        Ok(String::from_utf8_lossy(&out.stdout).lines().filter(|l| !l.is_empty()).map(String::from).collect())
    }

    pub fn details(&self, state_dir: &Path, item: &str) -> Result<Vec<String>, (String, String)> {
        if !valid_item(item) {
            return Err(("bad-args".into(), "That is not a library item.".into()));
        }
        let mut c = pytool("encoreos.library", &["details", item]);
        env(state_dir, &mut c);
        let out = c.output_within(90).map_err(|e| ("failed".to_string(), e.to_string()))?;
        if !out.status.success() {
            return Err(("failed".into(), "The item's details could not be read.".into()));
        }
        Ok(String::from_utf8_lossy(&out.stdout).lines().map(String::from).collect())
    }

    pub fn download(&self, state_dir: &Path, item: &str, file: &str) -> Result<(), (String, String)> {
        if !valid_item(item) || file.is_empty() || file.len() > 255 || file.contains('\n') {
            return Err(("bad-args".into(), "That is not a library file.".into()));
        }
        // the tool checks the file belongs to the item; it is passed as one
        // argument, never through a shell
        self.start(state_dir, &["download", item, file])
    }
}

fn valid_item(s: &str) -> bool {
    let (kind, num) = s.split_once('/').unwrap_or(("", ""));
    matches!(kind, "apps" | "games") && !num.is_empty() && num.len() < 7 && num.bytes().all(|b| b.is_ascii_digit())
}

/// The last download: state (none, downloading, done, failed), percent,
/// message, file name.
pub fn status(state_dir: &Path) -> (String, u64, String, String) {
    let text = std::fs::read_to_string(state_dir.join("library/download.json")).unwrap_or_default();
    if text.is_empty() {
        return ("none".into(), 0, String::new(), String::new());
    }
    let field = |k: &str| -> String {
        let key = format!("\"{k}\": ");
        text.find(&key).map(|i| {
            let rest = &text[i + key.len()..];
            match rest.strip_prefix('"') {
                Some(r) => {
                    // up to the closing quote that is not escaped
                    let mut out = String::new();
                    let mut esc = false;
                    for ch in r.chars() {
                        if esc { out.push(ch); esc = false; }
                        else if ch == '\\' { esc = true; }
                        else if ch == '"' { break; }
                        else { out.push(ch); }
                    }
                    out
                }
                None => rest.split([',', '}']).next().unwrap_or("").trim().to_string(),
            }
        }).unwrap_or_default()
    };
    (field("state"), field("percent").parse().unwrap_or(0), field("message"), field("file"))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn restore_points_from_the_tool() {
        let r = restore_list("request\tback\t20261223-120000\npoint\t20261223-120000\t2026-12-23 12:00\t1.2 GB\tSaved by you\n");
        assert_eq!((r.asked.as_str(), r.asked_id.as_str()), ("back", "20261223-120000"));
        assert_eq!(r.points, ["20261223-120000\t2026-12-23 12:00\t1.2 GB\tSaved by you"]);
        assert_eq!(restore_list("request\n"), Restore::default());
        assert!(restore("ask", "format", "", std::path::Path::new("/nonexistent"), &[]).is_err());
        // a backup needs a disk of the PC that is on the desktop
        let share = crate::pcdisks::Volume { name: "Music".into(), dev: "//nas/music".into(), fs: "cifs".into(),
            mountpoint: "/x".into(), readonly: false, removable: false };
        assert_eq!(restore("ask", "backup", "Music", std::path::Path::new("/nonexistent"), &[share]).err().as_deref(),
            Some("The disk is not connected any more."));
    }


    #[test]
    fn items_and_status() {
        assert!(valid_item("games/4200") && valid_item("apps/0"));
        assert!(!valid_item("games/../1") && !valid_item("x/1") && !valid_item("apps/") && !valid_item("apps/1a"));
        let d = std::env::temp_dir().join(format!("encored-lib-{}", std::process::id()));
        std::fs::create_dir_all(d.join("library")).unwrap();
        std::fs::write(d.join("library/download.json"),
            r#"{"state": "done", "percent": 100, "message": "\"A\" is in the Downloads disk.", "file": "A.sit"}"#).unwrap();
        assert_eq!(status(&d), ("done".into(), 100, "\"A\" is in the Downloads disk.".into(), "A.sit".into()));
        let _ = std::fs::remove_dir_all(d);
    }
}

/// What restore.list says.
#[derive(Default, Debug, PartialEq)]
pub struct Restore {
    pub points: Vec<String>,
    pub asked: String,
    pub asked_id: String,
}

fn restore_list(out: &str) -> Restore {
    let mut r = Restore::default();
    for l in out.lines() {
        if let Some(p) = l.strip_prefix("point\t") {
            r.points.push(p.to_string());
        } else if let Some(q) = l.strip_prefix("request\t") {
            let mut w = q.split('\t');
            r.asked = w.next().unwrap_or_default().to_string();
            r.asked_id = w.next().unwrap_or_default().to_string();
        }
    }
    r
}

/// Restore points of Macintosh HD (tools/encoreos/restore.py). They are made
/// and used by the session while Mac OS is not running; from here they are
/// listed, asked for and thrown away.
///
/// Backups on the PC's disks (tools/encoreos/backup.py) are listed and used
/// like them; `disks` are the ones Mac OS shows.
pub fn restore(what: &str, ask: &str, id: &str, data: &std::path::Path, disks: &[crate::pcdisks::Volume]) -> Result<Option<Restore>, String> {
    let dev = disks.iter().filter(|v| v.name == id && matches!(v.kind(), 'p' | 'u')).map(|v| format!("/dev/{}", v.dev)).next();
    let args: Vec<&str> = match (what, ask) {
        ("list", _) => vec!["list"],
        ("ask", "make") => vec!["ask-make"],
        ("ask", "back") => vec!["ask-back", id],
        ("ask", "backup") => vec!["ask-backup", dev.as_deref().ok_or("The disk is not connected any more.")?],
        ("ask", "cancel") => vec!["cancel"],
        ("remove", _) => vec!["remove", id],
        _ => return Err("no such request".into()),
    };
    // the PC's own disks and sticks; not network shares ("//server/share")
    let names: String = disks.iter().filter(|v| matches!(v.kind(), 'p' | 'u')).map(|v| format!("/dev/{}\t{}\n", v.dev, v.name)).collect();
    let out = pytool("encoreos.restore", &args).env("ENCOREOS_DATA", data).env("ENCOREOS_PC_DISKS", names)
        .output_within(60).map_err(|e| e.to_string())?;
    if !out.status.success() {
        let e = String::from_utf8_lossy(&out.stderr);
        return Err(e.lines().last().unwrap_or("that did not work").to_string());
    }
    Ok((what == "list").then(|| restore_list(&String::from_utf8_lossy(&out.stdout))))
}

/// EncoreOS updates (tools/encoreos/update.py): check now, install in the
/// background (one at a time), the last job's progress.
pub struct Updates {
    job: Mutex<Option<Child>>,
}

impl Updates {
    pub fn new() -> Updates {
        Updates { job: Mutex::new(None) }
    }

    pub fn check(&self) -> Result<Vec<String>, (String, String)> {
        let out = pytool("encoreos.update", &["check"]).output_within(60).map_err(|e| ("failed".to_string(), e.to_string()))?;
        if !out.status.success() {
            return Err(("offline".into(), "EncoreOS could not check for updates. Check that the computer is connected to the Internet.".into()));
        }
        let line = String::from_utf8_lossy(&out.stdout).trim_end().to_string();
        Ok(line.split('\t').map(String::from).collect())
    }

    pub fn install(&self) -> Result<(), (String, String)> {
        let mut g = self.job.lock().unwrap();
        if let Some(c) = g.as_mut() {
            if let Ok(None) = c.try_wait() {
                return Err(("busy".into(), "An update is already being installed.".into()));
            }
        }
        let child = pytool("encoreos.update", &["install"])
            .stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null())
            .spawn().map_err(|e| ("failed".to_string(), e.to_string()))?;
        *g = Some(child);
        Ok(())
    }
}

/// The update job's state (none, downloading, checking, installing, ready,
/// failed, kept, undone), percent and message
pub fn update_status(state_dir: &Path) -> (String, u64, String) {
    let text = std::fs::read_to_string(state_dir.join("update.json")).unwrap_or_default();
    if text.is_empty() {
        return ("none".into(), 0, String::new());
    }
    let v: Vec<&str> = text.splitn(2, "\"message\": ").collect();
    let msg = v.get(1).and_then(|r| r.strip_prefix('"')).map(|r| r.trim_end_matches(['}', ' ', '\n']).trim_end_matches('"').to_string()).unwrap_or_default();
    let field = |k: &str| -> String {
        let key = format!("\"{k}\": ");
        text.find(&key).map(|i| {
            let rest = &text[i + key.len()..];
            rest.trim_start_matches('"').split(['"', ',', '}']).next().unwrap_or("").to_string()
        }).unwrap_or_default()
    };
    (field("state"), field("percent").parse().unwrap_or(0), msg)
}
