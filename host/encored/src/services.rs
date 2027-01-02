// SPDX-License-Identifier: GPL-2.0-or-later
//! The methods the guest may call (bridge/schema.toml). Anything not in
//! `METHODS` is answered with error "unknown"; there is no generic escape
//! hatch to the host.

use crate::within::Within;
use crate::bridge::{get, map, text, PROTOCOL_VERSION};
#[cfg(test)]
use crate::bridge;
use ciborium::value::Value;
use std::collections::BTreeMap;
use std::path::PathBuf;
use std::process::Command;

/// (service, version, methods) - must match bridge/schema.toml (tested).
pub const SERVICES: &[(&str, u64, &[&str])] = &[
    ("bridge", 1, &["version"]),
    ("prefs", 1, &["get", "set"]),
    ("icons", 1, &["for_app"]),
    ("programs", 1, &["list", "read"]),
    ("disks", 1, &["failing", "eject", "keep_trash", "list", "info", "pc", "infinite_hd", "servers", "shares", "connect", "disconnect", "connected"]),
    ("network", 1, &["list", "set", "change", "vpns", "vpn_add", "vpn_switch", "vpn_remove", "airplane", "set_airplane"]),
    ("wifi", 1, &["status", "scan", "join", "join_enterprise", "forget", "power", "saved", "prefer", "portal"]),
    ("bluetooth", 1, &["status", "devices", "scan", "power", "pair", "answer", "connect", "forget"]),
    ("sound", 1, &["devices", "choose", "volume", "in_use", "microphone", "set_microphone"]),
    ("print", 1, &["printer", "printers"]),
    ("restore", 1, &["list", "ask", "remove"]),
    ("system", 1, &["restart_pc", "shutdown_pc", "save_report", "backstage", "time", "set_time", "location", "set_location", "about", "monitor", "update_check", "update_install", "update_job"]),
    ("library", 1, &["search", "details", "download", "job"]),
    ("power", 1, &["status", "sleep", "brightness", "set_brightness", "keyboard_light", "idle_sleep", "display"]),
    ("linux", 1, &["poll", "send", "open", "drop", "drag_get", "allow", "choice", "choice_types", "notified", "chosen", "menus", "menu_choose", "apps", "search", "install", "remove", "installed", "update", "job", "clip_get", "clip_set", "clip_style", "clip_style_put", "picture_get", "picture_put", "storage", "remove_system", "app_settings", "set_app_settings"]),
    ("boot", 1, &["systems", "restart_into", "set_default"]),
    ("pads", 1, &["list", "settings", "set_settings", "front", "rumble", "learn", "learned", "add_mapping"]),
    ("hardware", 1, &["list", "choose"]),
    ("install", 1, &["disks", "plan", "schedule", "cancel"]),
    ("term", 1, &["open", "read", "write", "drop", "key", "run", "output", "stop", "mouse", "resize", "close"]),
];

/// Settings that take effect at once on the host; the rest wait for the
/// next Mac OS start (docs/design/encoreos-settings.md).
const APPLY_NOW: &[&str] = &["classic-linux-icons", "linux-badge", "disks-pc", "disks-home", "display-double",
    "net-protoweb", "net-protoweb-server",
    "power-start-at", "power-lid", "power-button", "power-profile", "power-charge-limit", "disks-infinite-hd",
    "trackpad-tap", "trackpad-natural", "trackpad-speed", "time-zone", "time-network", "sound-volume", "sound-mute", "allow-prompter", crate::firewall::KEY];

/// Keys the guest may set: the EncoreOS control panel's settings. A key
/// outside this list is refused rather than stored.
const KNOWN_KEYS: &[&str] = &[
    "mac-memory-mb", "mac-processor", "mac-translation", "mac-mp-all-cores",
    "display-double", "display-scale", "display-gpu", "net-mode", "net-appletalk", "disks-pc", "disks-home",
    "classic-linux-icons", "linux-badge", "always-show-chooser", "startup-sound",
    "net-protoweb", "net-protoweb-server", "net-gateway", "net-web",
    "display-vram-mb", "display-size", "display-refresh", "display-hw-cursor", "display-advanced",
    "display-filter", "display-integer-scale", "display-tex-filter", "display-anisotropy",
    "power-start-at", "power-lid", "power-button", "power-profile", "power-charge-limit", "power-strip-show",
    "disks-infinite-hd",
    "trackpad-tap", "trackpad-natural", "trackpad-speed",
    "time-zone", "time-network", "restore-auto",
    // Mac OS's volume, left and right, 0 to 256 ("180 180"), and mute (EncoreOS Disks keeps them)
    "sound-volume", "sound-mute",
    "mac-disk-grow", "allow-prompter", crate::firewall::KEY,
];

pub struct State {
    dir: PathBuf,
    pub settings: BTreeMap<String, String>,
    /// where the disks service looks (fake trees in tests)
    pub sysfs: PathBuf,
    pub dev: PathBuf,
    /// Wi-Fi through NetworkManager (a recorded nmcli in tests)
    pub wifi: crate::wifi::Wifi,
    /// the PC's own connections
    pub network: crate::network::Network,
    pub bluetooth: crate::bluetooth::Bluetooth,
    /// where the session looks for what to do after Mac OS stops
    pub run: PathBuf,
    /// logind drop-ins for the lid and power-button policy
    pub logind: PathBuf,
    /// the window server for Linux apps
    pub linux: crate::linuxwin::LinuxWin,
    /// installing Linux apps
    pub jobs: crate::linuxwin::Jobs,
    /// PC Monitor's readings
    pub monitor: crate::hardware::Monitor,
    /// the Software Library's background work
    pub library: crate::library::Library,
    /// EncoreOS updates
    pub updates: crate::library::Updates,
}

fn read_settings(dir: &std::path::Path) -> Option<BTreeMap<String, String>> {
    let text = std::fs::read_to_string(dir.join("settings.conf")).ok()?;
    Some(text.lines()
        .filter(|l| !l.starts_with('#'))
        .filter_map(|l| l.split_once('='))
        .map(|(k, v)| (k.trim().to_string(), v.trim().to_string()))
        .collect())
}

impl State {
    /// The first call over a new connection: Mac OS is up (the session
    /// waits for this file, settings_worked), and the session may have put
    /// earlier settings back before it started it.
    pub fn mac_started(&mut self) {
        if let Some(s) = read_settings(&self.dir) {
            self.settings = s;
        }
        let _ = std::fs::write(self.run.join("mac-up"), "");
    }

    pub fn load(dir: PathBuf) -> State {
        let settings = read_settings(&dir).unwrap_or_default();
        // ENCORED_SYSFS: a stand-in /sys for trying a laptop's battery
        // or other hardware on a machine without it
        let sysfs = std::env::var_os("ENCORED_SYSFS").map(PathBuf::from).unwrap_or_else(|| PathBuf::from("/sys"));
        State { network: crate::network::Network::new(&sysfs), dir, settings, sysfs, dev: PathBuf::from("/dev"),
                bluetooth: crate::bluetooth::Bluetooth::new(),
                wifi: crate::wifi::Wifi::new(std::sync::Arc::new(crate::wifi::Nmcli)),
                run: std::env::var_os("ENCORED_RUN").map(PathBuf::from).unwrap_or_else(|| PathBuf::from("/run/encoreos")),
                logind: std::env::var_os("ENCORED_LOGIND_DIR").map(PathBuf::from)
                    .unwrap_or_else(|| PathBuf::from("/run/systemd/logind.conf.d")),
                linux: crate::linuxwin::LinuxWin::new(),
                jobs: crate::linuxwin::Jobs::new(),
                monitor: crate::hardware::Monitor::new(),
                library: crate::library::Library::new(),
                updates: crate::library::Updates::new() }
    }

    pub fn dir_path(&self) -> PathBuf {
        self.dir.clone()
    }

    /// The Power settings, at start and whenever one changes.
    /// The time zone (/etc/localtime) and network time (systemd-timesyncd)
    /// as the settings say; at start and when they change. The root file
    /// system is rebuilt at every start, so nothing here is "enabled".
    /// `wait` for network time to have stopped: it would put back a clock
    /// that is set at the same moment.
    pub fn apply_time(&self, wait: bool) {
        let (zi, lt) = crate::timezone::paths();
        if let Some(z) = self.settings.get("time-zone") {
            if crate::timezone::current(&lt) != *z {
                if let Err(e) = crate::timezone::apply(&lt, &zi, z) {
                    eprintln!("encored: time zone {z}: {e}");
                }
            }
        }
        if crate::is_the_pc() {
            let on = self.settings.get("time-network").map(String::as_str) != Some("0");
            let mut c = std::process::Command::new("systemctl");
            c.args([if on { "start" } else { "stop" }, "systemd-timesyncd.service"])
                .stdout(std::process::Stdio::null()).stderr(std::process::Stdio::null());
            if wait {
                let _ = c.status();
            } else {
                std::thread::spawn(move || c.status());
            }
        }
    }

    /// Asks monitors for their brightness, so that it is known when the Mac
    /// wants it.
    pub fn look_at_monitors(&self) {
        let _ = crate::power::brightness(&self.sysfs);
    }

    pub fn apply_firewall(&self) {
        if crate::is_the_pc() {
            if let Err(e) = crate::firewall::apply(&self.settings) {
                eprintln!("encored: firewall: {e}");
            }
        }
    }

    pub fn apply_power(&self, reload: bool) {
        crate::power::apply(&self.settings, &self.sysfs, &self.logind, reload);
        crate::power::arm_start(&self.settings, &self.sysfs);
    }

    fn save(&self) -> std::io::Result<()> {
        std::fs::create_dir_all(&self.dir)?;
        let mut out = String::from("# EncoreOS settings (written by encored)\n");
        for (k, v) in &self.settings {
            out.push_str(&format!("{k}={v}\n"));
        }
        let tmp = self.dir.join("settings.conf.tmp");
        std::fs::write(&tmp, out)?;
        std::fs::rename(tmp, self.dir.join("settings.conf"))
    }
}

fn reply_ok(id: &Value, ok: Value) -> Value {
    map(vec![("v", Value::Integer(PROTOCOL_VERSION.into())), ("id", id.clone()), ("ok", ok)])
}

fn reply_err(id: &Value, code: &str, message: &str) -> Value {
    map(vec![
        ("v", Value::Integer(PROTOCOL_VERSION.into())),
        ("id", id.clone()),
        ("error", map(vec![("code", text(code)), ("message", text(message))])),
    ])
}

/// `dispatch`, with a panic in one service answered as an error: it would
/// otherwise poison the state and end every other service with it (found
/// 2026-12-22 on the image: a non-ASCII name in pci.ids).
pub fn dispatch_safely(st: &mut State, msg: &Value) -> Value {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| dispatch(st, msg))).unwrap_or_else(|_| {
        reply_err(&get(msg, "id").cloned().unwrap_or(Value::Null), "internal", "encored could not answer this")
    })
}

/// Prompter's shells (term.rs), unless "Allow Prompter" is off.
fn term(st: &State, id: &Value, what: &str, args: &Value) -> Value {
    if st.settings.get("allow-prompter").map(String::as_str) == Some("0") {
        crate::term::close_all();
        return reply_err(id, "off", "Prompter is turned off in the EncoreOS control panel");
    }
    let (n, rows, cols) = (uint_arg(args, "session"), uint_arg(args, "rows"), uint_arg(args, "columns"));
    let int = |n: u64| Value::Integer(n.into());
    let r = match what {
        "open" => crate::term::open(rows, cols).map(|n| vec![("session", int(n))]),
        "read" => crate::term::read(n, uint_arg(args, "seen"), uint_arg(args, "up")).map(|s| {
            // the cursor in one number: row * 256 + column + 1, 0 for none
            let cursor = s.cursor.map_or(0, |(r, c)| u64::from(r) * 256 + u64::from(c) + 1);
            vec![("changes", int(s.changes)), ("rows", Value::Array(s.rows.iter().map(|r| text(r)).collect())),
                 ("more", int(s.more.into())), ("cursor", int(cursor)), ("history", int(s.history as u64)),
                 ("back", int(s.back as u64)), ("title", text(&s.title)), ("bell", int(s.bell.into())),
                 ("ended", int(s.ended.into()))]
        }),
        "write" => crate::term::write(n, str_arg(args, "text"), uint_arg(args, "pasted") != 0).map(|()| vec![]),
        "drop" => {
            let on = st.settings.get("disks-pc").map(String::as_str) != Some("0");
            let home = st.settings.get("disks-home").map(String::as_str) != Some("0");
            let vols = crate::pcdisks::refresh(&st.sysfs, on, home, &st.dir);
            let mut typed = String::new();
            for f in get(args, "files").and_then(Value::as_array).into_iter().flatten().take(32) {
                match crate::documents::find(&vols, f.as_text().unwrap_or("")) {
                    Ok(p) => typed.push_str(&format!("{} ", crate::term::quoted(&p.to_string_lossy()))),
                    Err(e) => return reply_err(id, e, "a file dropped on Prompter"),
                }
            }
            crate::term::write(n, &typed, true).map(|()| vec![])
        }
        "key" => crate::term::key(n, str_arg(args, "key")).map(|()| vec![]),
        "run" => crate::term::run(str_arg(args, "command")).map(|n| vec![("job", int(n))]),
        "output" => crate::term::output(uint_arg(args, "job"), uint_arg(args, "from") as usize).map(|o| {
            vec![("done", int(o.done.into())), ("status", int(o.status)), ("next", int(o.next as u64)),
                 ("text", Value::Array(o.pieces.iter().map(|p| text(p)).collect()))]
        }),
        "stop" => crate::term::stop(uint_arg(args, "job")).map(|()| vec![]),
        "mouse" => crate::term::mouse(n, str_arg(args, "what"), uint_arg(args, "row"), uint_arg(args, "column"), uint_arg(args, "control") != 0)
            .map(|t| vec![("taken", int(t.into()))]),
        "resize" => crate::term::resize(n, rows, cols).map(|()| vec![]),
        _ => crate::term::close(n).map(|()| vec![]),
    };
    match r {
        Ok(v) => reply_ok(id, map(v)),
        Err(e) => reply_err(id, "failed", &e),
    }
}

pub fn dispatch(st: &mut State, msg: &Value) -> Value {
    let id = get(msg, "id").cloned().unwrap_or(Value::Null);
    let method = match get(msg, "method") {
        Some(Value::Text(m)) => m.as_str(),
        _ => return reply_err(&id, "bad-request", "no method"),
    };
    crate::realhw::mac_called();
    let empty = Value::Map(vec![]);
    let args = get(msg, "args").unwrap_or(&empty);
    match method {
        "bridge.version" => {
            let services = Value::Map(
                SERVICES.iter().map(|(n, v, _)| (text(n), Value::Integer((*v).into()))).collect(),
            );
            reply_ok(&id, map(vec![("protocol", Value::Integer(PROTOCOL_VERSION.into())), ("services", services)]))
        }
        "prefs.get" => {
            let s = Value::Map(st.settings.iter().map(|(k, v)| (text(k), text(v))).collect());
            reply_ok(&id, map(vec![("settings", s)]))
        }
        "prefs.set" => prefs_set(st, &id, args),
        "icons.for_app" => icons_for_app(st, &id, args),
        "programs.list" => reply_ok(&id, map(vec![("programs", Value::Array(
            crate::programs::list(crate::programs::all(), uint_arg(args, "from")).iter().map(|l| text(l)).collect()))])),
        "programs.read" => {
            let path = get(args, "path").and_then(|v| v.as_text()).unwrap_or("");
            match crate::programs::read(crate::programs::all(), path, uint_arg(args, "fork"), uint_arg(args, "offset")) {
                Some(d) => reply_ok(&id, map(vec![("data", Value::Bytes(d))])),
                None => reply_err(&id, "unknown", "no such program"),
            }
        }
        "disks.list" => reply_ok(&id, map(vec![("disks", Value::Array(crate::disks::list(&st.sysfs).iter().map(|d| text(d)).collect()))])),
        "disks.failing" => reply_ok(&id, map(vec![("models", Value::Array(crate::hardware::failing(&st.sysfs).iter().map(|d| text(d)).collect()))])),
        "disks.info" => match get(args, "disk") {
            Some(Value::Text(d)) => match crate::disks::info(&st.sysfs, &st.dev, d) {
                Some(i) => reply_ok(&id, map(vec![
                    ("size_mb", Value::Integer(i.size_mb.into())),
                    ("model", text(&i.model)),
                    ("removable", Value::Integer(u64::from(i.removable).into())),
                    ("systems", Value::Array(i.systems.iter().map(|s| text(s)).collect())),
                    ("free_mb", Value::Integer(i.free_mb.into())),
                ])),
                None => reply_err(&id, "not-found", "no such disk"),
            },
            _ => reply_err(&id, "bad-args", "disk must be text"),
        },
        "disks.pc" => {
            // ENCORED_PCDISKS_FAKE: a file of answer lines, for trying the
            // Mac side on a machine whose disks must not be touched
            if let Some(f) = std::env::var_os("ENCORED_PCDISKS_FAKE") {
                let lines = std::fs::read_to_string(f).unwrap_or_default();
                return reply_ok(&id, map(vec![("volumes", Value::Array(
                    lines.lines().filter(|l| !l.is_empty()).map(text).collect()))]));
            }
            let on = st.settings.get("disks-pc").map(String::as_str) != Some("0");
            let home = st.settings.get("disks-home").map(String::as_str) != Some("0");
            let vols = crate::pcdisks::refresh(&st.sysfs, on, home, &st.dir);
            // Mac OS tries for ten seconds to mount from a server that does
            // not answer, and every program on it waits. An error leaves
            // things as they are until it asks again.
            if !vols.is_empty() && !crate::pcdisks::server_answers() {
                return reply_err(&id, "starting", "the file server is not ready");
            }
            if !crate::pcdisks::mac_is_connected() {
                st.linux.trash.lock().unwrap_or_else(std::sync::PoisonError::into_inner).rescue(&vols, crate::pcdisks::linux_ids());
            }
            let start = crate::pcdisks::server_start();
            reply_ok(&id, map(vec![("volumes", Value::Array(vols.iter().map(|v| text(&format!(
                "{}\t{}\t{}\t{}\t{start}", v.name, u8::from(v.readonly), u8::from(v.removable), v.kind()))).collect()))]))
        }
        // Mac OS is about to restart or shut down: a file in its Trash that
        // is on a disk of ours, and the folder it was in (trash.rs)
        "disks.keep_trash" => {
            let on = |k: &str| st.settings.get(k).map(String::as_str) != Some("0");
            let vols = crate::pcdisks::refresh(&st.sysfs, on("disks-pc"), on("disks-home"), &st.dir);
            let arg = |k: &str| get(args, k).and_then(|v| v.as_text()).unwrap_or("");
            let item = match crate::documents::find(&vols, arg("item")) {
                Ok(p) => p,
                Err(code) => return reply_err(&id, code, arg("item")),
            };
            let folder = crate::documents::find_folder(&vols, arg("folder")).ok();
            let mut trash = st.linux.trash.lock().unwrap_or_else(std::sync::PoisonError::into_inner);
            if trash.keep(&vols, &item, folder.as_deref(), crate::pcdisks::linux_ids(), std::time::Instant::now()) {
                reply_ok(&id, map(vec![]))
            } else {
                reply_err(&id, "failed", "it could not be moved to the Linux trash")
            }
        }
        "disks.eject" => match get(args, "name") {
            Some(Value::Text(n)) => {
                let on = st.settings.get("disks-pc").map(String::as_str) != Some("0");
            let home = st.settings.get("disks-home").map(String::as_str) != Some("0");
                let vols = crate::pcdisks::refresh(&st.sysfs, on, home, &st.dir);
                let mounts = std::fs::read_to_string("/proc/mounts").unwrap_or_default();
                match crate::pcdisks::eject(&st.sysfs, n, &vols, &mounts) {
                    Ok(disk) => {
                        crate::pcdisks::refresh(&st.sysfs, on, home, &st.dir);   // serve what is left
                        reply_ok(&id, map(vec![("disk", text(&disk))]))
                    }
                    Err(e) => reply_err(&id, "failed", &e),
                }
            }
            _ => reply_err(&id, "bad-args", "name must be text"),
        },
        "library.search" => match get(args, "words") {
            Some(Value::Text(w)) => match st.library.search(&st.dir, w) {
                Ok(l) => reply_ok(&id, map(vec![("items", Value::Array(l.iter().map(|x| text(x)).collect()))])),
                Err((c, m)) => reply_err(&id, &c, &m),
            },
            _ => reply_err(&id, "bad-args", "words must be text"),
        },
        "library.details" => match get(args, "item") {
            Some(Value::Text(i)) => match st.library.details(&st.dir, i) {
                Ok(l) => reply_ok(&id, map(vec![("lines", Value::Array(l.iter().map(|x| text(x)).collect()))])),
                Err((c, m)) => reply_err(&id, &c, &m),
            },
            _ => reply_err(&id, "bad-args", "item must be text"),
        },
        "library.download" => match (get(args, "item"), get(args, "file")) {
            (Some(Value::Text(i)), Some(Value::Text(f))) => match st.library.download(&st.dir, i, f) {
                Ok(()) => reply_ok(&id, map(vec![])),
                Err((c, m)) => reply_err(&id, &c, &m),
            },
            _ => reply_err(&id, "bad-args", "item and file must be text"),
        },
        "system.update_check" => match st.updates.check() {
            Ok(f) => {
                let g = |i: usize| text(f.get(i).map(String::as_str).unwrap_or(""));
                reply_ok(&id, map(vec![("state", g(0)), ("current", g(1)), ("available", g(2)), ("notes", g(3))]))
            }
            Err((c, m)) => reply_err(&id, &c, &m),
        },
        "system.update_install" => match st.updates.install() {
            Ok(()) => reply_ok(&id, map(vec![])),
            Err((c, m)) => reply_err(&id, &c, &m),
        },
        "system.update_job" => {
            let (state, percent, message) = crate::library::update_status(&st.dir);
            reply_ok(&id, map(vec![("state", text(&state)), ("percent", Value::Integer(percent.into())),
                                   ("message", text(&message))]))
        }
        "library.job" => {
            let (state, percent, message, file) = crate::library::status(&st.dir);
            reply_ok(&id, map(vec![("state", text(&state)), ("percent", Value::Integer(percent.into())),
                                   ("message", text(&message)), ("file", text(&file))]))
        }
        "disks.servers" => {
            let l = crate::netshares::servers(&st.dir);
            reply_ok(&id, map(vec![("servers", Value::Array(l.iter().map(|x| text(x)).collect()))]))
        }
        "disks.shares" => {
            let g = |k: &str| match get(args, k) { Some(Value::Text(t)) => t.clone(), _ => String::new() };
            match crate::netshares::shares(&g("server"), &g("user"), &g("password")) {
                Ok(l) => reply_ok(&id, map(vec![("shares", Value::Array(l.iter().map(|x| text(x)).collect()))])),
                Err((c, m)) => reply_err(&id, &c, &m),
            }
        }
        "disks.connect" => {
            let g = |k: &str| match get(args, k) { Some(Value::Text(t)) => t.clone(), _ => String::new() };
            let remember = matches!(get(args, "remember"), Some(Value::Integer(n)) if i128::from(*n) != 0);
            match crate::netshares::connect(&st.dir, &g("server"), &g("share"), &g("user"), &g("password"), remember) {
                Ok(name) => reply_ok(&id, map(vec![("name", text(&name))])),
                Err((c, m)) => reply_err(&id, &c, &m),
            }
        }
        "disks.disconnect" => {
            let g = |k: &str| match get(args, k) { Some(Value::Text(t)) => t.clone(), _ => String::new() };
            crate::netshares::disconnect(&st.dir, &g("server"), &g("share"));
            reply_ok(&id, map(vec![]))
        }
        "disks.connected" => {
            let l = crate::netshares::connected(&st.dir);
            reply_ok(&id, map(vec![("shares", Value::Array(l.iter().map(|x| text(x)).collect()))]))
        }
        "disks.infinite_hd" => {
            let s = crate::infinitehd::status(&st.dir);
            reply_ok(&id, map(vec![
                ("state", text(&s.state)), ("percent", Value::Integer(s.percent.into())), ("message", text(&s.message)),
            ]))
        }
        "sound.devices" => reply_ok(&id, map(vec![
            ("devices", Value::Array(crate::sound::devices().iter().map(|l| text(l)).collect())),
        ])),
        "term.open" | "term.read" | "term.write" | "term.drop" | "term.run" | "term.output" | "term.stop" | "term.mouse" | "term.key" | "term.resize" | "term.close" => term(st, &id, &method[5..], args),
        "restore.list" | "restore.ask" | "restore.remove" => match crate::library::restore(&method[8..], str_arg(args, "what"), str_arg(args, "id"), &st.dir, &{
            let on = st.settings.get("disks-pc").map(String::as_str) != Some("0");
            let home = st.settings.get("disks-home").map(String::as_str) != Some("0");
            crate::pcdisks::refresh(&st.sysfs, on, home, &st.dir)
        }) {
            Ok(None) => reply_ok(&id, map(vec![])),
            Ok(Some(l)) => reply_ok(&id, map(vec![
                ("points", Value::Array(l.points.iter().map(|p| text(p)).collect())),
                ("asked", text(&l.asked)), ("asked_id", text(&l.asked_id)),
                ("available", Value::Integer(i64::from(!st.run.join("live").exists()).into()))])),
            Err(e) => reply_err(&id, "failed", &e),
        },
        "print.printers" => reply_ok(&id, map(vec![("names", Value::Array(crate::lpd::printers().iter().map(|n| text(n)).collect()))])),
        "print.printer" => reply_ok(&id, map(vec![("name", text(&crate::lpd::printer("").unwrap_or_default()))])),
        "sound.volume" => {
            let v = uint_arg(args, "volume") as u32;
            // three programs are asked, one after the other: not while Mac OS waits
            if cfg!(test) { crate::sound::follow(v) } else { std::thread::spawn(move || crate::sound::follow(v)); }
            reply_ok(&id, map(vec![]))
        }
        "sound.in_use" => reply_ok(&id, map(vec![
            ("programs", Value::Array(crate::inuse::programs().iter().map(|l| text(l)).collect())),
        ])),
        "sound.microphone" => reply_ok(&id, map(vec![
            ("level", Value::Integer(crate::sound::microphone().unwrap_or(crate::sound::NO_MICROPHONE).into()))])),
        "sound.set_microphone" => match crate::sound::set_microphone(uint_arg(args, "level") as u32) {
            Ok(()) => reply_ok(&id, map(vec![])),
            Err((code, message)) => reply_err(&id, &code, &message),
        },
        "sound.choose" => match crate::sound::choose(uint_arg(args, "id") as u32) {
            Ok(()) => reply_ok(&id, map(vec![])),
            Err((code, message)) => reply_err(&id, &code, &message),
        },
        // one radio switched on by itself: airplane mode is over, also for
        // the next start
        m @ ("wifi.power" | "bluetooth.power") if uint_arg(args, "on") != 0 && st.dir.join("airplane-mode").exists() => {
            let _ = std::fs::remove_file(st.dir.join("airplane-mode"));
            if m == "wifi.power" { wifi(st, &id, m, args) } else { bluetooth(st, &id, m, args) }
        }
        m if m.starts_with("bluetooth.") => bluetooth(st, &id, m, args),
        "network.list" => match st.network.list() {
            Ok(v) => reply_ok(&id, map(vec![("connections", Value::Array(v.iter().map(|l| text(&l.line())).collect()))])),
            Err(e) => reply_err(&id, "failed", &e),
        },
        "network.set" => {
            let t = |k: &str| match get(&args, k) { Some(Value::Text(s)) => s.clone(), _ => String::new() };
            let want = crate::network::Settings { manual: uint_arg(&args, "manual") != 0, address: t("address"),
                                                  mask: t("mask"), router: t("router"), dns: t("dns") };
            match st.network.set(&t("device"), &want) {
                Ok(()) => reply_ok(&id, map(vec![])),
                Err((code, message)) => reply_err(&id, &code, &message),
            }
        }
        "network.airplane" => {
            let a = st.network.airplane();
            reply_ok(&id, map(vec![("radios", Value::Integer(u64::from(a.is_some()).into())),
                                   ("on", Value::Integer(u64::from(a == Some(true)).into()))]))
        }
        "network.set_airplane" => match st.network.set_airplane(uint_arg(&args, "on") != 0, &st.dir) {
            Ok(()) => reply_ok(&id, map(vec![])),
            Err((code, message)) => reply_err(&id, &code, &message),
        },
        "network.vpns" => match st.network.vpns() {
            Ok(v) => reply_ok(&id, map(vec![("vpns", Value::Array(v.iter().map(|l| text(l)).collect()))])),
            Err(e) => reply_err(&id, "failed", &e),
        },
        m @ ("network.vpn_add" | "network.vpn_switch" | "network.vpn_remove") => {
            let t = |k: &str| match get(&args, k) { Some(Value::Text(s)) => s.clone(), _ => String::new() };
            let r = match m {
                "network.vpn_add" => st.network.vpn_add(&t("name"), &t("config"), &st.run).map(|n| vec![("added", text(&n))]),
                "network.vpn_switch" => st.network.vpn_switch(&t("uuid"), uint_arg(&args, "on") != 0).map(|_| vec![]),
                _ => st.network.vpn_remove(&t("uuid")).map(|_| vec![]),
            };
            match r { Ok(v) => reply_ok(&id, map(v)), Err((code, message)) => reply_err(&id, &code, &message) }
        }
        "network.change" => {
            use crate::network::Change;
            let (state, message) = match st.network.change() {
                Change::None => ("none", String::new()),
                Change::Running => ("running", String::new()),
                Change::Done => ("done", String::new()),
                Change::Failed(m) => ("failed", m),
            };
            reply_ok(&id, map(vec![("state", text(state)), ("message", text(&message))]))
        }
        m if m.starts_with("wifi.") => wifi(st, &id, m, args),
        "system.save_report" => match crate::report::save(&st.sysfs, &st.dev, &st.dir, &st.run) {
            Ok((device, file)) => reply_ok(&id, map(vec![("device", text(&device)), ("file", text(&file))])),
            Err((code, message)) => reply_err(&id, &code, &message),
        },
        "system.time" => reply_ok(&id, map(vec![("mac_seconds", Value::Integer(mac_now().into()))])),
        "system.set_time" => {
            let mac = uint_arg(&args, "mac_seconds") as i64;
            // local seconds since 1904 -> UTC: the zone's offset at about that time
            let (zi, lt) = crate::timezone::paths();
            let zone = crate::timezone::current(&lt);
            let off = crate::timezone::offset_now(&zi, &zone).unwrap_or(0);
            let unix = mac - 2_082_844_800 - off;
            if unix < 1_700_000_000 {
                return reply_err(&id, "bad-args", "that time is before EncoreOS existed");
            }
            st.settings.insert("time-network".into(), "0".into());
            if let Err(e) = st.save() {
                return reply_err(&id, "io", &e.to_string());
            }
            st.apply_time(true);
            if crate::is_the_pc() {
                let ts = libc::timespec { tv_sec: unix as libc::time_t, tv_nsec: 0 };
                // SAFETY: clock_settime reads the timespec we pass
                if unsafe { libc::clock_settime(libc::CLOCK_REALTIME, &ts) } != 0 {
                    return reply_err(&id, "io", &std::io::Error::last_os_error().to_string());
                }
                // the hardware clock too, so the time holds across a restart
                let _ = std::process::Command::new("hwclock").args(["--systohc", "--localtime"])
                    .stdout(std::process::Stdio::null()).stderr(std::process::Stdio::null()).status();
            }
            reply_ok(&id, map(vec![]))
        }
        "system.location" => {
            // the PC's zone as a Mac OS MachineLocation
            let (zi, lt) = crate::timezone::paths();
            let zone = crate::timezone::current(&lt);
            let place = crate::timezone::zones(&zi).into_iter().find(|z| z.name == zone);
            let off = crate::timezone::offset_now(&zi, &zone).unwrap_or(0);
            let std_off = crate::timezone::std_offset(&zi, &zone).unwrap_or(off);
            // the very place Mac OS chose while it is still in this zone
            let (lat, lon) = st.settings.get("time-place")
                .and_then(|p| crate::timezone::place_in(p, &zone))
                .unwrap_or_else(|| place.map(|p| (crate::timezone::degrees_to_fract(p.lat) as u32,
                    crate::timezone::degrees_to_fract(p.lon) as u32)).unwrap_or((0, 0)));
            reply_ok(&id, map(vec![
                ("zone", text(&zone)),
                ("latitude", Value::Integer(lat.into())),
                ("longitude", Value::Integer(lon.into())),
                ("gmt_delta", Value::Integer(crate::timezone::gmt_delta_raw(off, off != std_off).into())),
            ]))
        }
        "system.set_location" => {
            let (zi, _) = crate::timezone::paths();
            let lat = crate::timezone::fract_to_degrees(uint_arg(&args, "latitude") as u32 as i32);
            let lon = crate::timezone::fract_to_degrees(uint_arg(&args, "longitude") as u32 as i32);
            let gmt = crate::timezone::gmt_delta_seconds(uint_arg(&args, "gmt_delta") as u32);
            let zones = crate::timezone::zones(&zi);
            let Some(zone) = crate::timezone::pick(&zones, lat, lon, gmt, &|z| crate::timezone::offset_now(&zi, z)) else {
                return reply_err(&id, "unavailable", "no time zone information on this system");
            };
            st.settings.insert("time-zone".into(), zone.clone());
            st.settings.insert("time-place".into(), crate::timezone::place_text(&zone,
                uint_arg(&args, "latitude") as u32, uint_arg(&args, "longitude") as u32));
            if let Err(e) = st.save() {
                return reply_err(&id, "io", &e.to_string());
            }
            st.apply_time(false);
            let off = crate::timezone::offset_now(&zi, &zone).unwrap_or(gmt);
            let std_off = crate::timezone::std_offset(&zi, &zone).unwrap_or(off);
            reply_ok(&id, map(vec![("zone", text(&zone)),
                ("gmt_delta_now", Value::Integer(crate::timezone::gmt_delta_raw(off, off != std_off).into()))]))
        }
        "system.about" => {
            let lines = crate::hardware::about(&st.sysfs);
            reply_ok(&id, map(vec![("lines", Value::Array(lines.iter().map(|l| text(l)).collect()))]))
        }
        "system.backstage" => {
            let parts = crate::backstage::group(&st.sysfs, uint_arg(args, "group") as usize);
            reply_ok(&id, map(vec![("groups", Value::Array(crate::backstage::GROUPS.iter().map(|g| text(g)).collect())),
                ("lines", Value::Array(crate::backstage::lines(&parts).iter().map(|l| text(l)).collect()))]))
        }
        "system.monitor" => {
            let s = st.monitor.sample(&st.sysfs, &|app| {
                crate::linuxwin::apps(&crate::linuxwin::app_dirs()).iter().filter_map(|l| l.split_once('\t'))
                    .find(|(id, _)| *id == app).map_or(app, |(_, name)| name).into()
            });
            let u = |n: u64| Value::Integer(n.into());
            reply_ok(&id, map(vec![
                ("cpu", u(s.cpu as u64)),
                ("cores", Value::Array(s.cores.iter().map(|c| text(&c.to_string())).collect())),
                ("mem_used_mb", u(s.mem_used >> 20)), ("mem_total_mb", u(s.mem_total >> 20)),
                ("net_rx", u(s.net_rx)), ("net_tx", u(s.net_tx)),
                ("disk_read", u(s.disk_read)), ("disk_write", u(s.disk_write)),
                ("temp", u(s.temp as u64)), ("uptime", u(s.uptime)),
                ("procs", Value::Array(s.procs.iter().map(|l| text(l)).collect())),
            ]))
        }
        "system.restart_pc" | "system.shutdown_pc" => {
            // read by the session when macrt stops (os/buildroot ... /session)
            let what = if method == "system.restart_pc" { "reboot" } else { "poweroff" };
            match std::fs::create_dir_all(&st.run).and_then(|_| std::fs::write(st.run.join("after-mac"), what)) {
                Ok(()) => reply_ok(&id, map(vec![])),
                Err(e) => reply_err(&id, "io", &e.to_string()),
            }
        }
        "power.status" => {
            let p = crate::power::status(&st.sysfs);
            let u = |v: u64| Value::Integer(v.into());
            reply_ok(&id, map(vec![
                ("ac", u(p.ac)), ("batteries", u(p.batteries)), ("percent", u(p.percent)),
                ("state", text(&p.state)), ("minutes", u(p.minutes)), ("health", u(p.health)),
                ("cycles", u(p.cycles)), ("limit", u(p.limit)), ("can_limit", u(p.can_limit)),
                ("profile", text(&p.profile)),
            ]))
        }
        "linux.poll" => reply_ok(&id, map(vec![
            ("events", Value::Array(st.linux.poll(|| {
                let on = |k: &str| st.settings.get(k).map(String::as_str) != Some("0");
                crate::pcdisks::refresh(&st.sysfs, on("disks-pc"), on("disks-home"), &st.dir)
            }).iter().map(|l| text(l)).collect())),
        ])),
        "linux.apps" => reply_ok(&id, map(vec![
            ("apps", Value::Array(crate::linuxwin::apps(&crate::linuxwin::app_dirs()).iter().map(|l| text(l)).collect())),
        ])),
        "linux.search" => match get(args, "words") {
            Some(Value::Text(w)) => match crate::linuxwin::search(w) {
                Ok(l) => reply_ok(&id, map(vec![("apps", Value::Array(l.iter().map(|x| text(x)).collect()))])),
                Err((c, m)) => reply_err(&id, &c, &m),
            },
            _ => reply_err(&id, "bad-args", "words must be text"),
        },
        "linux.install" | "linux.remove" => match get(args, "app") {
            Some(Value::Text(a)) => match st.jobs.start(if method == "linux.install" { "install" } else { "remove" }, a) {
                Ok(()) => reply_ok(&id, map(vec![])),
                Err((c, m)) => reply_err(&id, &c, &m),
            },
            _ => reply_err(&id, "bad-args", "app must be text"),
        },
        "linux.installed" => match crate::linuxwin::installed() {
            Ok(l) => reply_ok(&id, map(vec![("apps", Value::Array(l.iter().map(|x| text(x)).collect()))])),
            Err((c, m)) => reply_err(&id, &c, &m),
        },
        "linux.update" => match st.jobs.update() {
            Ok(()) => reply_ok(&id, map(vec![])),
            Err((c, m)) => reply_err(&id, &c, &m),
        },
        "linux.job" => {
            let (state, percent, message, app) = crate::linuxwin::job_status();
            reply_ok(&id, map(vec![("state", text(&state)), ("percent", Value::Integer(percent.into())),
                                   ("message", text(&message)), ("app", text(&app))]))
        }
        "linux.open" | "linux.drop" => {
            let Some(Value::Array(items)) = get(args, "files") else {
                return reply_err(&id, "bad-args", "files must be an array");
            };
            let mut files = Vec::new();
            if !items.is_empty() {
                let on = st.settings.get("disks-pc").map(String::as_str) != Some("0");
                let home = st.settings.get("disks-home").map(String::as_str) != Some("0");
                let vols = crate::pcdisks::refresh(&st.sysfs, on, home, &st.dir);
                for i in items {
                    match crate::documents::find(&vols, i.as_text().unwrap_or("")) {
                        Ok(p) => files.push(p),
                        Err(code) => return reply_err(&id, code, i.as_text().unwrap_or("")),
                    }
                }
            }
            let app = get(args, "app").and_then(|v| v.as_text()).unwrap_or("");
            // documents opened from the Finder without an app: each with the
            // one for its kind (kinds.rs)
            if method == "linux.open" && app.is_empty() && !files.is_empty() {
                let apps = crate::linuxwin::entries(&crate::linuxwin::app_dirs());
                let n = files.len() as u64;
                let groups = match crate::kinds::by_app(files, &apps, &crate::linuxwin::home_dir(), &crate::linuxwin::system_root()) {
                    Ok(g) => g,
                    Err(f) => return reply_err(&id, "no-app", &f.file_name().unwrap_or_default().to_string_lossy()),
                };
                if let Some((_, f)) = groups.iter().find(|(a, f)| !crate::appsettings::sees(&st.dir, &crate::linuxwin::home_dir(), a, f.iter().map(|f| f.as_path()))) {
                    return reply_err(&id, "private", &f[0].file_name().unwrap_or_default().to_string_lossy());
                }
                let lines: Option<Vec<String>> = groups.iter().map(|(a, f)| crate::documents::command(a, f)).collect();
                let Some(lines) = lines else { return reply_err(&id, "bad-args", "nothing to open") };
                return match st.linux.write(&lines) {
                    Ok(_) => reply_ok(&id, map(vec![("opened", Value::Integer(n.into()))])),
                    Err((code, message)) => reply_err(&id, &code, &message),
                };
            }
            if !crate::appsettings::sees(&st.dir, &crate::linuxwin::home_dir(), app, files.iter().map(|f| f.as_path())) {
                return reply_err(&id, "private", app);
            }
            let line = if method == "linux.open" {
                crate::documents::command(app, &files)
            } else {
                crate::documents::drop_command(uint_arg(args, "window"), uint_arg(args, "x"), uint_arg(args, "y"),
                    &files, get(args, "text").and_then(|v| v.as_text()).unwrap_or(""))
            };
            let Some(line) = line else {
                return reply_err(&id, "bad-args", "nothing to open or drop");
            };
            match st.linux.write(&[line]) {
                Ok(_) => reply_ok(&id, map(vec![
                    (if method == "linux.open" { "opened" } else { "dropped" }, Value::Integer((files.len() as u64).into()))])),
                Err((code, message)) => reply_err(&id, &code, &message),
            }
        }
        "linux.drag_get" => {
            let on = st.settings.get("disks-pc").map(String::as_str) != Some("0");
            let home = st.settings.get("disks-home").map(String::as_str) != Some("0");
            let (files, dragged) = st.linux.dragged(uint_arg(args, "serial"));
            let vols = if files.is_empty() { Vec::new() } else { crate::pcdisks::refresh(&st.sysfs, on, home, &st.dir) };
            let names = files.iter().filter_map(|f| crate::documents::mac_path(&vols, f));
            reply_ok(&id, map(vec![("files", Value::Array(names.map(|n| text(&n)).collect())), ("text", text(&dragged))]))
        }
        "linux.send" => {
            let Some(Value::Array(items)) = get(args, "lines") else {
                return reply_err(&id, "bad-args", "lines must be an array");
            };
            let mut lines = Vec::new();
            for i in items {
                match i {
                    Value::Text(t) => lines.push(t.clone()),
                    _ => return reply_err(&id, "bad-args", "lines must be text"),
                }
            }
            if lines.iter().any(|l| l == "hello") {
                st.linux.choices.tell_again();      // Linux Windows started anew
                st.linux.menus.tell_again();
            }
            match st.linux.send(&lines) {
                Ok(n) => reply_ok(&id, map(vec![("sent", Value::Integer(n.into()))])),
                Err((code, message)) => reply_err(&id, &code, &message),
            }
        }
        "linux.storage" => match crate::linuxwin::storage() {
            Ok((set_up, bytes)) => reply_ok(&id, map(vec![("set_up", Value::Integer(u64::from(set_up).into())),
                                                          ("megabytes", Value::Integer((bytes / 1_000_000).into()))])),
            Err((code, message)) => reply_err(&id, &code, &message),
        },
        "linux.remove_system" => match st.jobs.remove_system() {
            Ok(()) => reply_ok(&id, map(vec![])),
            Err((code, message)) => reply_err(&id, &code, &message),
        },
        "linux.app_settings" => reply_ok(&id, map(vec![
            ("allowed", Value::Integer(crate::appsettings::allowed(&st.dir, str_arg(args, "app")).into()))])),
        "linux.set_app_settings" => match crate::appsettings::set(&st.dir, str_arg(args, "app"), uint_arg(args, "allowed")) {
            Ok(()) => reply_ok(&id, map(vec![])),
            Err(e) => reply_err(&id, "failed", &e.to_string()),
        },
        "linux.notified" => match crate::linuxwin::notified(&crate::linuxwin::notify_spool(), str_arg(args, "tag"), uint_arg(args, "choice"), str_arg(args, "reply")) {
            Ok(()) => reply_ok(&id, map(vec![])),
            Err(e) => reply_err(&id, "gone", &e.to_string()),
        },
        "linux.allow" => match (get(args, "id"), get(args, "yes")) {
            (Some(Value::Integer(n)), Some(Value::Integer(y))) => {
                let open = u64::try_from(*n).is_ok_and(|n| st.linux.asks.answer(n, i128::from(*y) == 1));
                reply_ok(&id, map(vec![("open", Value::Integer(u64::from(open).into()))]))
            }
            _ => reply_err(&id, "bad-args", "id and yes must be numbers"),
        },
        "linux.menus" => {
            let (serial, count, lines) = st.linux.menus.lines(get(args, "app").and_then(|v| v.as_text()).unwrap_or(""), uint_arg(args, "from") as usize);
            reply_ok(&id, map(vec![("serial", Value::Integer(serial.into())), ("count", Value::Integer((count as u64).into())),
                                   ("lines", Value::Array(lines.iter().map(|l| text(l)).collect()))]))
        }
        "linux.menu_choose" => {
            let app = get(args, "app").and_then(|v| v.as_text()).unwrap_or("");
            if st.linux.menus.choose(app, uint_arg(args, "serial"), uint_arg(args, "item")) {
                reply_ok(&id, map(vec![]))
            } else {
                reply_err(&id, "gone", "the application has no menus any more")
            }
        }
        "linux.choice" => match st.linux.choices.question(uint_arg(args, "id")) {
            Some(mut q) => {
                let home = crate::linuxwin::home_dir();
                if let Some(own) = crate::appsettings::own_folder(&st.dir, &q.app) {
                    if !crate::filedialog::outside(&home, &q.folder).is_some_and(
                        |p| crate::appsettings::sees(&st.dir, &home, &q.app, std::iter::once(p.as_path()))) {
                        q.folder = own;
                    }
                }
                let folder = crate::filedialog::start_folder(&pc_volumes(st), &home, &q);
                reply_ok(&id, map(vec![("kind", text(&q.kind)), ("app", text(&q.app)), ("title", text(&q.title)), ("button", text(&q.button)),
                                       ("name", text(&q.name)), ("folder", text(&folder)), ("multiple", Value::Integer(u64::from(q.multiple).into())),
                                       ("filters", Value::Array(q.filters.iter().map(|f| text(&f.name)).collect())),
                                       ("first", Value::Integer((q.first as u64).into())),
                                       ("choices", Value::Array(q.choices.iter().map(|c| text(c)).collect()))]))
            }
            None => reply_err(&id, "gone", "nobody waits for this answer"),
        },
        "linux.choice_types" => match st.linux.choices.question(uint_arg(args, "id")) {
            Some(q) => {
                let f = q.filters.get(uint_arg(args, "filter") as usize);
                reply_ok(&id, map(vec![("types", Value::Array(f.into_iter().flat_map(|f| &f.types).map(|t| text(t)).collect()))]))
            }
            None => reply_err(&id, "gone", "nobody waits for this answer"),
        },
        "linux.chosen" => {
            let n = uint_arg(args, "id");
            let Some(q) = st.linux.choices.question(n) else { return reply_err(&id, "gone", "nobody waits for this answer") };
            let mut answer = None;
            if uint_arg(args, "chosen") == 1 {
                let (vols, home) = (pc_volumes(st), crate::linuxwin::home_dir());
                let shown = get(args, "shown").and_then(|v| v.as_text()).unwrap_or("");
                let private = crate::appsettings::own_folder(&st.dir, &q.app).is_some();
                let mut l = Vec::new();
                for f in get(args, "files").and_then(|v| v.as_array()).into_iter().flatten().filter_map(|v| v.as_text()) {
                    match crate::filedialog::result(&vols, &home, &q, f, shown) {
                        Ok(p) if private && !crate::filedialog::outside(&home, &p).is_some_and(
                            |p| crate::appsettings::sees(&st.dir, &home, &q.app, std::iter::once(p.as_path()))) =>
                            return reply_err(&id, "private", f),
                        Ok(p) => l.push(p),
                        Err(code) => return reply_err(&id, code, f),
                    }
                }
                if l.is_empty() {
                    return reply_err(&id, "bad-args", "no files");
                }
                let choices = get(args, "choices").and_then(|v| v.as_array()).into_iter().flatten()
                    .filter_map(|v| v.as_text()?.parse().ok()).collect();
                let filter = uint_arg(args, "filter");
                answer = Some(crate::filedialog::Answer { files: l, filter: ((filter as usize) < q.filters.len()).then_some(filter), choices });
            }
            if st.linux.choices.answer(n, answer) { reply_ok(&id, map(vec![])) } else { reply_err(&id, "gone", "nobody waits for this answer") }
        }
        "linux.clip_get" => {
            let (t, serial) = st.linux.clip();
            reply_ok(&id, map(vec![("text", text(&t)), ("serial", Value::Integer(serial.into()))]))
        }
        "linux.clip_style" => {
            let (s, serial) = st.linux.clip_style();
            reply_ok(&id, map(vec![("runs", Value::Bytes(s.runs)), ("fonts", text(&s.fonts)), ("serial", Value::Integer(serial.into()))]))
        }
        "linux.clip_style_put" => match (get(args, "runs"), get(args, "fonts")) {
            (Some(Value::Bytes(r)), Some(Value::Text(f))) if r.len() <= 65_536 && f.len() <= 65_536 => {
                st.linux.set_clip_style(r, f);
                reply_ok(&id, map(vec![]))
            }
            _ => reply_err(&id, "bad-args", "runs must be bytes and fonts text"),
        },
        "linux.picture_get" => {
            // a piece fits the Mac side's 72 KB buffer with room to spare
            match st.linux.picture(uint_arg(args, "scale").clamp(1, 16) as usize, uint_arg(args, "offset") as usize, 60_000) {
                Some((piece, size)) => reply_ok(&id, map(vec![("data", Value::Bytes(piece)), ("size", Value::Integer((size as u64).into()))])),
                None => reply_err(&id, "none", "no picture was copied"),
            }
        }
        "linux.picture_put" => {
            let Some(Value::Bytes(data)) = get(args, "data") else { return reply_err(&id, "bad-args", "data must be bytes") };
            match st.linux.set_picture(uint_arg(args, "width") as usize, uint_arg(args, "height") as usize,
                                       uint_arg(args, "offset") as usize, data) {
                Ok(done) => reply_ok(&id, map(vec![("done", Value::Integer(u64::from(done).into()))])),
                Err((code, message)) => reply_err(&id, &code, &message),
            }
        }
        "linux.clip_set" => match get(args, "text") {
            Some(Value::Text(t)) => match st.linux.set_clip(t) {
                Ok(()) => reply_ok(&id, map(vec![])),
                Err((code, message)) => reply_err(&id, &code, &message),
            },
            _ => reply_err(&id, "bad-args", "text must be text"),
        },
        "install.disks" => {
            let live = crate::install::is_live(&st.run);
            match crate::install::disks(&st.run) {
                Ok(l) => reply_ok(&id, map(vec![
                    ("live", Value::Integer(u64::from(live).into())),
                    ("lines", Value::Array(l.iter().map(|s| text(s)).collect())),
                ])),
                Err((code, message)) => reply_err(&id, &code, &message),
            }
        }
        "install.plan" => {
            let t = |k: &str| match get(args, k) { Some(Value::Text(s)) => Some(s.clone()), _ => None };
            let mac_gb = match get(args, "mac_gb") {
                Some(Value::Integer(n)) => u64::try_from(*n).unwrap_or(0),
                _ => 0,
            };
            let (Some(disk), Some(mode), Some(size)) = (t("disk"), t("mode"), t("size")) else {
                return reply_err(&id, "bad-args", "disk, mode and size must be text");
            };
            let serial = t("serial").unwrap_or_default();
            let name = t("name").unwrap_or_default();
            match crate::install::plan(&st.run, &disk, &mode, &serial, &size, mac_gb, &name) {
                Ok(l) => reply_ok(&id, map(vec![("lines", Value::Array(l.iter().map(|s| text(s)).collect()))])),
                Err((code, message)) => reply_err(&id, &code, &message),
            }
        }
        "install.schedule" => match crate::install::schedule(&st.run) {
            Ok(()) => reply_ok(&id, map(vec![])),
            Err((code, message)) => reply_err(&id, &code, &message),
        },
        "install.cancel" => {
            crate::install::cancel(&st.run);
            reply_ok(&id, map(vec![]))
        }
        "boot.systems" => {
            let efi = st.sysfs.join("firmware/efi/efivars");
            let lines: Vec<Value> = if efi.exists() {
                crate::boot::systems(&efi).iter().map(|s| text(&format!("{}\t{}\t{}\t{}\t{}",
                    s.id, s.name, s.kind, u8::from(s.current), u8::from(s.default)))).collect()
            } else {
                // BIOS PCs: GRUB's environment block on an installed
                // EncoreOS's boot partition (tools/encoreos/update.py)
                crate::linuxwin::pytool("encoreos.update", &["bios-systems"]).output_within(60).ok()
                    .filter(|o| o.status.success())
                    .map(|o| String::from_utf8_lossy(&o.stdout).lines().filter(|l| l.split('\t').count() == 5)
                        .map(text).collect())
                    .unwrap_or_default()
            };
            reply_ok(&id, map(vec![
                ("uefi", Value::Integer(u64::from(efi.exists()).into())),
                ("systems", Value::Array(lines)),
            ]))
        }
        "boot.restart_into" | "boot.set_default" => {
            let Some(Value::Text(sys)) = get(args, "id") else { return reply_err(&id, "bad-args", "id must be text") };
            let efi = st.sysfs.join("firmware/efi/efivars");
            let bios = |what: &str| -> Result<(), String> {
                if !matches!(sys.as_str(), "encoreos" | "windows") {
                    return Err("no such system".into());
                }
                let o = crate::linuxwin::pytool("encoreos.update", &[what, sys]).output_within(60).map_err(|e| e.to_string())?;
                if o.status.success() { Ok(()) } else { Err(String::from_utf8_lossy(&o.stderr).trim().to_string()) }
            };
            let r = if method == "boot.set_default" {
                if efi.exists() { crate::boot::set_default(&efi, sys) } else { bios("bios-default") }
            } else {
                (if efi.exists() { crate::boot::set_next(&efi, sys) } else { bios("bios-next") }).and_then(|()| {
                    // the PC restarts when Mac OS has shut down (the session)
                    std::fs::create_dir_all(&st.run).and_then(|_| std::fs::write(st.run.join("after-mac"), "reboot"))
                        .map_err(|e| e.to_string())
                })
            };
            match r {
                Ok(()) => reply_ok(&id, map(vec![])),
                Err(e) => reply_err(&id, "failed", &format!("The startup system could not be changed. {e}")),
            }
        }
        "power.brightness" => {
            let b = crate::power::brightness(&st.sysfs);
            reply_ok(&id, map(vec![("available", Value::Integer(u64::from(b.is_some()).into())),
                                   ("percent", Value::Integer(b.unwrap_or(100).into()))]))
        }
        "power.set_brightness" => match crate::power::set_brightness(&st.sysfs, uint_arg(&args, "percent")) {
            Ok(p) => reply_ok(&id, map(vec![("now", Value::Integer(p.into()))])),
            Err((code, message)) => reply_err(&id, &code, &message),
        },
        "power.keyboard_light" => {
            let level = uint_arg(args, "level");
            let (levels, now) = crate::brightkeys::light_level(&st.sysfs, (level != 255).then_some(level)).unwrap_or((0, 0));
            reply_ok(&id, map(vec![("levels", Value::Integer(levels.into())), ("now", Value::Integer(now.into()))]))
        }
        "pads.list" => {
            crate::pads::write_hidden(&st.run, &st.dir);
            reply_ok(&id, map(vec![("pads", Value::Array(
                crate::pads::list(&st.run, &st.dir).iter().map(|l| text(l)).collect()))]))
        }
        "hardware.list" => reply_ok(&id, map(vec![("devices", Value::Array(
            crate::realhw::list(&st.dir, &st.sysfs, &st.run).iter().map(|l| text(l)).collect()))])),
        "hardware.choose" => {
            let s = |k: &str| get(args, k).and_then(|v| v.as_text()).unwrap_or("");
            match crate::realhw::choose(&st.dir, &st.sysfs, &st.run, s("device"), s("use")) {
                Ok(()) => reply_ok(&id, map(vec![])),
                Err((code, message)) => reply_err(&id, &code, &message),
            }
        }
        "pads.learned" => {
            let (count, held, inputs) = crate::pads::learned(&st.run);
            reply_ok(&id, map(vec![("count", Value::Integer(count.into())), ("held", Value::Integer(held.into())),
                                   ("inputs", text(&inputs))]))
        }
        "pads.settings" => reply_ok(&id, map(vec![("text", text(&crate::pads::settings(&st.dir)))])),
        "pads.set_settings" | "pads.front" | "pads.rumble" | "pads.learn" | "pads.add_mapping" => {
            let s = |k: &str| get(&args, k).and_then(|v| v.as_text()).unwrap_or("").to_string();
            let r = match method {
                "pads.set_settings" => crate::pads::set_settings(&st.dir, &st.run, &s("text")),
                "pads.front" => crate::pads::set_front(&st.run, &s("app")),
                "pads.rumble" => crate::pads::rumble(&st.run, uint_arg(&args, "slot")),
                "pads.learn" => crate::pads::learn(&st.run, &s("guid")),
                _ => crate::pads::add_mapping(&st.run, &st.dir, &s("line")),
            };
            match r {
                Ok(()) => reply_ok(&id, map(vec![])),
                Err((code, message)) => reply_err(&id, &code, &message),
            }
        }
        "power.idle_sleep" => {
            if crate::power::sound_playing(&crate::power::proc_asound()) {
                return reply_ok(&id, map(vec![("slept", Value::Integer(0.into()))]));
            }
            match crate::power::sleep() {
                Ok(()) => reply_ok(&id, map(vec![("slept", Value::Integer(1.into()))])),
                Err((code, message)) => reply_err(&id, &code, &message),
            }
        }
        "power.display" => {
            let on = uint_arg(args, "on") != 0;
            let done = (on || !crate::power::sound_playing(&crate::power::proc_asound()))
                && crate::power::panel_light(&st.sysfs, on);
            reply_ok(&id, map(vec![("done", Value::Integer(u64::from(done).into()))]))
        }
        "power.sleep" => match crate::power::sleep() {
            Ok(()) => reply_ok(&id, map(vec![])),
            Err((code, message)) => reply_err(&id, &code, &message),
        },
        _ => reply_err(&id, "unknown", "no such method"),
    }
}

fn str_arg<'a>(args: &'a Value, key: &str) -> &'a str {
    match get(args, key) {
        Some(Value::Text(t)) => t,
        _ => "",
    }
}

/// The volumes Mac OS has from the PC, brought up to date.
fn pc_volumes(st: &State) -> Vec<crate::pcdisks::Volume> {
    let on = |key: &str| st.settings.get(key).map(String::as_str) != Some("0");
    crate::pcdisks::refresh(&st.sysfs, on("disks-pc"), on("disks-home"), &st.dir)
}

fn uint_arg(args: &Value, key: &str) -> u64 {
    match get(args, key) {
        Some(Value::Integer(i)) => u64::try_from(*i).unwrap_or(0),
        _ => 0,
    }
}

/// The bluetooth service (src/bluetooth.rs).
fn bluetooth(st: &mut State, id: &Value, method: &str, args: &Value) -> Value {
    let b = &st.bluetooth;
    let on = uint_arg(args, "on") != 0;
    let address = match get(args, "address") { Some(Value::Text(a)) => a.as_str(), _ => "" };
    let done = match method {
        "bluetooth.status" => {
            let (state, scanning, j) = b.status();
            return reply_ok(id, map(vec![
                ("state", text(&state)), ("scanning", Value::Integer(u64::from(scanning).into())),
                ("job", text(if j.state.is_empty() { "idle" } else { &j.state })), ("address", text(&j.address)),
                ("code", text(&j.code)), ("message", text(&j.message)),
            ]));
        }
        "bluetooth.devices" =>
            return reply_ok(id, map(vec![("devices", Value::Array(b.devices().iter().map(|l| text(l)).collect()))])),
        "bluetooth.scan" => b.scan(on),
        "bluetooth.power" => b.power(on),
        "bluetooth.pair" => b.pair(address),
        "bluetooth.answer" => b.answer(uint_arg(args, "yes") != 0),
        "bluetooth.connect" => b.connect(address, on),
        "bluetooth.forget" => b.forget(address),
        _ => return reply_err(id, "unknown", "no such method"),
    };
    match done {
        Ok(()) => reply_ok(id, map(vec![])),
        Err((code, message)) => reply_err(id, &code, &message),
    }
}

/// The wifi service (src/wifi.rs); errors carry Mac-ready sentences.
fn wifi(st: &mut State, id: &Value, method: &str, args: &Value) -> Value {
    let w = &st.wifi;
    let err = |(code, message): (String, String)| reply_err(id, &code, &message);
    match method {
        "wifi.status" => {
            let s = w.status();
            reply_ok(id, map(vec![
                ("state", text(&s.state)), ("ssid", text(&s.ssid)), ("signal", Value::Integer(s.signal.into())),
                ("security", text(&s.security)), ("band", text(&s.band)), ("address", text(&s.address)),
                ("message", text(&s.message)),
            ]))
        }
        "wifi.scan" => match w.scan(uint_arg(args, "fresh") != 0) {
            Ok(nets) => reply_ok(id, map(vec![("networks", Value::Array(nets.iter().map(|n| text(&n.line())).collect()))])),
            Err(e) => err(e),
        },
        "wifi.join" => {
            let Some(Value::Text(ssid)) = get(args, "ssid") else { return reply_err(id, "bad-args", "ssid must be text") };
            let password = match get(args, "password") { Some(Value::Text(p)) => p.as_str(), _ => "" };
            match w.join(ssid, password, uint_arg(args, "hidden") != 0) {
                Ok(()) => reply_ok(id, map(vec![("state", text("joining"))])),
                Err(e) => err(e),
            }
        }
        "wifi.join_enterprise" => {
            let t = |k: &str| match get(args, k) { Some(Value::Text(s)) => s.clone(), _ => String::new() };
            let login = crate::wifi::Login { user: t("user"), verify: uint_arg(args, "verify") != 0 };
            match w.join_as(&t("ssid"), &t("password"), false, Some(login)) {
                Ok(()) => reply_ok(id, map(vec![("state", text("joining"))])),
                Err(e) => err(e),
            }
        }
        "wifi.forget" => match get(args, "ssid") {
            Some(Value::Text(ssid)) => match w.forget(ssid) {
                Ok(n) => reply_ok(id, map(vec![("removed", Value::Integer(n.into()))])),
                Err(e) => err(e),
            },
            _ => reply_err(id, "bad-args", "ssid must be text"),
        },
        "wifi.portal" => {
            let (p, url) = w.portal();
            reply_ok(id, map(vec![("portal", Value::Integer(u64::from(p).into())), ("url", text(&url))]))
        }
        "wifi.saved" => reply_ok(id, map(vec![("networks", Value::Array(w.saved().iter().map(|n| text(n)).collect()))])),
        "wifi.prefer" => match get(args, "ssid") {
            Some(Value::Text(ssid)) => match w.prefer(ssid, uint_arg(args, "place") as u32) {
                Ok(()) => reply_ok(id, map(vec![])),
                Err(e) => err(e),
            },
            _ => reply_err(id, "bad-args", "ssid must be text"),
        },
        "wifi.power" => match w.power(uint_arg(args, "on") != 0) {
            Ok(()) => reply_ok(id, map(vec![])),
            Err(e) => err(e),
        },
        _ => reply_err(id, "unknown", "no such method"),
    }
}

fn prefs_set(st: &mut State, id: &Value, args: &Value) -> Value {
    let Some(Value::Map(entries)) = get(args, "settings") else {
        return reply_err(id, "bad-args", "settings must be a map");
    };
    let mut new = Vec::new();
    for (k, v) in entries {
        match (k, v) {
            (Value::Text(k), Value::Text(v)) if KNOWN_KEYS.contains(&k.as_str()) && v.len() <= 64 => {
                // mac-disk-grow: the size Macintosh HD grows to at the next
                // Mac OS start (the session, mkhfs -g); MB or "max"
                let grow_ok = k != "mac-disk-grow" || v == "max" || v.parse::<u32>().map(|n| n <= 2 * 1024 * 1024).unwrap_or(false);
                let volume_ok = k != "sound-volume" || {
                    let n: Vec<_> = v.split(' ').map(|n| n.parse::<u32>().unwrap_or(999)).collect();
                    n.len() == 2 && n.iter().all(|&n| n <= 256)
                };
                if !grow_ok || !volume_ok || !crate::power::valid(k, v) || (k == "time-zone" && !crate::timezone::valid_name(v)) {
                    return reply_err(id, "bad-args", &format!("not a value for {k}: {v}"));
                }
                new.push((k.clone(), v.clone()))
            }
            (Value::Text(k), _) => return reply_err(id, "bad-args", &format!("not a setting: {k}")),
            _ => return reply_err(id, "bad-args", "keys and values must be text"),
        }
    }
    let (mut now, mut later) = (Vec::new(), Vec::new());
    for (k, v) in new {
        if APPLY_NOW.contains(&k.as_str()) { now.push(text(&k)) } else { later.push(text(&k)) }
        st.settings.insert(k, v);
    }
    if let Err(e) = st.save() {
        return reply_err(id, "io", &e.to_string());
    }
    if now.iter().any(|k| matches!(k, Value::Text(k) if k.starts_with("power-"))) {
        st.apply_power(true);
    }
    if now.iter().any(|k| matches!(k, Value::Text(k) if k.starts_with("time-"))) {
        st.apply_time(false);
    }
    if now.iter().any(|k| matches!(k, Value::Text(k) if k.starts_with("trackpad-"))) {
        // the touchpad helpers read the settings when they start
        let _ = std::process::Command::new("systemctl")
            .args(["try-restart", "encoreos-touchpad@*.service"])
            .stdout(std::process::Stdio::null()).stderr(std::process::Stdio::null()).spawn();
    }
    if now.iter().any(|k| matches!(k, Value::Text(k) if k == "classic-linux-icons" || k == "linux-badge")) {
        st.linux.asks.look_again();
    }
    if now.iter().any(|k| matches!(k, Value::Text(k) if k == "disks-infinite-hd")) {
        crate::infinitehd::apply(&st.dir, st.settings.get("disks-infinite-hd").map(String::as_str) == Some("1"));
    }
    reply_ok(id, map(vec![("applied", Value::Array(now)), ("at_restart", Value::Array(later))]))
}

/// A classic icon family for a Linux program. Converting is EncoreOS's
/// Python converter (tools/encoreos/icons),
/// run without a shell, with the app name passed as one argument.
fn icons_for_app(st: &mut State, id: &Value, args: &Value) -> Value {
    let Some(Value::Text(app)) = get(args, "app") else {
        return reply_err(id, "bad-args", "app must be text");
    };
    if app.is_empty() || app.len() > 255 || app.contains('\0') {
        return reply_err(id, "bad-args", "bad app name");
    }
    let cache = st.dir.join("icons");
    let out = st.dir.join("icon-out.icns");
    let mut cmd = match std::env::var("ENCOREOS_TOOL") {
        Ok(tool) => {
            let mut c = Command::new(tool);
            c.args(["icon", "app"]);
            c
        }
        Err(_) => crate::linuxwin::pytool("encoreos.icons", &["app"]),
    };
    // where linux.apps finds the apps: the Linux system's as well
    let dirs = std::env::join_paths(crate::linuxwin::app_dirs()).unwrap_or_default();
    cmd.arg(app).arg(&out).arg("--cache").arg(&cache).env("XDG_DATA_DIRS", dirs);
    if st.settings.get("linux-badge").map(String::as_str) == Some("0") {
        cmd.arg("--no-badge");
    }
    if st.settings.get("classic-linux-icons").map(String::as_str) == Some("0") {
        cmd.arg("--own");           // the app's artwork as it is
    }
    let _ = std::fs::create_dir_all(&st.dir);
    match cmd.output_within(60) {
        Ok(o) if o.status.success() => {
            let line = String::from_utf8_lossy(&o.stdout).trim().to_string();
            let source = icon_source(&line);
            match std::fs::read(&out) {
                Ok(bytes) => reply_ok(id, map(vec![("icns", Value::Bytes(bytes)), ("source", text(&source))])),
                Err(e) => reply_err(id, "io", &e.to_string()),
            }
        }
        Ok(o) => reply_err(id, "convert", String::from_utf8_lossy(&o.stderr).trim()),
        Err(e) => reply_err(id, "convert", &e.to_string()),
    }
}

/// "converted", "cache" or "generic" from the converter's line ("OUT: from
/// converted:PATH"). Without the path: Mac programs keep a few characters
/// for it, and one that is too long cost them the whole answer.
fn icon_source(line: &str) -> &str {
    line.split(": from ").nth(1).unwrap_or("").split(':').next().unwrap_or("")
}

/// The PC's local time in Mac OS's count: seconds since 1904-01-01 local
/// (Mac OS keeps local time; 2,082,844,800 s from 1904 to 1970).
pub fn mac_now() -> u64 {
    let now = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0);
    let t = now as libc::time_t;
    let mut tm: libc::tm = unsafe { std::mem::zeroed() };
    // SAFETY: localtime_r only writes the tm we pass
    let off = if unsafe { !libc::localtime_r(&t, &mut tm).is_null() } { tm.tm_gmtoff as i64 } else { 0 };
    (now as i64 + 2_082_844_800 + off).max(0) as u64
}

#[cfg(test)]
mod tests {
    #[test]
    fn mac_time_is_local_seconds_since_1904() {
        let unix = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap().as_secs() as i64;
        let d = super::mac_now() as i64 - (unix + 2_082_844_800);
        assert!(d.abs() <= 14 * 3600, "offset {d} is not a time zone");
    }

    use super::*;

    fn call(st: &mut State, method: &str, args: Value) -> Value {
        let msg = map(vec![("v", Value::Integer(1.into())), ("id", Value::Integer(7.into())),
                           ("method", text(method)), ("args", args)]);
        // round-trip through the wire format, as the guest would send it
        let mut wire = Vec::new();
        bridge::write_message(&mut wire, &msg).unwrap();
        let back = bridge::read_message(&mut &wire[..]).unwrap().unwrap();
        dispatch(st, &back)
    }

    fn tmp_state(name: &str) -> State {
        let dir = std::env::temp_dir().join(format!("encored-test-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        State::load(dir)
    }

    #[test]
    fn schema_matches_dispatch_table() {
        let schema: toml::Value =
            toml::from_str(&std::fs::read_to_string("../../bridge/schema.toml").unwrap()).unwrap();
        let services = schema["services"].as_table().unwrap();
        assert_eq!(services.len(), SERVICES.len(), "services in schema vs encored");
        for (name, version, methods) in SERVICES {
            let s = &services[*name];
            assert_eq!(s["version"].as_integer().unwrap() as u64, *version, "{name} version");
            let mut in_schema: Vec<&str> = s["methods"].as_table().unwrap().keys().map(String::as_str).collect();
            in_schema.sort();
            let mut ours = methods.to_vec();
            ours.sort();
            assert_eq!(in_schema, ours, "{name} methods");
        }
        assert_eq!(schema["bridge"]["version"].as_integer().unwrap() as u64, PROTOCOL_VERSION);
    }

    #[test]
    fn a_new_start_of_mac_os_reads_the_settings_again() {
        let dir = std::env::temp_dir().join(format!("encored-started-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("settings.conf"), "# x\nmac-processor=g3\nclassic-a=1\n").unwrap();
        let mut st = State::load(dir.clone());
        st.run = dir.clone();
        assert_eq!(st.settings.get("mac-processor").map(String::as_str), Some("g3"));
        // what the session does when Mac OS did not start with a G3
        std::fs::write(dir.join("settings.conf"), "# x\nclassic-a=1\nmac-processor=g4\n").unwrap();
        st.mac_started();
        assert_eq!(st.settings.get("mac-processor").map(String::as_str), Some("g4"));
        assert_eq!(st.settings.len(), 2);
        assert!(dir.join("mac-up").exists());
        // no file (nothing saved yet): what is in memory stays
        std::fs::remove_file(dir.join("settings.conf")).unwrap();
        st.mac_started();
        assert_eq!(st.settings.len(), 2);
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn version_and_unknown() {
        let mut st = tmp_state("v");
        let r = call(&mut st, "bridge.version", Value::Map(vec![]));
        assert_eq!(get(&r, "id"), Some(&Value::Integer(7.into())));
        assert!(get(get(&r, "ok").unwrap(), "services").is_some());
        let r = call(&mut st, "shell.run", Value::Map(vec![]));
        assert_eq!(get(get(&r, "error").unwrap(), "code"), Some(&text("unknown")));
    }

    #[test]
    fn prefs_round_trip_and_persist() {
        let mut st = tmp_state("p");
        let set = map(vec![("settings", map(vec![("mac-memory-mb", text("1024")), ("linux-badge", text("0"))]))]);
        let r = call(&mut st, "prefs.set", set);
        let ok = get(&r, "ok").unwrap();
        assert_eq!(get(ok, "applied"), Some(&Value::Array(vec![text("linux-badge")])));
        assert_eq!(get(ok, "at_restart"), Some(&Value::Array(vec![text("mac-memory-mb")])));
        let again = State::load(st.dir.clone());
        assert_eq!(again.settings.get("mac-memory-mb").map(String::as_str), Some("1024"));
        let r = call(&mut st, "prefs.get", Value::Map(vec![]));
        let s = get(get(&r, "ok").unwrap(), "settings").unwrap();
        assert_eq!(get(s, "linux-badge"), Some(&text("0")));
    }

    #[test]
    fn prefs_refuses_unknown_keys() {
        let mut st = tmp_state("u");
        let r = call(&mut st, "prefs.set", map(vec![("settings", map(vec![("LD_PRELOAD", text("x"))]))]));
        assert_eq!(get(get(&r, "error").unwrap(), "code"), Some(&text("bad-args")));
        assert!(st.settings.is_empty());
    }

    #[test]
    fn mac_disk_grow_takes_sizes_or_max() {
        let mut st = tmp_state("g");
        for (v, ok) in [("65536", true), ("max", true), ("0", true), ("big", false), ("-1", false), ("99999999", false)] {
            let r = call(&mut st, "prefs.set", map(vec![("settings", map(vec![("mac-disk-grow", text(v))]))]));
            assert_eq!(get(&r, "ok").is_some(), ok, "{v}");
        }
        assert_eq!(st.settings.get("mac-disk-grow").map(String::as_str), Some("0"));
    }

    #[test]
    fn volume_is_two_numbers() {
        let root = std::env::temp_dir().join(format!("encored-volume-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let mut st = State::load(root.clone());
        for (v, ok) in [("180 90", true), ("0 256", true), ("257 0", false), ("180", false), ("", false), ("1 2 3", false), ("$(x) 1", false)] {
            let r = call(&mut st, "prefs.set", map(vec![("settings", map(vec![("sound-volume", text(v))]))]));
            assert_eq!(get(&r, "ok").is_some(), ok, "{v}");
        }
        assert_eq!(State::load(root.clone()).settings.get("sound-volume").map(String::as_str), Some("0 256"));
        let _ = std::fs::remove_dir_all(&root);
    }

    #[test]
    fn disks_from_a_fake_tree() {
        let root = std::env::temp_dir().join(format!("encored-disks-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let sys = root.join("sys/block");
        std::fs::create_dir_all(sys.join("nvme0n1/nvme0n1p3")).unwrap();
        std::fs::create_dir_all(sys.join("nvme0n1/device")).unwrap();
        std::fs::create_dir_all(sys.join("sr0")).unwrap();
        std::fs::create_dir_all(sys.join("loop0")).unwrap();
        std::fs::write(sys.join("nvme0n1/size"), "1000215216\n").unwrap();
        std::fs::write(sys.join("nvme0n1/removable"), "0\n").unwrap();
        std::fs::write(sys.join("nvme0n1/device/model"), "Example SSD 512GB   \n").unwrap();
        // Windows in the first 200 GiB; the rest of the disk is free
        std::fs::write(sys.join("nvme0n1/nvme0n1p3/start"), "2048\n").unwrap();
        std::fs::write(sys.join("nvme0n1/nvme0n1p3/size"), format!("{}\n", 200u64 * 1024 * 1024 * 2)).unwrap();
        std::fs::create_dir_all(root.join("dev")).unwrap();
        let mut ntfs = vec![0u8; 4096];
        ntfs[3..11].copy_from_slice(b"NTFS    ");
        std::fs::write(root.join("dev/nvme0n1p3"), ntfs).unwrap();
        let mut st = tmp_state("d");
        st.sysfs = root.join("sys");
        st.dev = root.join("dev");
        let r = call(&mut st, "disks.list", Value::Map(vec![]));
        assert_eq!(get(get(&r, "ok").unwrap(), "disks"), Some(&Value::Array(vec![text("nvme0n1")])));
        // (vdb is added below, after the list check)
        let r = call(&mut st, "disks.info", map(vec![("disk", text("nvme0n1"))]));
        let ok = get(&r, "ok").unwrap();
        assert_eq!(get(ok, "size_mb"), Some(&Value::Integer(488386u64.into())));
        assert_eq!(get(ok, "model"), Some(&text("Example SSD 512GB")));
        assert_eq!(get(ok, "systems"), Some(&Value::Array(vec![text("Windows")])));
        // (1000215216 - 34 - (2048 + 419430400)) sectors * 512 / 1 MiB
        assert_eq!(get(ok, "free_mb"), Some(&Value::Integer(283585u64.into())));
        // a disk without partitions holding a file system has no free space
        std::fs::create_dir_all(sys.join("vdb")).unwrap();
        std::fs::write(sys.join("vdb/size"), "41943040\n").unwrap();
        let mut ext4 = vec![0u8; 4096];
        ext4[1080] = 0x53; ext4[1081] = 0xef;
        std::fs::write(root.join("dev/vdb"), ext4).unwrap();
        let r = call(&mut st, "disks.info", map(vec![("disk", text("vdb"))]));
        let ok = get(&r, "ok").unwrap();
        assert_eq!(get(ok, "systems"), Some(&Value::Array(vec![text("Linux")])));
        assert_eq!(get(ok, "free_mb"), Some(&Value::Integer(0u64.into())));
        // only listed disks: no reading arbitrary device paths
        let r = call(&mut st, "disks.info", map(vec![("disk", text("../etc/shadow"))]));
        assert_eq!(get(get(&r, "error").unwrap(), "code"), Some(&text("not-found")));
    }

    #[test]
    fn wifi_over_the_bridge() {
        use crate::wifi::tests::{Fake, DEV, LIST, SCAN};
        let fake = Fake::new(&[(DEV, Ok("wlp5s0:wifi:disconnected\n")), (LIST, Ok(SCAN)), (&["radio", "wifi"], Ok("enabled\n"))]);
        let mut st = tmp_state("w");
        st.wifi = crate::wifi::Wifi::new(fake.clone());
        st.wifi.nm_dir = st.dir.join("nm");
        let r = call(&mut st, "wifi.scan", map(vec![("fresh", Value::Integer(1.into()))]));
        let Some(Value::Array(nets)) = get(get(&r, "ok").unwrap(), "networks") else { panic!("{r:?}") };
        assert_eq!(nets[0], text("Singleton Mesh\t88\tWPA2/WPA3\t5 GHz\t1\t0"));
        assert!(fake.calls.lock().unwrap().iter().any(|c| c.ends_with(&["--rescan".into(), "yes".into()])));
        let r = call(&mut st, "wifi.join", map(vec![("ssid", text("Neighbour 6E")), ("password", text("hunter22"))]));
        assert_eq!(get(get(&r, "ok").unwrap(), "state"), Some(&text("joining")));
        let r = call(&mut st, "wifi.status", Value::Map(vec![]));
        assert_eq!(get(get(&r, "ok").unwrap(), "state"), Some(&text("idle")));
        let r = call(&mut st, "wifi.join", Value::Map(vec![]));
        assert_eq!(get(get(&r, "error").unwrap(), "code"), Some(&text("bad-args")));
        let r = call(&mut st, "wifi.power", map(vec![("on", Value::Integer(0.into()))]));
        assert!(get(&r, "ok").is_some());
        assert!(fake.calls.lock().unwrap().iter().any(|c| *c == ["radio", "wifi", "off"]));
    }

    #[test]
    fn pc_power_leaves_word_for_the_session() {
        let mut st = tmp_state("sys");
        st.run = st.dir.join("run");
        let r = call(&mut st, "system.restart_pc", Value::Map(vec![]));
        assert!(get(&r, "ok").is_some());
        assert_eq!(std::fs::read_to_string(st.run.join("after-mac")).unwrap(), "reboot");
        call(&mut st, "system.shutdown_pc", Value::Map(vec![]));
        assert_eq!(std::fs::read_to_string(st.run.join("after-mac")).unwrap(), "poweroff");
    }

    #[test]
    fn install_only_on_a_live_system_and_after_a_plan() {
        let mut st = tmp_state("inst");
        st.run = st.dir.join("run");
        std::fs::create_dir_all(&st.run).unwrap();
        // an installed EncoreOS: no disks offered, nothing planned
        let r = call(&mut st, "install.disks", Value::Map(vec![]));
        assert_eq!(get(get(&r, "ok").unwrap(), "live"), Some(&Value::Integer(0.into())));
        let args = || map(vec![("disk", text("/dev/sdz")), ("mode", text("free")), ("serial", text("X")),
                               ("size", text("1000")), ("mac_gb", Value::Integer(0.into())), ("name", text(""))]);
        let r = call(&mut st, "install.plan", args());
        assert_eq!(get(get(&r, "error").unwrap(), "code"), Some(&text("installed")));
        // live: Advanced and odd paths are refused before Setup is asked
        std::fs::write(st.run.join("live"), "").unwrap();
        let r = call(&mut st, "install.plan", map(vec![("disk", text("/dev/sdz")), ("mode", text("advanced")),
            ("size", text("1000"))]));
        assert_eq!(get(get(&r, "error").unwrap(), "code"), Some(&text("bad-args")));
        let r = call(&mut st, "install.plan", map(vec![("disk", text("/tmp/../dev/sda")), ("mode", text("free")),
            ("size", text("1000"))]));
        assert_eq!(get(get(&r, "error").unwrap(), "code"), Some(&text("bad-args")));
        // no plan yet: nothing to schedule
        let r = call(&mut st, "install.schedule", Value::Map(vec![]));
        assert_eq!(get(get(&r, "error").unwrap(), "code"), Some(&text("no-plan")));
        std::fs::write(st.run.join("install-plan.json"), "{}").unwrap();
        let r = call(&mut st, "install.schedule", Value::Map(vec![]));
        assert!(get(&r, "ok").is_some());
        assert_eq!(std::fs::read_to_string(st.run.join("after-mac")).unwrap(), "install");
        call(&mut st, "install.cancel", Value::Map(vec![]));
        assert!(!st.run.join("after-mac").exists() && !st.run.join("install-plan.json").exists());
    }

    #[test]
    fn an_icons_source_is_short() {
        assert_eq!(icon_source("/tmp/a.icns: from converted:/usr/share/icons/hicolor/48x48/apps/a from b.png"), "converted");
        assert_eq!(icon_source("/tmp/a.icns: from generic"), "generic");
        assert_eq!(icon_source(""), "");
    }

    #[test]
    fn changed_icon_settings_reach_mac_os() {
        let mut st = tmp_state("i");
        assert!(!st.linux.asks.events().contains(&"apps".to_string()));
        call(&mut st, "prefs.set", map(vec![("settings", map(vec![("classic-linux-icons", text("0"))]))]));
        assert!(st.linux.asks.events().contains(&"apps".to_string()));
        assert!(!st.linux.asks.events().contains(&"apps".to_string()));
    }
}
