// SPDX-License-Identifier: GPL-2.0-or-later
//! Kinds of documents (kinds.txt): the type and creator Mac OS sees for a
//! file that has none, by netatalk's extension map, and the Linux
//! application that opens a document from the Finder.

use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

use crate::linuxwin::Entry;

/// Linux Windows' creator code.
const OURS: &str = "EnLW";

pub struct Kind {
    pub endings: Vec<&'static str>,
    pub mac_type: &'static str,
    pub creator: &'static str,
    pub mimes: Vec<&'static str>,
}

pub fn all() -> Vec<Kind> {
    include_str!("kinds.txt").lines().filter(|l| !l.is_empty() && !l.starts_with('#')).filter_map(|l| {
        let mut f = l.split('\t');
        Some(Kind { endings: f.next()?.split(' ').collect(), mac_type: f.next()?, creator: f.next()?, mimes: f.next()?.split(',').collect() })
    }).collect()
}

fn ending(name: &Path) -> Option<String> {
    Some(name.extension().or(name.file_name())?.to_str()?.to_lowercase())
}

/// Whether an app says it opens one of these.
fn opens(e: &Entry, mimes: &[String]) -> bool {
    mimes.iter().any(|m| e.mimes.iter().any(|t| t == m))
}

fn strings(v: &[&str]) -> Vec<String> {
    v.iter().map(|s| s.to_string()).collect()
}

/// netatalk's extension map. Where a Mac program and Linux both could, a
/// Linux application that is installed goes first.
pub fn extension_map(apps: &[Entry]) -> String {
    let mut s = String::from("# Written by encored from host/encored/src/kinds.txt\n");
    for k in all() {
        let creator = match k.creator.split_once('|') {
            Some((_, linux)) if apps.iter().any(|a| opens(a, &strings(&k.mimes))) => linux,
            Some((mac, _)) => mac,
            None => k.creator,
        };
        for e in &k.endings {
            s.push_str(&format!(".{e} \"{}\" \"{creator}\"\n", k.mac_type));
        }
    }
    s
}

/// The MIME types of a file by its name: kinds.txt's, then those of the
/// Linux system's own list (shared-mime-info's globs2, "WEIGHT:TYPE:*.END").
fn mimes_of(file: &Path, system: &Path) -> Vec<String> {
    let Some(end) = ending(file) else { return vec![] };
    let mut v: Vec<String> = all().iter().filter(|k| k.endings.contains(&end.as_str())).flat_map(|k| strings(&k.mimes)).collect();
    let glob = format!("*.{end}");
    for l in std::fs::read_to_string(system.join("usr/share/mime/globs2")).unwrap_or_default().lines() {
        let f: Vec<&str> = l.split(':').collect();
        if f.len() >= 3 && f[2] == glob && !v.iter().any(|m| m == f[1]) {
            v.push(f[1].into());
        }
    }
    if v.iter().any(|m| m.starts_with("text/")) && !v.iter().any(|m| m == "text/plain") {
        v.push("text/plain".into());        // any editor will do
    }
    v
}

/// "TYPE=app.desktop;other.desktop;" of the [Default Applications], the
/// person's own first.
fn defaults(home: &Path, system: &Path) -> BTreeMap<String, Vec<String>> {
    let mut out: BTreeMap<String, Vec<String>> = BTreeMap::new();
    for f in [home.join(".config/mimeapps.list"), home.join(".local/share/applications/mimeapps.list"),
              system.join("etc/xdg/mimeapps.list"), system.join("usr/share/applications/mimeapps.list")] {
        let mut there = false;
        for l in std::fs::read_to_string(f).unwrap_or_default().lines() {
            if l.starts_with('[') {
                there = l.trim() == "[Default Applications]";
            } else if let (true, Some((mime, apps))) = (there, l.split_once('=')) {
                out.entry(mime.trim().into()).or_default()
                    .extend(apps.split(';').filter_map(|a| a.trim().strip_suffix(".desktop")).map(String::from));
            }
        }
    }
    out
}

/// The Linux application for a document: the one chosen for its kind in
/// Linux, else one that opens it: the one that opens the fewest kinds, made
/// for this one (a text editor before LibreOffice Writer, a PDF viewer
/// before GIMP), a browser last.
pub fn app_for(file: &Path, apps: &[Entry], home: &Path, system: &Path) -> Option<String> {
    let mimes = mimes_of(file, system);
    let chosen = defaults(home, system);
    for m in &mimes {
        for id in chosen.get(m).into_iter().flatten() {
            if apps.iter().any(|a| a.id == *id) {
                return Some(id.clone());
            }
        }
    }
    mimes.iter().find_map(|m| {
        apps.iter().filter(|a| opens(a, std::slice::from_ref(m)))
            .min_by_key(|a| (a.schemes.iter().any(|s| s == "http"), a.mimes.len(), a.name.to_lowercase())).map(|a| a.id.clone())
    })
}

/// What opens a document that a Linux application wants opened.
#[derive(Debug, PartialEq)]
pub enum Opener {
    /// a Linux application, by its desktop ID
    Linux(String),
    /// the program Mac OS has for it, if the file is of this type there
    Mac(&'static str),
    Nothing,
}

/// The same program as for a double-click in the Finder, except that text
/// and web pages go to a Linux application if there is one: SimpleText and
/// Internet Explorer cannot read much of today's.
pub fn opener(file: &Path, apps: &[Entry], home: &Path, system: &Path) -> Opener {
    let end = ending(file).unwrap_or_default();
    let kind = all().into_iter().find(|k| k.endings.contains(&end.as_str()));
    let mac_first = kind.as_ref().is_some_and(|k| k.creator.len() == 4 && k.creator != OURS && !k.mimes[0].starts_with("text/"));
    match (app_for(file, apps, home, system), kind) {
        (Some(a), _) if !mac_first => Opener::Linux(a),
        (_, Some(k)) if k.creator != OURS => Opener::Mac(k.mac_type),
        _ => Opener::Nothing,
    }
}

/// Files in groups by the application that opens them; Err with a file that
/// has none.
pub fn by_app(files: Vec<PathBuf>, apps: &[Entry], home: &Path, system: &Path) -> Result<BTreeMap<String, Vec<PathBuf>>, PathBuf> {
    let mut out: BTreeMap<String, Vec<PathBuf>> = BTreeMap::new();
    for f in files {
        match app_for(&f, apps, home, system) {
            Some(a) => out.entry(a).or_default().push(f),
            None => return Err(f),
        }
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn app(id: &str, name: &str, mimes: &str) -> Entry {
        Entry { id: id.into(), name: name.into(), wm_class: String::new(), program: String::new(),
                schemes: mimes.split(';').filter_map(|m| m.strip_prefix("x-scheme-handler/")).map(String::from).collect(),
                mimes: mimes.split(';').map(String::from).collect() }
    }

    #[test]
    fn the_table_is_sound() {
        let mut seen = std::collections::BTreeSet::new();
        for (k, l) in all().iter().zip(include_str!("kinds.txt").lines().filter(|l| !l.is_empty() && !l.starts_with('#'))) {
            assert_eq!(l.split('\t').count(), 6, "{l}");
            assert_eq!(k.mac_type.len(), 4, "{l}");
            assert!(k.creator.split('|').all(|c| c.len() == 4), "{l}");
            assert!(k.mimes.iter().all(|m| m.contains('/')), "{l}");
            // what may be Linux Windows' needs a kind and an icon
            let f: Vec<&str> = l.split('\t').collect();
            assert_eq!(k.creator.contains(OURS), f[4] != "-" && f[5] != "-", "{l}");
            for e in &k.endings {
                assert!(!e.is_empty() && *e == e.to_lowercase() && seen.insert(*e), "{e} twice");
            }
        }
        assert!(seen.len() > 90);
    }

    #[test]
    fn linux_apps_ask_for_every_kind_a_mac_program_opens() {
        let links = concat!(env!("CARGO_MANIFEST_DIR"), "/../../os/buildroot/board/encoreos/rootfs-overlay/usr/lib/encoreos/linux/links");
        let Ok(desktop) = std::fs::read_to_string(format!("{links}/applications/encoreos-document.desktop")) else { return };  // built alone
        let list = std::fs::read_to_string(format!("{links}/xdg/mimeapps.list")).unwrap();
        for m in all().iter().filter(|k| k.creator != OURS).flat_map(|k| &k.mimes) {
            assert!(desktop.contains(&format!("={m};")) || desktop.contains(&format!(";{m};")), "{m}");
            assert!(list.contains(&format!("\n{m}=encoreos-document.desktop\n")), "{m}");
        }
    }

    #[test]
    fn a_linux_app_goes_before_an_old_mac_one() {
        let none = extension_map(&[]);
        assert!(none.contains(".pdf \"PDF \" \"CARO\"\n") && none.contains(".odt \"ODT \" \"EnLW\"\n") && none.contains(".jpeg \"JPEG\" \"ogle\"\n"));
        let some = extension_map(&[app("org.gnome.Evince", "Documents", "application/pdf;")]);
        assert!(some.contains(".pdf \"PDF \" \"EnLW\"\n") && some.contains(".doc \"W8BN\" \"MSWD\"\n"));
    }

    #[test]
    fn documents_find_their_app() {
        let d = std::env::temp_dir().join(format!("encored-kinds-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        let (home, sys) = (d.join("home"), d.join("sys"));
        std::fs::create_dir_all(home.join(".config")).unwrap();
        std::fs::create_dir_all(sys.join("usr/share/mime")).unwrap();
        std::fs::write(sys.join("usr/share/mime/globs2"), "# list\n50:application/x-sonic:*.son\n50:text/x-nim:*.nim\n").unwrap();
        let apps = [app("firefox", "Firefox", "x-scheme-handler/http;application/pdf;image/webp"), app("org.gnome.Loupe", "Image Viewer", "image/webp;image/png"),
                    app("gimp", "GNU Image Manipulation Program", "image/webp;image/x-xcf;image/png"), app("sonic", "Sonic", "application/x-sonic"), app("ed", "Ed", "text/plain")];
        let f = |n: &str| app_for(Path::new(n), &apps, &home, &sys);
        assert_eq!(f("/x/A.WEBP").as_deref(), Some("org.gnome.Loupe")); // the fewest kinds, the browser last
        assert_eq!(f("a.pdf").as_deref(), Some("firefox"));             // better than none
        assert_eq!(f("a.son").as_deref(), Some("sonic"));
        assert_eq!(f("a.nim").as_deref(), Some("ed"));
        assert_eq!(f("a.odt"), None);
        assert_eq!(f("/x/README").as_deref(), Some("ed"));
        assert_eq!(f("program"), None);
        let o = |n: &str| opener(Path::new(n), &apps, &home, &sys);
        assert_eq!(o("a.png"), Opener::Mac("PNGf"));                    // as in the Finder
        assert_eq!(o("a.txt"), Opener::Linux("ed".into()));
        assert_eq!(opener(Path::new("a.txt"), &[], &home, &sys), Opener::Mac("TEXT"));
        assert_eq!(o("a.pdf"), Opener::Linux("firefox".into()));
        assert_eq!(opener(Path::new("a.pdf"), &[], &home, &sys), Opener::Mac("PDF "));
        assert_eq!((o("a.odt"), o("run")), (Opener::Nothing, Opener::Nothing));
        std::fs::write(home.join(".config/mimeapps.list"), "[Added Associations]\nimage/webp=sonic.desktop;\n[Default Applications]\nimage/webp=gone.desktop;gimp.desktop;\n").unwrap();
        assert_eq!(f("a.webp").as_deref(), Some("gimp"));
        let g = by_app(vec!["a.webp".into(), "b.xcf".into(), "c.webp".into()], &apps, &home, &sys).unwrap();
        assert_eq!((g.len(), g["gimp"].len()), (1, 3));
        assert_eq!(by_app(vec!["a.webp".into(), "b.odt".into()], &apps, &home, &sys), Err("b.odt".into()));
        std::fs::remove_dir_all(d).unwrap();
    }
}
