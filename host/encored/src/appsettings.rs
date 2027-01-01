// SPDX-License-Identifier: GPL-2.0-or-later
//! What each Linux app may use ("Linux App Settings" in Linux Windows).
//!
//! Kept in the state folder's `linux-app-settings`, a line per app that is
//! not allowed everything: its desktop ID and what it may not use. Only root
//! writes it, and no app sees it. linux-run reads it when an app starts and
//! builds the app's sandbox accordingly, whether the app is Debian's or from
//! Flathub (whose own permissions apply on top).
//!
//! An app that may not open any document has a folder of its own, Private:ID
//! in the Linux home, and that is its home: what it saves is found there,
//! and what it is to open can be put there.

use std::path::Path;

/// Bit n is the n-th; a bit that is set is allowed.
pub const WORDS: [&str; 5] = ["network", "files", "sound", "cameras", "notifications"];
pub const ALL: u64 = (1 << WORDS.len()) - 1;
const FILES: u64 = 2;
const NAME: &str = "linux-app-settings";

/// An app's ID as linux-run has it.
fn id(app: &str) -> String {
    app.chars().map(|c| if c.is_ascii_alphanumeric() || "._-".contains(c) { c.to_string() } else { "_".repeat(c.len_utf8()) }).collect()
}

fn read(text: &str, app: &str) -> u64 {
    let Some(line) = text.lines().find(|l| l.split(' ').next() == Some(app)) else { return ALL };
    line.split(' ').skip(1).filter_map(|w| WORDS.iter().position(|x| *x == w)).fold(ALL, |a, n| a & !(1 << n))
}

pub fn allowed(dir: &Path, app: &str) -> u64 {
    read(&std::fs::read_to_string(dir.join(NAME)).unwrap_or_default(), &id(app))
}

pub fn set(dir: &Path, app: &str, allowed: u64) -> std::io::Result<()> {
    let app = id(app);
    if app.is_empty() || app.len() > 200 || app.starts_with('.') {
        return Err(std::io::Error::other("not an application"));
    }
    let path = dir.join(NAME);
    let old = match std::fs::read_to_string(&path) {
        Ok(t) => t,
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => String::new(),
        Err(e) => return Err(e),        // never forget what others may not
    };
    let mut lines: Vec<String> = old.lines().filter(|l| l.split(' ').next() != Some(&app)).map(String::from).collect();
    if allowed & ALL != ALL {
        let off = WORDS.iter().enumerate().filter(|(n, _)| allowed >> n & 1 == 0).map(|(_, w)| *w);
        lines.push(std::iter::once(app.as_str()).chain(off).collect::<Vec<_>>().join(" "));
    }
    let tmp = dir.join(format!(".{NAME}"));
    std::fs::write(&tmp, lines.iter().map(|l| format!("{l}\n")).collect::<String>())?;
    std::fs::rename(&tmp, &path)
}

/// The folder, as the app knows it, of one that may not open any document.
pub fn own_folder(dir: &Path, app: &str) -> Option<String> {
    (allowed(dir, app) & FILES == 0).then(|| format!("/home/linux/Private/{}", id(app)))
}

/// Whether the app gets to see these files of the PC.
pub fn sees<'a>(dir: &Path, home: &Path, app: &str, mut files: impl Iterator<Item = &'a Path>) -> bool {
    allowed(dir, app) & FILES != 0 || files.all(|f| f.starts_with(home.join("Private").join(id(app))))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn what_an_app_may_use() {
        let d = std::env::temp_dir().join(format!("appsettings-{}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        let home = Path::new("/h");
        assert_eq!(own_folder(&d, "a.b"), None);
        assert_eq!(allowed(&d, "a.b"), ALL);
        set(&d, "a.b", ALL & !1).unwrap();
        set(&d, "axb", ALL & !FILES & !16).unwrap();
        assert_eq!((allowed(&d, "a.b"), allowed(&d, "axb"), allowed(&d, "a")), (ALL & !1, ALL & !FILES & !16, ALL));
        assert_eq!(std::fs::read_to_string(d.join(NAME)).unwrap(), "a.b network\naxb files notifications\n");
        assert_eq!(own_folder(&d, "axb").as_deref(), Some("/home/linux/Private/axb"));
        let p = |f: &str| f.to_string();
        for (f, sees_it) in [(p("/h/x"), false), (p("/h/Private/axb/x"), true), (p("/h/Private/axbc/x"), false)] {
            assert_eq!(sees(&d, home, "axb", [Path::new(&f)].into_iter()), sees_it, "{f}");
            assert!(sees(&d, home, "a.b", [Path::new(&f)].into_iter()));
        }
        set(&d, "a.b", ALL).unwrap();
        set(&d, "axb", ALL).unwrap();
        assert_eq!(std::fs::read_to_string(d.join(NAME)).unwrap(), "");
        for bad in ["", "..", ".x"] {
            assert!(set(&d, bad, 0).is_err());
        }
        set(&d, "a b\nc", 0).unwrap();
        assert_eq!(allowed(&d, "a b\nc"), 0);
        std::fs::remove_dir_all(&d).unwrap();
    }
}
