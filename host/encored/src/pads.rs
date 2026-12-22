// SPDX-License-Identifier: GPL-2.0-or-later
//! Game controllers (roadmap M12): what Game Controllers in Mac OS 9 sees
//! and sets.
//!
//! macrt reads the PC's controllers through SDL and hands each one to Mac
//! OS 9 as a USB game pad (qemu-encore ui/sdl2-pads.c,
//! hw/usb/dev-encore-pad.c). It follows files that only encored writes,
//! on the guest's behalf, so everything is set from Mac OS 9 (rule 10):
//!
//!   STATE/gamepads.conf   the settings (kept across starts), in the
//!                         grammar `check` accepts; macrt's
//!                         ENCOREOS_PAD_SETTINGS points here
//!   RUN/pads/front        the program in front: mac:CREATORHEX or
//!                         linux:APP (EncoreOS Disks reports it)
//!   RUN/pads/rumble       "SEQ SLOT": the test button
//!   RUN/pads/status       written by macrt: connected pads
//!   RUN/pads/mappings     SDL mapping lines; macrt and Linux apps read it
//!                         (a copy of STATE/gamepad-mappings, which is kept)
//!   RUN/pads/learn        "SEQ GUID": macrt reports that controller's own
//!                         inputs for "Map Buttons"; "SEQ -" stops
//!   RUN/pads/raw          written by macrt: "SEQ COUNT HELD INPUT..."
//!   RUN/pads/linux-hidden the event and hidraw nodes of pads set to
//!                         "Mac OS only", for linux-run to leave out of
//!                         Linux apps' /dev (rewritten with the status)

use std::path::{Path, PathBuf};

/// The buttons a keyboard mapping may name (macrt's map_buttons).
const BUTTONS: &[&str] = &["a", "b", "x", "y", "lb", "rb", "lt", "rt", "back", "start", "l3", "r3"];

pub fn run_dir(run: &Path) -> PathBuf {
    run.join("pads")
}

pub fn settings_path(state: &Path) -> PathBuf {
    state.join("gamepads.conf")
}

/// The connected controllers, as macrt reports them:
/// SLOT TAB NAME TAB TYPE TAB BATTERY TAB GUID TAB USE (both, mac, linux).
/// TYPE "unmapped" (slots from 10): SDL does not know its buttons yet.
pub fn list(run: &Path, state: &Path) -> Vec<String> {
    let status = std::fs::read_to_string(run_dir(run).join("status")).unwrap_or_default();
    let settings = std::fs::read_to_string(settings_path(state)).unwrap_or_default();
    status.lines().filter_map(|l| {
        let f: Vec<&str> = l.split('\t').collect();
        if f.len() < 5 {
            return None;
        }
        Some(format!("{}\t{}\t{}\t{}\t{}\t{}", f[0], f[1], f[2], f[3], f[4], use_of(&settings, f[4])))
    }).collect()
}

/// Which side a controller is for: "both" unless gamepads.conf says
/// `use GUID mac|linux`.
fn use_of(settings: &str, guid: &str) -> &'static str {
    let mut r = "both";
    for l in settings.lines() {
        let w: Vec<&str> = l.split_whitespace().collect();
        if w.len() == 3 && w[0] == "use" && w[1] == guid {
            r = match w[2] { "mac" => "mac", "linux" => "linux", _ => "both" };
        }
    }
    r
}

fn ok_word(w: &str) -> bool {
    !w.is_empty() && w.len() <= 63 && w.chars().all(|c| c.is_ascii_alphanumeric() || "._:-*+".contains(c))
}

fn pct(w: &str, max: u32) -> bool {
    w.parse::<u32>().map(|v| v <= max).unwrap_or(false)
}

/// Check gamepads.conf text line by line; the error names the first bad
/// line. Nothing outside the grammar reaches macrt.
pub fn check(text: &str) -> Result<(), String> {
    for (n, line) in text.lines().enumerate() {
        let w: Vec<&str> = line.split_whitespace().collect();
        let good = match w.as_slice() {
            [] => true,
            [c, ..] if c.starts_with('#') => true,
            ["front-only", v] | ["keys", v] => *v == "0" || *v == "1",
            ["tune", g, dz, tr, sw] => ok_word(g) && pct(dz, 50) && pct(tr, 90) && (*sw == "0" || *sw == "1"),
            ["use", g, side] => ok_word(g) && ["both", "mac", "linux"].contains(side),
            ["map", p, "off"] => ok_word(p),
            // the program's name, for Game Controllers' list when it is
            // not running (macrt ignores it)
            ["label", p, rest @ ..] => ok_word(p) && !rest.is_empty()
                && line.chars().all(|c| !c.is_control()) && line.len() <= 200,
            ["map", p, "button", b, k] => ok_word(p) && BUTTONS.contains(b) && ok_word(k),
            ["map", p, "dpad" | "stick", how] => ok_word(p) && ["arrows", "wasd", "none"].contains(how),
            _ => false,
        };
        if !good {
            return Err(format!("line {}: {}", n + 1, line.trim()));
        }
    }
    Ok(())
}

pub fn settings(state: &Path) -> String {
    std::fs::read_to_string(settings_path(state)).unwrap_or_else(|_| "front-only 1\nkeys 0\n".into())
}

fn write_atomic(path: &Path, text: &str) -> std::io::Result<()> {
    if let Some(d) = path.parent() {
        std::fs::create_dir_all(d)?;
    }
    let tmp = path.with_extension("new");
    std::fs::write(&tmp, text)?;
    std::fs::rename(tmp, path)
}

pub fn set_settings(state: &Path, run: &Path, text: &str) -> Result<(), (String, String)> {
    let text = text.replace('\r', "\n");
    check(&text).map_err(|e| ("invalid".to_string(), e))?;
    write_atomic(&settings_path(state), &text).map_err(|e| ("io".to_string(), e.to_string()))?;
    write_hidden(run, state);
    Ok(())
}

/// The front program: "mac:" and the creator in hex, or "linux:" and the
/// app's id.
pub fn set_front(run: &Path, app: &str) -> Result<(), (String, String)> {
    if !(app.starts_with("mac:") || app.starts_with("linux:")) || !ok_word(app) {
        return Err(("invalid".into(), format!("not a program: {app}")));
    }
    write_atomic(&run_dir(run).join("front"), app).map_err(|e| ("io".into(), e.to_string()))
}

pub fn rumble(run: &Path, slot: u64) -> Result<(), (String, String)> {
    let path = run_dir(run).join("rumble");
    let seq = std::fs::read_to_string(&path).ok()
        .and_then(|t| t.split_whitespace().next().and_then(|s| s.parse::<u64>().ok()))
        .unwrap_or(0) + 1;
    write_atomic(&path, &format!("{seq} {slot}\n")).map_err(|e| ("io".into(), e.to_string()))
}

/// Add an SDL mapping line (from Game Controllers' "Map Buttons..."),
/// replacing an older one for the same controller. Mac OS and Linux apps
/// both use the file.
pub fn add_mapping(run: &Path, state: &Path, line: &str) -> Result<(), (String, String)> {
    let line = line.trim();
    let guid = line.split(',').next().unwrap_or("");
    if guid.len() != 32 || !guid.chars().all(|c| c.is_ascii_hexdigit()) || line.split(',').count() < 3
        || line.contains('\n') || line.len() > 1024 {
        return Err(("invalid".into(), "not an SDL mapping line".into()));
    }
    let path = state.join("gamepad-mappings");
    let mut out: Vec<String> = std::fs::read_to_string(&path).unwrap_or_default().lines()
        .filter(|l| !l.starts_with(guid)).map(String::from).collect();
    out.push(line.to_string());
    write_atomic(&path, &(out.join("\n") + "\n")).map_err(|e| ("io".to_string(), e.to_string()))?;
    restore_mappings(run, state).map_err(|e| ("io".into(), e.to_string()))
}

/// The kept mappings where macrt and linux-run look (RUN is empty after a
/// start of the PC).
pub fn restore_mappings(run: &Path, state: &Path) -> std::io::Result<()> {
    match std::fs::read_to_string(state.join("gamepad-mappings")) {
        Ok(t) => write_atomic(&run_dir(run).join("mappings"), &t),
        Err(_) => Ok(()),
    }
}

/// Have macrt report the inputs of the controller with this GUID; an empty
/// one ends it.
pub fn learn(run: &Path, guid: &str) -> Result<(), (String, String)> {
    if !guid.is_empty() && (guid.len() != 32 || !guid.chars().all(|c| c.is_ascii_hexdigit())) {
        return Err(("invalid".into(), "not a controller".into()));
    }
    let seq = learn_seq(run) + 1;
    let text = format!("{seq} {}\n", if guid.is_empty() { "-" } else { guid });
    write_atomic(&run_dir(run).join("learn"), &text).map_err(|e| ("io".into(), e.to_string()))
}

fn learn_seq(run: &Path) -> u64 {
    std::fs::read_to_string(run_dir(run).join("learn")).ok()
        .and_then(|t| t.split_whitespace().next()?.parse().ok()).unwrap_or(0)
}

/// (count, held, inputs): what the controller being learned last did. All
/// zero until macrt has taken up the request.
pub fn learned(run: &Path) -> (u64, u64, String) {
    let t = std::fs::read_to_string(run_dir(run).join("raw")).unwrap_or_default();
    let mut w = t.split_whitespace();
    let mut n = || w.next().and_then(|x| x.parse::<u64>().ok());
    match (n(), n(), n()) {
        (Some(seq), Some(count), Some(held)) if seq == learn_seq(run) => (count, held, w.collect::<Vec<_>>().join(" ")),
        _ => (0, 0, String::new()),
    }
}

/// The device nodes of controllers kept from Linux apps ("Mac OS only"),
/// one per line, from the status's paths; linux-run leaves them out of
/// the apps' /dev.
pub fn write_hidden(run: &Path, state: &Path) {
    let settings = std::fs::read_to_string(settings_path(state)).unwrap_or_default();
    let status = std::fs::read_to_string(run_dir(run).join("status")).unwrap_or_default();
    let mut out = String::new();
    for l in status.lines() {
        let f: Vec<&str> = l.split('\t').collect();
        if f.len() >= 6 && use_of(&settings, f[4]) == "mac" {
            for node in f[5].split(',') {
                if node.starts_with("/dev/") && !node.contains("..") {
                    out.push_str(node);
                    out.push('\n');
                }
            }
        }
    }
    let _ = write_atomic(&run_dir(run).join("linux-hidden"), &out);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn grammar() {
        assert!(check("front-only 1\nkeys 1\ntune 0300c0c45e0400000b0b000000000000 10 5 1\n\
                       use 0300c0c45e0400000b0b000000000000 mac\n\
                       map * button a spc\nmap mac:4d505320 dpad arrows\nmap linux:org.foo.Bar off\n# note\nlabel mac:4d505320 Marathon Infinity\n").is_ok());
        assert!(check("tune g 60 0 0").is_err());          // dead zone over 50
        assert!(check("map * button guide spc").is_err());  // guide is not mappable
        assert!(check("map * button a $(rm)").is_err());
        assert!(check("use g everywhere").is_err());
        assert!(check("rm -rf /").is_err());
    }

    #[test]
    fn files() {
        let t = std::env::temp_dir().join(format!("encored-pads-{}", std::process::id()));
        let (run, state) = (t.join("run"), t.join("state"));
        std::fs::create_dir_all(run_dir(&run)).unwrap();
        std::fs::write(run_dir(&run).join("status"),
            "0\tXbox Wireless Controller\txbox\t90\tabc\t/dev/input/event5,/dev/hidraw2\n").unwrap();
        assert_eq!(list(&run, &state), vec!["0\tXbox Wireless Controller\txbox\t90\tabc\tboth"]);
        set_settings(&state, &run, "front-only 1\ruse abc mac\r").unwrap();
        assert_eq!(list(&run, &state)[0].rsplit('\t').next(), Some("mac"));
        assert_eq!(std::fs::read_to_string(run_dir(&run).join("linux-hidden")).unwrap(),
                   "/dev/input/event5\n/dev/hidraw2\n");
        assert!(set_settings(&state, &run, "keys 2").is_err());
        set_front(&run, "mac:4d505320").unwrap();
        assert!(set_front(&run, "../etc").is_err());
        rumble(&run, 1).unwrap();
        rumble(&run, 1).unwrap();
        assert_eq!(std::fs::read_to_string(run_dir(&run).join("rumble")).unwrap(), "2 1\n");
        let g = "03000000de280000ff11000001000000";
        add_mapping(&run, &state, &format!("{g},Pad,a:b0,b:b1")).unwrap();
        add_mapping(&run, &state, &format!("{g},Pad,a:b1,b:b0")).unwrap();
        assert_eq!(std::fs::read_to_string(run_dir(&run).join("mappings")).unwrap(), format!("{g},Pad,a:b1,b:b0\n"));
        assert!(add_mapping(&run, &state, "nonsense").is_err());
        std::fs::remove_file(run_dir(&run).join("mappings")).unwrap();     // the PC started again
        restore_mappings(&run, &state).unwrap();
        assert_eq!(std::fs::read_to_string(run_dir(&run).join("mappings")).unwrap(), format!("{g},Pad,a:b1,b:b0\n"));
        learn(&run, g).unwrap();
        assert_eq!(std::fs::read_to_string(run_dir(&run).join("learn")).unwrap(), format!("1 {g}\n"));
        assert_eq!(learned(&run), (0, 0, String::new()));
        std::fs::write(run_dir(&run).join("raw"), "1 3 1 b6 a3\n").unwrap();
        assert_eq!(learned(&run), (3, 1, "b6 a3".into()));
        learn(&run, "").unwrap();
        assert_eq!(learned(&run), (0, 0, String::new()));                  // of the request before
        assert!(learn(&run, "../x").is_err());
        std::fs::remove_dir_all(t).unwrap();
    }
}
