// SPDX-License-Identifier: GPL-2.0-or-later
//! Documents opened with Linux apps from Mac OS: the file a Mac path means.
//!
//! Mac OS names a file "VOLUME:FOLDER:NAME". The volumes Linux apps can use
//! are the ones the PC serves (pcdisks.rs), so the path is walked in the
//! volume's folder, each name compared as netatalk shows it to Mac OS: at
//! most 31 characters of Mac OS Roman, a "/" for a ":", and a name that does
//! not fit cut and marked with "#" and the file's number.

use std::path::{Path, PathBuf};

use crate::pcdisks::Volume;

/// Whether netatalk had to change this name for Mac OS. (Mac OS Roman has
/// more than ASCII; what it lacks is only guessed at here, which is enough
/// to keep plain names from matching a "#" by accident.)
fn changed(name: &str) -> bool {
    name.chars().count() > 31 || !name.is_ascii()
}

/// "Long name#1A2B.txt": the parts around the number.
fn marked(mac: &str) -> Option<(&str, &str)> {
    let at = mac.rfind('#')?;
    let rest = &mac[at + 1..];
    let digits = rest.find('.').unwrap_or(rest.len());
    (digits > 0 && rest[..digits].chars().all(|c| c.is_ascii_hexdigit())).then(|| (&mac[..at], &rest[digits..]))
}

/// The entry of a folder that Mac OS shows under this name: that very name,
/// else the only one that differs in case, else the only one that was
/// changed and fits.
fn entry(names: &[String], mac: &str) -> Option<String> {
    let shown: Vec<(String, &String)> = names.iter().map(|n| (n.replace(':', "/"), n)).collect();
    if let Some((_, n)) = shown.iter().find(|(s, _)| s == mac) {
        return Some((*n).clone());
    }
    let only = |v: Vec<&(String, &String)>| (v.len() == 1).then(|| v[0].1.clone());
    if let Some(n) = only(shown.iter().filter(|(s, _)| s.to_lowercase() == mac.to_lowercase()).collect()) {
        return Some(n);
    }
    let (start, end) = marked(mac)?;
    let fits = |s: &str| {
        let mut c = s.chars();
        // a character Mac OS lacks was replaced
        start.chars().all(|m| c.next().is_some_and(|l| l == m || (matches!(m, '_' | '?') && !l.is_ascii())))
            && s.to_lowercase().ends_with(&end.to_lowercase())
    };
    only(shown.iter().filter(|(s, _)| changed(s) && fits(s)).collect())
}

/// The file on the PC, or why not.
pub fn find(vols: &[Volume], mac: &str) -> Result<PathBuf, &'static str> {
    let mut parts = mac.split(':');
    let vol = parts.next().unwrap_or("");
    let v = vols.iter().find(|v| v.name == vol).ok_or("not-on-pc")?;
    let mut at: PathBuf = v.mountpoint.clone();
    for p in parts {
        if p.is_empty() || p == "." || p == ".." {
            return Err("bad-args");
        }
        let names: Vec<String> = std::fs::read_dir(&at).map_err(|_| "not-found")?
            .flatten().filter_map(|e| e.file_name().into_string().ok()).collect();
        at.push(entry(&names, p).ok_or("not-found")?);
    }
    if at == v.mountpoint { Err("bad-args") } else { Ok(at) }
}

/// The same for a folder; a volume's name alone is its top.
pub fn find_folder(vols: &[Volume], mac: &str) -> Result<PathBuf, &'static str> {
    let at = match vols.iter().find(|v| v.name == mac) {
        Some(v) => v.mountpoint.clone(),
        None => find(vols, mac)?,
    };
    if at.is_dir() { Ok(at) } else { Err("not-found") }
}

/// The other way: "VOLUME:FOLDER:NAME" for a file on the PC, names in full;
/// None when no volume of Mac OS's has it.
pub fn mac_path(vols: &[Volume], file: &Path) -> Option<String> {
    // the volume whose folder is nearest
    let v = vols.iter().filter(|v| file.starts_with(&v.mountpoint)).max_by_key(|v| v.mountpoint.as_os_str().len())?;
    let mut s = v.name.clone();
    for c in file.strip_prefix(&v.mountpoint).ok()?.components() {
        match c {
            std::path::Component::Normal(n) => {
                s.push(':');
                s.push_str(&n.to_str()?.replace(':', "/"));
            }
            _ => return None,
        }
    }
    (s.len() > v.name.len()).then_some(s)
}

/// The files as the window server's commands have them, a space before each.
fn listed(files: &[PathBuf]) -> Option<String> {
    let mut s = String::new();
    for f in files {
        let f: &Path = f;
        s.push(' ');
        s.push_str(&crate::linuxwin::encode(f.to_str()?));
    }
    Some(s)
}

/// The command that drops the files, or without any the text, on a window.
/// None when there is nothing to drop.
pub fn drop_command(window: u64, x: u64, y: u64, files: &[PathBuf], text: &str) -> Option<String> {
    let what = match (files, text) {
        ([], "") => return None,
        ([], t) => format!(" text {}", crate::linuxwin::encode(t)),
        (f, _) => format!(" files{}", listed(f)?),
    };
    Some(format!("drop {window} {x} {y}{what}"))
}

/// The window server's command that opens them; None for a desktop ID or
/// path it would not take.
pub fn command(app: &str, files: &[PathBuf]) -> Option<String> {
    if app.is_empty() || app.starts_with('.') || !app.chars().all(|c| c.is_ascii_alphanumeric() || "._-".contains(c)) {
        return None;
    }
    Some(format!("launch {app}{}", listed(files)?))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn mac_names_are_found() {
        let n: Vec<String> = ["a.txt", "Notes 1:2", "README", "Ein sehr langer Name für eine Datei.pdf",
                              "Ein sehr langer Name für zwei Dateien.odt", "日本.txt", "x#1.txt"].map(String::from).into();
        let e = |m| entry(&n, m);
        assert_eq!(e("a.txt").as_deref(), Some("a.txt"));
        assert_eq!(e("Notes 1/2").as_deref(), Some("Notes 1:2"));
        assert_eq!(e("readme").as_deref(), Some("README"));
        assert_eq!(e("x#1.txt").as_deref(), Some("x#1.txt"));
        assert_eq!(e("Ein sehr langer Name #2A.pdf").as_deref(), Some("Ein sehr langer Name für eine Datei.pdf"));
        assert_eq!(e("Ein sehr langer Name #2A"), None);        // two fit
        assert_eq!(e("__#1F.txt").as_deref(), Some("日本.txt"));
        assert_eq!(e("a#1F.txt"), None);                        // a.txt needed no change
        assert_eq!(e("b.txt"), None);
    }

    #[test]
    fn paths_stay_on_their_volume() {
        let d = std::env::temp_dir().join(format!("encored-docs-{}", std::process::id()));
        std::fs::create_dir_all(d.join("Sub dir")).unwrap();
        std::fs::write(d.join("Sub dir/é.txt"), "x").unwrap();
        let v = [Volume { name: "Linux Home".into(), dev: String::new(), fs: "ext4".into(), mountpoint: d.clone(), readonly: false, removable: false }];
        assert_eq!(find(&v, "Linux Home:Sub dir:é.txt"), Ok(d.join("Sub dir/é.txt")));
        assert_eq!(mac_path(&v, &d.join("Sub dir/a:b")).as_deref(), Some("Linux Home:Sub dir:a/b"));
        assert_eq!(mac_path(&v, Path::new("/etc/passwd")), None);
        assert_eq!(mac_path(&v, &d.join("../x")), None);
        assert_eq!(find(&v, "Macintosh HD:a"), Err("not-on-pc"));
        assert_eq!(find(&v, "Linux Home:nothing"), Err("not-found"));
        assert_eq!(find(&v, "Linux Home:..:etc"), Err("bad-args"));
        assert_eq!(find(&v, "Linux Home"), Err("bad-args"));
        assert_eq!(command("org.a.App", &[PathBuf::from("/x/a b.txt")]).as_deref(), Some("launch org.a.App /x/a%20b.txt"));
        assert_eq!(command("rm -rf", &[]), None);
        assert_eq!(drop_command(3, 10, 20, &[PathBuf::from("/x/a b")], "").as_deref(), Some("drop 3 10 20 files /x/a%20b"));
        assert_eq!(drop_command(3, 10, 20, &[], "a b").as_deref(), Some("drop 3 10 20 text a%20b"));
        assert_eq!(drop_command(3, 10, 20, &[], ""), None);
        std::fs::remove_file(d.join("Sub dir/é.txt")).unwrap();
        std::fs::remove_dir(d.join("Sub dir")).unwrap();
        std::fs::remove_dir(&d).unwrap();
    }
}
