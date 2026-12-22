// SPDX-License-Identifier: GPL-2.0-or-later
//! The `wifi` Bridge service: Wi-Fi managed from inside Mac OS 9.
//!
//! The AirPort-style Control Strip module and the Wi-Fi control panel
//! (docs/PROJECT.md, "Wi-Fi managed inside Mac OS 9") call this service;
//! Mac OS itself only ever sees an ordinary Ethernet link, so every Mac
//! program keeps working whatever the PC's radio is doing.
//!
//! The backend is NetworkManager through `nmcli` in terse mode, which is a
//! stable, documented interface, needs no D-Bus crate and is what the image
//! already carries (NetworkManager + wpa_supplicant with WPA3/SAE). Every
//! nmcli call goes through [`Runner`], so the tests drive the parser and
//! the join logic with recorded nmcli output instead of a real radio.
//!
//! Passwords never appear on a command line (where any local process could
//! read them in /proc/PID/cmdline). A new network is written as a
//! NetworkManager keyfile, mode 0600, into NetworkManager's own directory,
//! loaded with `nmcli connection load` and brought up with
//! `nmcli connection up`; the secret stays in that root-only file, which is
//! also where NetworkManager would have stored it, and the network joins by
//! itself at the next start.
//!
//! Joining takes seconds (association, the 4-way handshake, DHCP), so
//! `wifi.join` only starts it, on a thread, and returns at once; the Mac
//! side polls `wifi.status`, which reports "joining" and then the outcome
//! ("connected", "bad-password", "not-found", "failed"). The Mac never
//! waits on the radio with the Toolbox blocked.

use crate::within::Within;
use std::io::Write;
use std::os::unix::fs::OpenOptionsExt;
use std::path::PathBuf;
use std::process::{Command, Stdio};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

/// Runs one nmcli command and returns its standard output, or its error
/// text when it fails. Replaced by a recording fake in tests.
pub trait Runner: Send + Sync {
    fn run(&self, args: &[&str]) -> Result<String, String>;
}

/// The real thing: `nmcli` (or `$ENCORED_NMCLI`), no shell, stdin closed so
/// nmcli can never stop and wait for a password prompt.
pub struct Nmcli;

impl Runner for Nmcli {
    fn run(&self, args: &[&str]) -> Result<String, String> {
        let prog = std::env::var("ENCORED_NMCLI").unwrap_or_else(|_| "nmcli".into());
        let out = Command::new(prog)
            .args(args)
            .env("LC_ALL", "C") // nmcli's error texts are matched below
            .stdin(Stdio::null())
            .output_within(95)
            .map_err(|e| format!("nmcli: {e}"))?;
        if out.status.success() {
            Ok(String::from_utf8_lossy(&out.stdout).into_owned())
        } else {
            let err = String::from_utf8_lossy(&out.stderr).trim().to_string();
            Err(if err.is_empty() { format!("nmcli exited with {}", out.status) } else { err })
        }
    }
}

/// One network in range, strongest access point per name.
#[derive(Clone, Debug, PartialEq)]
pub struct Network {
    pub ssid: String,
    /// 0-100, NetworkManager's scale
    pub signal: u32,
    /// "", "WEP", "WPA", "WPA2", "WPA3", "WPA2/WPA3", "Enterprise", "Enhanced Open"
    pub security: String,
    /// "2.4 GHz", "5 GHz", "6 GHz" (6 GHz is Wi-Fi 6E or 7)
    pub band: String,
    pub current: bool,
    pub known: bool,
}

impl Network {
    /// The wire form for `wifi.scan`: tab-separated, in schema order.
    pub fn line(&self) -> String {
        format!("{}\t{}\t{}\t{}\t{}\t{}", clean(&self.ssid), self.signal, self.security, self.band,
                u8::from(self.current), u8::from(self.known))
    }
}

/// What `wifi.status` reports.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Status {
    /// no-device, off, idle, joining, connected, bad-password, not-found, failed
    pub state: String,
    pub ssid: String,
    pub signal: u32,
    pub security: String,
    pub band: String,
    pub address: String,
    pub message: String,
}

#[derive(Clone, Debug, PartialEq)]
enum Join {
    None,
    Running(String),
    Failed { ssid: String, code: String, message: String },
}

pub struct Wifi {
    runner: Arc<dyn Runner>,
    /// NetworkManager's keyfile directory (a temporary directory in tests)
    pub nm_dir: PathBuf,
    join: Arc<Mutex<Join>>,
    /// The radio's last status and when it was read; see [`Wifi::status`].
    cache: Arc<Mutex<Cache>>,
}

#[derive(Default)]
struct Cache {
    status: Option<(Instant, Status)>,
    refreshing: bool,
}

/// How old a cached radio status may be before it is read again.
const STATUS_TTL: Duration = Duration::from_millis(1000);

impl Wifi {
    pub fn new(runner: Arc<dyn Runner>) -> Wifi {
        let nm_dir = std::env::var_os("ENCORED_NM_DIR")
            .map(PathBuf::from)
            .unwrap_or_else(|| PathBuf::from("/etc/NetworkManager/system-connections"));
        Wifi { runner, nm_dir, join: Arc::new(Mutex::new(Join::None)), cache: Arc::new(Mutex::new(Cache::default())) }
    }

    fn nm(&self, args: &[&str]) -> Result<String, String> {
        self.runner.run(args)
    }

    fn device(&self) -> Option<(String, String)> {
        device(&*self.runner)
    }

    /// SSIDs with a saved NetworkManager profile, with the profiles' UUIDs.
    fn known(&self) -> Vec<(String, String)> {
        let Ok(out) = self.nm(&["-t", "-e", "yes", "-f", "UUID,TYPE", "connection", "show"]) else { return vec![] };
        let mut v = Vec::new();
        for f in out.lines().map(split_terse) {
            if f.len() >= 2 && f[1] == "802-11-wireless" {
                if let Ok(ssid) = self.nm(&["-g", "802-11-wireless.ssid", "connection", "show", "uuid", &f[0]]) {
                    v.push((ssid.trim_end_matches('\n').to_string(), f[0].clone()));
                }
            }
        }
        v
    }

    /// The networks in range. `fresh` waits for a new radio scan (a few
    /// seconds: the control panel's Refresh). Otherwise the answer is
    /// NetworkManager's latest results, at once (the Control Strip menu),
    /// and a new scan is asked for in the background so the next look is
    /// current; NetworkManager itself turns down scans asked for too often.
    pub fn scan(&self, fresh: bool) -> Result<Vec<Network>, (String, String)> {
        if self.device().is_none() {
            return Err(("no-device".into(), "This computer has no Wi-Fi card that EncoreOS can use.".into()));
        }
        let out = self
            .nm(&["-t", "-e", "yes", "-f", "IN-USE,SSID,SIGNAL,FREQ,SECURITY", "device", "wifi", "list",
                  "--rescan", if fresh { "yes" } else { "no" }])
            .map_err(|e| ("failed".to_string(), e))?;
        if !fresh && !cfg!(test) {
            let runner = self.runner.clone();
            std::thread::spawn(move || { let _ = runner.run(&["device", "wifi", "rescan"]); });
        }
        let known: Vec<String> = self.known().into_iter().map(|(s, _)| s).collect();
        Ok(parse_scan(&out, &known))
    }

    /// The radio's status, answered at once. The Control Strip module asks
    /// every couple of seconds from whatever program is in front, with the
    /// Toolbox waiting, so reading NetworkManager (several nmcli runs) must
    /// not happen on that path: the last reading is returned and, when it is
    /// over a second old, a new one is taken on a thread for the next call.
    /// Only the very first call reads synchronously.
    pub fn status(&self) -> Status {
        let cached = {
            let mut c = self.cache.lock().unwrap();
            // (tests read every time: their fake radio changes between calls)
            let stale = cfg!(test) || c.status.as_ref().is_none_or(|(t, _)| t.elapsed() >= STATUS_TTL);
            let have = c.status.as_ref().map(|(_, s)| s.clone());
            if stale && have.is_some() && !c.refreshing && !cfg!(test) {
                c.refreshing = true;
                let (runner, cache) = (self.runner.clone(), self.cache.clone());
                std::thread::spawn(move || {
                    let s = read_status(&*runner);
                    let mut c = cache.lock().unwrap();
                    c.status = Some((Instant::now(), s));
                    c.refreshing = false;
                });
            }
            if stale && (have.is_none() || cfg!(test)) { None } else { have }
        };
        let s = match cached {
            Some(s) => s,
            None => {
                let s = read_status(&*self.runner);
                self.cache.lock().unwrap().status = Some((Instant::now(), s.clone()));
                s
            }
        };
        self.with_join(s)
    }

    /// A change made from the Mac shows in the next status at once.
    fn invalidate(&self) {
        self.cache.lock().unwrap().status = None;
    }

    fn with_join(&self, mut s: Status) -> Status {
        // A join started from the Mac outranks what the device says, until
        // the device is connected to that very network.
        match self.join.lock().unwrap().clone() {
            Join::Running(ssid) if !(s.state == "connected" && s.ssid == ssid) => {
                s.state = "joining".into();
                s.ssid = ssid;
            }
            Join::Failed { ssid, code, message } if !(s.state == "connected" && s.ssid == ssid) => {
                s.state = code;
                s.ssid = ssid;
                s.message = message;
            }
            _ => {}
        }
        s
    }

    /// Start joining a network; the outcome shows in `status`.
    /// `password` is empty for open networks and for saved ones.
    pub fn join(&self, ssid: &str, password: &str, hidden: bool) -> Result<(), (String, String)> {
        self.join_as(ssid, password, hidden, None)
    }

    /// Join with a user name as well (Enterprise networks).
    pub fn join_as(&self, ssid: &str, password: &str, hidden: bool, login: Option<Login>)
        -> Result<(), (String, String)> {
        if login.as_ref().is_some_and(|l| l.user.is_empty() || l.user.len() > 128 || l.user.chars().any(|c| c.is_control())) {
            return Err(("bad-args".into(), "That user name cannot be used.".into()));
        }
        if ssid.is_empty() || ssid.len() > 32 {
            return Err(("bad-args".into(), "A network name is 1 to 32 bytes.".into()));
        }
        if password.len() > 128 || password.chars().any(|c| c.is_control()) {
            return Err(("bad-args".into(), "That password has characters a network password cannot have.".into()));
        }
        let Some((dev, _)) = self.device() else {
            return Err(("no-device".into(), "This computer has no Wi-Fi card that EncoreOS can use.".into()));
        };
        {
            let mut j = self.join.lock().unwrap();
            if matches!(*j, Join::Running(_)) {
                return Err(("busy".into(), "Already joining a network.".into()));
            }
            *j = Join::Running(ssid.to_string());
        }
        let runner = self.runner.clone();
        let job = self.join.clone();
        let nm_dir = self.nm_dir.clone();
        let cache = self.cache.clone();
        let known = self.known();
        let security = if hidden {
            None
        } else {
            self.nm(&["-t", "-e", "yes", "-f", "IN-USE,SSID,SIGNAL,FREQ,SECURITY", "device", "wifi", "list",
                      "--rescan", "no"])
                .ok()
                .and_then(|o| parse_scan(&o, &[]).into_iter().find(|n| n.ssid == ssid).map(|n| n.security))
        };
        let (ssid, password) = (ssid.to_string(), password.to_string());
        let work = move || {
            let outcome = join_now(&*runner, &nm_dir, &dev, &ssid, &password, hidden, security, login.as_ref(), &known);
            *job.lock().unwrap() = match outcome {
                Ok(()) => Join::None,
                Err((code, message)) => Join::Failed { ssid, code, message },
            };
            cache.lock().unwrap().status = None;
        };
        if cfg!(test) { work() } else { std::thread::spawn(work); }
        Ok(())
    }

    /// Forget a saved network: its profiles (and their stored passwords) go.
    pub fn forget(&self, ssid: &str) -> Result<u32, (String, String)> {
        let mut n = 0;
        for (s, uuid) in self.known() {
            if s == ssid {
                self.nm(&["connection", "delete", "uuid", &uuid]).map_err(|e| ("failed".to_string(), e))?;
                n += 1;
            }
        }
        let mut j = self.join.lock().unwrap();
        if matches!(&*j, Join::Failed { ssid: s, .. } if s == ssid) {
            *j = Join::None;
        }
        drop(j);
        self.invalidate();
        Ok(n)
    }

    /// Saved networks, preferred first, each with its profiles' UUIDs.
    /// NetworkManager joins the saved network in range with the highest
    /// `connection.autoconnect-priority`; profiles left at its default (0)
    /// keep NetworkManager's listing order among themselves.
    fn saved_ordered(&self) -> Vec<(String, Vec<String>, i64)> {
        let mut v: Vec<(String, Vec<String>, i64)> = Vec::new();
        for (ssid, uuid) in self.known() {
            let prio = self.nm(&["-g", "connection.autoconnect-priority", "connection", "show", "uuid", &uuid])
                .ok().and_then(|o| o.trim().parse::<i64>().ok()).unwrap_or(0);
            match v.iter_mut().find(|e| e.0 == ssid) {
                Some(e) => { e.1.push(uuid); e.2 = e.2.max(prio); }
                None => v.push((ssid, vec![uuid], prio)),
            }
        }
        v.sort_by_key(|e| std::cmp::Reverse(e.2));   // stable: ties keep their order
        v
    }

    /// The saved networks' names, preferred first (the panel's list).
    pub fn saved(&self) -> Vec<String> {
        self.saved_ordered().into_iter().map(|e| e.0).collect()
    }

    /// Move a saved network to `place` in the preferred order (0 = first;
    /// past the end = last). The whole order is written out as priorities
    /// N-1 .. 0, so it stays exact however NetworkManager lists profiles;
    /// only profiles whose priority changes are touched.
    pub fn prefer(&self, ssid: &str, place: u32) -> Result<(), (String, String)> {
        let mut v = self.saved_ordered();
        let Some(at) = v.iter().position(|e| e.0 == ssid) else {
            return Err(("not-saved".into(), format!("\u{201c}{ssid}\u{201d} is not a saved network.")));
        };
        let e = v.remove(at);
        let place = (place as usize).min(v.len());
        v.insert(place, e);
        let n = v.len() as i64;
        for (i, (_, uuids, old)) in v.iter().enumerate() {
            let prio = n - 1 - i as i64;
            if prio == *old && uuids.len() == 1 {
                continue;
            }
            for uuid in uuids {
                self.nm(&["connection", "modify", "uuid", uuid, "connection.autoconnect-priority", &prio.to_string()])
                    .map_err(|e| ("failed".to_string(), e))?;
            }
        }
        Ok(())
    }

    /// Whether the network wants a sign-in page first (a captive portal:
    /// hotel, café, airport), as NetworkManager's connectivity check finds
    /// it, and a plain-HTTP address to open so the portal's page appears.
    /// The check is configured in the image (NetworkManager.conf.d,
    /// 20-encoreos-connectivity.conf); the address is that check's own,
    /// which a portal redirects and which otherwise answers with a line of
    /// text. `ENCORED_PORTAL_URL` overrides it.
    pub fn portal(&self) -> (bool, String) {
        let c = self.nm(&["-t", "-f", "CONNECTIVITY", "general"]).unwrap_or_default();
        let url = std::env::var("ENCORED_PORTAL_URL").unwrap_or_else(|_| PORTAL_URL.to_string());
        (c.trim() == "portal", url)
    }

    /// Turn the radio on or off (AirPort's "Turn AirPort Off").
    pub fn power(&self, on: bool) -> Result<(), (String, String)> {
        let r = self.nm(&["radio", "wifi", if on { "on" } else { "off" }]).map(|_| ()).map_err(|e| ("failed".into(), e));
        self.invalidate();
        r
    }
}

/// NetworkManager's connectivity check address in the image (also what a
/// browser opens to reach a captive portal's sign-in page).
pub const PORTAL_URL: &str = "http://nmcheck.gnome.org/check_network_status.txt";

/// Read the radio's status from NetworkManager.
fn read_status(nm: &dyn Runner) -> Status {
    let mut s = Status::default();
    let Some((dev, state)) = device(nm) else {
        s.state = "no-device".into();
        return s;
    };
    let radio = nm.run(&["radio", "wifi"]).unwrap_or_default();
    s.state = if radio.trim() == "disabled" || state == "unavailable" {
        "off".into()
    } else if state == "connected" {
        "connected".into()
    } else if state.starts_with("connecting") {
        "joining".into()
    } else {
        "idle".into()
    };
    if s.state != "off" {
        if let Ok(out) = nm.run(&["-t", "-e", "yes", "-f", "IN-USE,SSID,SIGNAL,FREQ,SECURITY", "device", "wifi",
                                   "list", "--rescan", "no"]) {
            if let Some(n) = parse_scan(&out, &[]).into_iter().find(|n| n.current) {
                s.ssid = n.ssid;
                s.signal = n.signal;
                s.security = n.security;
                s.band = n.band;
            }
        }
    }
    if s.state == "connected" {
        if let Ok(a) = nm.run(&["-g", "IP4.ADDRESS", "device", "show", &dev]) {
            s.address = a.lines().next().unwrap_or("").split('/').next().unwrap_or("").to_string();
        }
    }
    s
}

/// The first Wi-Fi device and its NetworkManager state, if the PC has one.
fn device(nm: &dyn Runner) -> Option<(String, String)> {
    let out = nm.run(&["-t", "-e", "yes", "-f", "DEVICE,TYPE,STATE", "device"]).ok()?;
    out.lines().map(split_terse).find(|f| f.len() >= 3 && f[1] == "wifi").map(|f| (f[0].clone(), f[2].clone()))
}

/// The work of one join, off the Bridge thread.
#[allow(clippy::too_many_arguments)]
/// Who joins an Enterprise network, and whether the network must prove
/// itself with a certificate the PC trusts.
pub struct Login {
    pub user: String,
    pub verify: bool,
}

#[allow(clippy::too_many_arguments)]
fn join_now(nm: &dyn Runner, nm_dir: &std::path::Path, dev: &str, ssid: &str, password: &str, hidden: bool,
            security: Option<String>, login: Option<&Login>, known: &[(String, String)]) -> Result<(), (String, String)> {
    let existing = known.iter().find(|(s, _)| s == ssid).map(|(_, u)| u.clone());
    let uuid = match (&existing, password.is_empty()) {
        // a saved network: its stored password is used
        (Some(u), true) => u.clone(),
        _ => {
            let Some(sec) = security.or(if hidden { Some(if password.is_empty() { "" } else { "WPA2" }.into()) } else { None })
            else {
                return Err(("not-found".into(), format!("The network \u{201c}{ssid}\u{201d} is not in range.")));
            };
            if sec == "WEP" {
                return Err(("unsupported".into(), "WEP is not secure any more, and EncoreOS cannot join it. Change the \
                    network to WPA2 or WPA3.".into()));
            }
            if (sec == "Enterprise") != login.is_some() {
                return Err(("unsupported".into(), if login.is_some() {
                    "This network does not take a user name.".into()
                } else {
                    "This network needs a user name as well: choose it from the list of networks.".into()
                }));
            }
            if !sec.is_empty() && sec != "Enhanced Open" && password.is_empty() {
                return Err(("bad-password".into(), "This network needs a password.".into()));
            }
            if sec.starts_with("WPA") && sec != "WPA3" && !(8..=63).contains(&password.len())
                && !(password.len() == 64 && password.chars().all(|c| c.is_ascii_hexdigit())) {
                return Err(("bad-password".into(), "A WPA2 password is 8 to 63 characters.".into()));
            }
            // a new password for a saved network replaces its profile
            if let Some(u) = &existing {
                let _ = nm.run(&["connection", "delete", "uuid", u]);
            }
            let uuid = new_uuid();
            let path = nm_dir.join(format!("encoreos-{uuid}.nmconnection"));
            write_keyfile(&path, &uuid, ssid, &sec, password, hidden, login)
                .map_err(|e| ("failed".to_string(), format!("Could not save the network: {e}")))?;
            let p = path.to_string_lossy().into_owned();
            if let Err(e) = nm.run(&["connection", "load", &p]) {
                let _ = std::fs::remove_file(&path);
                return Err(("failed".into(), e));
            }
            uuid
        }
    };
    match nm.run(&["--wait", "45", "connection", "up", "uuid", &uuid, "ifname", dev]) {
        Ok(_) => Ok(()),
        Err(e) => {
            let code = classify(&e);
            // a profile we just made for a wrong password is not kept
            if existing.is_none() || !password.is_empty() {
                if code == "bad-password" {
                    let _ = nm.run(&["connection", "delete", "uuid", &uuid]);
                }
            }
            let message = match code {
                "bad-password" if login.is_some_and(|l| l.verify) => "The user name or password is not correct, or the \
                    network could not prove that it is genuine.".into(),
                "bad-password" if login.is_some() => "The user name or password is not correct.".into(),
                "bad-password" if existing.is_some() && password.is_empty() => format!("The saved password for \
                    \u{201c}{ssid}\u{201d} is not accepted any more. Join it again to type the new one."),
                "bad-password" => format!("The password for \u{201c}{ssid}\u{201d} is not correct."),
                "not-found" => format!("The network \u{201c}{ssid}\u{201d} is not in range."),
                _ => e,
            };
            Err((code.into(), message))
        }
    }
}

/// nmcli's activation errors in Mac OS words.
fn classify(err: &str) -> &'static str {
    let e = err.to_ascii_lowercase();
    if e.contains("secrets were required") || e.contains("no-secrets") || e.contains("supplicant-disconnect")
        || e.contains("802.1x supplicant") {
        "bad-password"
    } else if e.contains("ssid-not-found") || e.contains("no network with ssid") {
        "not-found"
    } else {
        "failed"
    }
}

/// A random UUID (version 4) from the kernel's generator.
fn new_uuid() -> String {
    if let Ok(u) = std::fs::read_to_string("/proc/sys/kernel/random/uuid") {
        return u.trim().to_string();
    }
    let mut b = [0u8; 16];
    if let Ok(mut f) = std::fs::File::open("/dev/urandom") {
        let _ = std::io::Read::read_exact(&mut f, &mut b);
    }
    b[6] = (b[6] & 0x0f) | 0x40;
    b[8] = (b[8] & 0x3f) | 0x80;
    let h: String = b.iter().map(|x| format!("{x:02x}")).collect();
    format!("{}-{}-{}-{}-{}", &h[0..8], &h[8..12], &h[12..16], &h[16..20], &h[20..32])
}

/// A NetworkManager keyfile (nm-settings-keyfile(5)). The SSID is written
/// as its byte list, which is exact for any name (spaces, semicolons,
/// non-ASCII); the password with GKeyFile's escapes.
fn keyfile(uuid: &str, ssid: &str, security: &str, password: &str, hidden: bool, login: Option<&Login>) -> String {
    let bytes: String = ssid.bytes().map(|b| format!("{b};")).collect();
    let mut k = format!(
        "[connection]\nid={}\nuuid={uuid}\ntype=wifi\nautoconnect=true\n\n[wifi]\nmode=infrastructure\nssid={bytes}\n",
        escape(&clean(ssid))
    );
    if hidden {
        k.push_str("hidden=true\n");
    }
    let mgmt = match security {
        "" => None,
        "Enhanced Open" => Some("owe"),
        "WPA3" => Some("sae"),
        _ => Some("wpa-psk"), // WPA, WPA2 and WPA2/WPA3 transition networks
    };
    if let Some(l) = login {
        // PEAP and TTLS with MSCHAPv2 inside: Active Directory, eduroam.
        // Without a check of the certificate anyone who names a network
        // the same gets the password's hash, so it is the default.
        k.push_str(&format!("\n[wifi-security]\nkey-mgmt=wpa-eap\n\n[802-1x]\neap=peap;ttls;\nidentity={}\npassword={}\n\
            phase2-auth=mschapv2\n", escape(&l.user), escape(password)));
        if l.verify {
            k.push_str("system-ca-certs=true\n");
            if let Some((_, domain)) = l.user.rsplit_once('@').filter(|(_, d)| d.contains('.')) {
                k.push_str(&format!("domain-suffix-match={}\n", escape(domain)));
            }
        }
    } else if let Some(m) = mgmt {
        k.push_str(&format!("\n[wifi-security]\nkey-mgmt={m}\n"));
        if m != "owe" {
            k.push_str(&format!("psk={}\n", escape(password)));
        }
    }
    k.push_str("\n[ipv4]\nmethod=auto\n\n[ipv6]\nmethod=auto\n");
    k
}

fn write_keyfile(path: &std::path::Path, uuid: &str, ssid: &str, security: &str, password: &str, hidden: bool,
                 login: Option<&Login>) -> std::io::Result<()> {
    if let Some(d) = path.parent() {
        std::fs::create_dir_all(d)?;
    }
    let mut f = std::fs::OpenOptions::new().write(true).create_new(true).mode(0o600).open(path)?;
    f.write_all(keyfile(uuid, ssid, security, password, hidden, login).as_bytes())?;
    f.sync_all()
}

/// GKeyFile value escapes.
fn escape(s: &str) -> String {
    let mut o = String::new();
    for (i, c) in s.chars().enumerate() {
        match c {
            '\\' => o.push_str("\\\\"),
            '\n' => o.push_str("\\n"),
            '\t' => o.push_str("\\t"),
            '\r' => o.push_str("\\r"),
            ' ' if i == 0 => o.push_str("\\s"),
            c => o.push(c),
        }
    }
    o
}

/// A network name safe for the tab-separated wire form.
fn clean(s: &str) -> String {
    s.chars().map(|c| if c.is_control() { '?' } else { c }).collect()
}

/// Split one line of `nmcli -t -e yes` output: fields are separated by
/// ':', and a literal ':' or '\' inside a field is escaped with '\'.
pub fn split_terse(line: &str) -> Vec<String> {
    let mut fields = vec![String::new()];
    let mut chars = line.chars();
    while let Some(c) = chars.next() {
        match c {
            '\\' => {
                if let Some(n) = chars.next() {
                    fields.last_mut().unwrap().push(n);
                }
            }
            ':' => fields.push(String::new()),
            c => fields.last_mut().unwrap().push(c),
        }
    }
    fields
}

fn band(freq: &str) -> String {
    let mhz: u32 = freq.split_whitespace().next().and_then(|f| f.parse().ok()).unwrap_or(0);
    match mhz {
        2400..=2500 => "2.4 GHz",
        4900..=5900 => "5 GHz",
        5925..=7125 => "6 GHz",
        _ => "",
    }
    .into()
}

/// nmcli's SECURITY column ("WPA2", "WPA2 WPA3", "WPA3", "WPA1 WPA2",
/// "WPA2 802.1X", "OWE", "WEP", "") in the words the control panel shows.
fn security(s: &str) -> String {
    let w: Vec<&str> = s.split_whitespace().collect();
    if w.is_empty() || w == ["--"] {
        return String::new();
    }
    if w.contains(&"802.1X") {
        return "Enterprise".into();
    }
    let has = |x: &str| w.contains(&x);
    if has("OWE") && !has("WPA2") && !has("WPA3") {
        return "Enhanced Open".into();
    }
    match (has("WPA3"), has("WPA2"), has("WPA1"), has("WEP")) {
        (true, true, _, _) => "WPA2/WPA3",
        (true, false, _, _) => "WPA3",
        (false, true, _, _) => "WPA2",
        (false, false, true, _) => "WPA",
        (_, _, _, true) => "WEP",
        _ => "WPA2",
    }
    .into()
}

/// `IN-USE,SSID,SIGNAL,FREQ,SECURITY` lines, one per access point, into one
/// entry per network name: the strongest access point (the one in use, if
/// any, decides "current"); hidden networks (no name) are left out, since
/// they are joined through "Other..."; current network first, then by
/// signal, then by name.
pub fn parse_scan(out: &str, known: &[String]) -> Vec<Network> {
    let mut nets: Vec<Network> = Vec::new();
    for f in out.lines().map(split_terse) {
        if f.len() < 5 || f[1].is_empty() {
            continue;
        }
        let n = Network {
            ssid: f[1].clone(),
            signal: f[2].trim().parse::<u32>().unwrap_or(0).min(100),
            security: security(&f[4]),
            band: band(&f[3]),
            current: f[0].trim() == "*",
            known: known.contains(&f[1]),
        };
        match nets.iter_mut().find(|m| m.ssid == n.ssid) {
            Some(m) => {
                let cur = m.current || n.current;
                if n.current || (!m.current && n.signal > m.signal) {
                    *m = n;
                }
                m.current = cur;
            }
            None => nets.push(n),
        }
    }
    nets.sort_by(|a, b| b.current.cmp(&a.current).then(b.signal.cmp(&a.signal)).then(a.ssid.cmp(&b.ssid)));
    nets
}

#[cfg(test)]
pub mod tests {
    use super::*;

    /// nmcli stand-in: answers from a table of (argument prefix, reply) and
    /// records every call, so tests can check that no password reaches argv.
    pub struct Fake {
        pub replies: Mutex<Vec<(Vec<String>, Result<String, String>)>>,
        pub calls: Mutex<Vec<Vec<String>>>,
    }

    impl Fake {
        pub fn new(table: &[(&[&str], Result<&str, &str>)]) -> Arc<Fake> {
            Arc::new(Fake {
                replies: Mutex::new(
                    table.iter()
                        .map(|(a, r)| (a.iter().map(|s| s.to_string()).collect(),
                                       r.map(str::to_string).map_err(str::to_string)))
                        .collect(),
                ),
                calls: Mutex::new(vec![]),
            })
        }
        pub fn set(&self, prefix: &[&str], r: Result<&str, &str>) {
            let p: Vec<String> = prefix.iter().map(|s| s.to_string()).collect();
            let mut t = self.replies.lock().unwrap();
            t.retain(|(a, _)| *a != p);
            t.insert(0, (p, r.map(str::to_string).map_err(str::to_string)));
        }
    }

    impl Runner for Fake {
        fn run(&self, args: &[&str]) -> Result<String, String> {
            self.calls.lock().unwrap().push(args.iter().map(|s| s.to_string()).collect());
            for (prefix, r) in self.replies.lock().unwrap().iter() {
                if args.len() >= prefix.len() && prefix.iter().zip(args).all(|(p, a)| p == a) {
                    return r.clone();
                }
            }
            Ok(String::new())
        }
    }

    // Recorded with NetworkManager 1.52 (`-t -e yes`); one network has two
    // access points (2.4 and 5 GHz), names with ':' and '\' are escaped.
    pub const SCAN: &str = "\
 :Shop Guest:42:2437 MHz:\n\
*:Singleton Mesh:88:5180 MHz:WPA2 WPA3\n\
 :Singleton Mesh:61:2412 MHz:WPA2 WPA3\n\
 :Neighbour 6E:35:6115 MHz:WPA3\n\
 :Cafe\\: Free\\\\Fast:20:2462 MHz:OWE\n\
 :Office:50:5500 MHz:WPA2 802.1X\n\
 :::5745 MHz:WPA2\n\
 :Old Router:12:2412 MHz:WPA1 WPA2\n";

    pub const LIST: &[&str] = &["-t", "-e", "yes", "-f", "IN-USE,SSID,SIGNAL,FREQ,SECURITY", "device", "wifi", "list"];
    pub const DEV: &[&str] = &["-t", "-e", "yes", "-f", "DEVICE,TYPE,STATE", "device"];

    #[test]
    fn terse_fields_and_escapes() {
        assert_eq!(split_terse(" :Cafe\\: Free\\\\Fast:20"), vec![" ", "Cafe: Free\\Fast", "20"]);
        assert_eq!(split_terse("a::b"), vec!["a", "", "b"]);
    }

    #[test]
    fn scan_merges_access_points_and_names_security() {
        let nets = parse_scan(SCAN, &["Old Router".to_string()]);
        let names: Vec<&str> = nets.iter().map(|n| n.ssid.as_str()).collect();
        assert_eq!(names, ["Singleton Mesh", "Office", "Shop Guest", "Neighbour 6E", "Cafe: Free\\Fast", "Old Router"]);
        let mesh = &nets[0];
        assert!(mesh.current);
        assert_eq!((mesh.signal, mesh.band.as_str(), mesh.security.as_str()), (88, "5 GHz", "WPA2/WPA3"));
        assert_eq!(nets[1].security, "Enterprise");
        assert_eq!(nets[2].security, "");
        assert_eq!((nets[3].band.as_str(), nets[3].security.as_str()), ("6 GHz", "WPA3"));
        assert_eq!(nets[4].security, "Enhanced Open");
        assert_eq!(nets[5].security, "WPA2");
        assert!(nets[5].known && !nets[0].known);
        assert_eq!(nets[0].line(), "Singleton Mesh\t88\tWPA2/WPA3\t5 GHz\t1\t0");
    }

    #[test]
    fn keyfile_is_exact_for_odd_names_and_passwords() {
        let k = keyfile("u-1", "Caf\u{e9}; Net", "WPA3", " p\\w", false, None);
        assert!(k.contains("ssid=67;97;102;195;169;59;32;78;101;116;\n"), "{k}");
        assert!(k.contains("key-mgmt=sae\npsk=\\sp\\\\w\n"), "{k}");
        let k = keyfile("u-2", "Shop Guest", "", "", true, None);
        assert!(!k.contains("wifi-security") && k.contains("hidden=true"));
        assert!(keyfile("u-3", "x", "WPA2/WPA3", "12345678", false, None).contains("key-mgmt=wpa-psk"));
        assert!(!keyfile("u-4", "x", "Enhanced Open", "", false, None).contains("psk="));
    }

    fn wifi(fake: &Arc<Fake>, name: &str) -> Wifi {
        let mut w = Wifi::new(fake.clone());
        w.nm_dir = std::env::temp_dir().join(format!("encored-nm-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&w.nm_dir);
        w
    }

    #[test]
    fn join_writes_a_private_keyfile_and_never_passes_the_password() {
        use std::os::unix::fs::PermissionsExt;
        let fake = Fake::new(&[(DEV, Ok("wlp5s0:wifi:disconnected\n")), (LIST, Ok(SCAN))]);
        let w = wifi(&fake, "join");
        w.join("Neighbour 6E", "correct horse", false).unwrap();
        assert_eq!(w.status().state, "idle", "the fake device never connects, but the join itself succeeded");
        let files: Vec<_> = std::fs::read_dir(&w.nm_dir).unwrap().flatten().collect();
        assert_eq!(files.len(), 1);
        let meta = files[0].metadata().unwrap();
        assert_eq!(meta.permissions().mode() & 0o777, 0o600);
        let text = std::fs::read_to_string(files[0].path()).unwrap();
        assert!(text.contains("key-mgmt=sae\npsk=correct horse\n"));
        let calls = fake.calls.lock().unwrap();
        assert!(calls.iter().all(|c| !c.iter().any(|a| a.contains("correct horse"))), "password on a command line");
        assert!(calls.iter().any(|c| c[..2] == ["connection", "load"]));
        assert!(calls.iter().any(|c| c.starts_with(&["--wait".into(), "45".into(), "connection".into(), "up".into()])
                                     && c.ends_with(&["ifname".into(), "wlp5s0".into()])));
    }

    #[test]
    fn enterprise_networks_take_a_user_name() {
        let fake = Fake::new(&[(DEV, Ok("wlp5s0:wifi:disconnected\n")), (LIST, Ok(SCAN)),
            (&["--wait"], Err("Error: Connection activation failed: The 802.1X supplicant took too long to authenticate."))]);
        let w = wifi(&fake, "eap");
        let login = |user: &str, verify| Some(Login { user: user.into(), verify });
        w.join("Office", "secret", false).unwrap();
        assert_eq!(w.status().state, "unsupported");
        w.join_as("Singleton Mesh", "longenough", false, login("wynn", true)).unwrap();
        assert_eq!(w.status().state, "unsupported");
        assert_eq!(w.join_as("Office", "x", false, login("", true)).unwrap_err().0, "bad-args");
        w.join_as("Office", "secret", false, login("wynn@example.com", true)).unwrap();
        assert_eq!(w.status().state, "bad-password");
        assert!(w.status().message.contains("genuine"));
        assert!(fake.calls.lock().unwrap().iter().all(|c| !c.iter().any(|a| a.contains("secret") || a.contains("wynn"))));
        let k = keyfile("u", "Office", "Enterprise", "secret", false, login("wynn@example.com", true).as_ref());
        assert!(k.contains("key-mgmt=wpa-eap\n") && k.contains("identity=wynn@example.com\npassword=secret\n"));
        assert!(k.contains("system-ca-certs=true\ndomain-suffix-match=example.com\n") && !k.contains("psk="));
        let k = keyfile("u", "Office", "Enterprise", "secret", false, login("CORP\\wynn", false).as_ref());
        assert!(k.contains("identity=CORP\\\\wynn\n") && !k.contains("system-ca") && !k.contains("domain-suffix"));
    }

    #[test]
    fn wrong_password_is_reported_and_not_kept() {
        let fake = Fake::new(&[(DEV, Ok("wlp5s0:wifi:disconnected\n")), (LIST, Ok(SCAN)),
            (&["--wait"], Err("Error: Connection activation failed: Secrets were required, but not provided."))]);
        let w = wifi(&fake, "bad");
        w.join("Singleton Mesh", "wrongpass", false).unwrap();
        let s = w.status();
        assert_eq!((s.state.as_str(), s.ssid.as_str()), ("bad-password", "Singleton Mesh"));
        assert_eq!(s.message, "The password for \u{201c}Singleton Mesh\u{201d} is not correct.");
        assert!(fake.calls.lock().unwrap().iter().any(|c| c[..2] == ["connection", "delete"]));
        // too short for WPA2: refused before anything is written
        w.join("Singleton Mesh", "short", false).unwrap();
        assert_eq!(w.status().state, "bad-password");
        assert_eq!(w.status().message, "A WPA2 password is 8 to 63 characters.");
    }

    #[test]
    fn saved_networks_join_by_name_and_can_be_forgotten() {
        let fake = Fake::new(&[(DEV, Ok("wlp5s0:wifi:connected\n")), (LIST, Ok(SCAN)),
            (&["-t", "-e", "yes", "-f", "UUID,TYPE", "connection", "show"],
             Ok("aaaa-1:802-11-wireless\nbbbb-2:802-3-ethernet\ncccc-3:802-11-wireless\n")),
            (&["-g", "802-11-wireless.ssid", "connection", "show", "uuid", "aaaa-1"], Ok("Singleton Mesh\n")),
            (&["-g", "802-11-wireless.ssid", "connection", "show", "uuid", "cccc-3"], Ok("Old Router\n")),
            (&["-g", "IP4.ADDRESS"], Ok("192.168.86.31/24\n")),
            (&["radio", "wifi"], Ok("enabled\n"))]);
        let w = wifi(&fake, "saved");
        w.join("Singleton Mesh", "", false).unwrap();
        assert!(fake.calls.lock().unwrap().iter().any(|c| c.contains(&"aaaa-1".to_string()) && c.contains(&"up".to_string())));
        assert!(std::fs::read_dir(&w.nm_dir).is_err(), "no new profile for a saved network");
        let s = w.status();
        assert_eq!((s.state.as_str(), s.ssid.as_str(), s.address.as_str(), s.signal), ("connected", "Singleton Mesh", "192.168.86.31", 88));
        let nets = w.scan(false).unwrap();
        assert!(nets.iter().find(|n| n.ssid == "Old Router").unwrap().known);
        assert_eq!(w.forget("Old Router").unwrap(), 1);
        assert!(fake.calls.lock().unwrap().iter().any(|c| *c == ["connection", "delete", "uuid", "cccc-3"]));
    }

    #[test]
    fn a_saved_password_that_was_changed_is_asked_for_and_replaced() {
        let fake = Fake::new(&[(DEV, Ok("wlp5s0:wifi:disconnected\n")), (LIST, Ok(SCAN)),
            (&["-t", "-e", "yes", "-f", "UUID,TYPE", "connection", "show"], Ok("aaaa-1:802-11-wireless\n")),
            (&["-g", "802-11-wireless.ssid", "connection", "show", "uuid", "aaaa-1"], Ok("Singleton Mesh\n")),
            (&["--wait", "45", "connection", "up", "uuid", "aaaa-1"], Err("Error: Secrets were required, but not provided."))]);
        let w = wifi(&fake, "changed");
        w.join("Singleton Mesh", "", false).unwrap();
        let s = w.status();
        assert_eq!(s.state, "bad-password");
        assert!(s.message.contains("Join it again"), "{}", s.message);
        let deleted = || fake.calls.lock().unwrap().iter().any(|c| *c == ["connection", "delete", "uuid", "aaaa-1"]);
        assert!(!deleted(), "the profile stays until there is a new password");
        w.join("Singleton Mesh", "the new one", false).unwrap();
        assert!(deleted());
        assert_eq!(std::fs::read_dir(&w.nm_dir).unwrap().count(), 1);
    }

    #[test]
    fn preferred_order_is_kept_as_priorities() {
        let fake = Fake::new(&[
            (&["-t", "-e", "yes", "-f", "UUID,TYPE", "connection", "show"],
             Ok("u-a:802-11-wireless\nu-b:802-11-wireless\nu-c:802-11-wireless\nu-e:802-3-ethernet\n")),
            (&["-g", "802-11-wireless.ssid", "connection", "show", "uuid", "u-a"], Ok("Home\n")),
            (&["-g", "802-11-wireless.ssid", "connection", "show", "uuid", "u-b"], Ok("Office\n")),
            (&["-g", "802-11-wireless.ssid", "connection", "show", "uuid", "u-c"], Ok("Phone\n")),
            (&["-g", "connection.autoconnect-priority", "connection", "show", "uuid", "u-c"], Ok("5\n"))]);
        let w = wifi(&fake, "prefer");
        // Phone has the highest priority; the rest keep NetworkManager's order
        assert_eq!(w.saved(), ["Phone", "Home", "Office"]);
        w.prefer("Office", 0).unwrap();
        let mods: Vec<Vec<String>> = fake.calls.lock().unwrap().iter()
            .filter(|c| c[..2] == ["connection", "modify"]).cloned().collect();
        let prio = |u: &str| mods.iter().find(|c| c[3] == u).map(|c| c[5].clone());
        // Office 2, Phone 1; Home is already at 0 and is left alone
        assert_eq!((prio("u-b"), prio("u-c"), prio("u-a")), (Some("2".into()), Some("1".into()), None));
        assert_eq!(w.prefer("Nowhere", 0).unwrap_err().0, "not-saved");
    }

    #[test]
    fn captive_portal_from_connectivity() {
        let fake = Fake::new(&[(&["-t", "-f", "CONNECTIVITY", "general"], Ok("full\n"))]);
        let w = wifi(&fake, "portal");
        assert!(!w.portal().0);
        fake.set(&["-t", "-f", "CONNECTIVITY", "general"], Ok("portal\n"));
        let (p, url) = w.portal();
        assert!(p && url.starts_with("http://"));
    }

    #[test]
    fn no_card_off_and_unsupported() {
        let fake = Fake::new(&[(DEV, Ok("enp4s0:ethernet:connected\nlo:loopback:unmanaged\n"))]);
        let w = wifi(&fake, "none");
        assert_eq!(w.status().state, "no-device");
        assert_eq!(w.scan(false).unwrap_err().0, "no-device");
        fake.set(DEV, Ok("wlan0:wifi:unavailable\n"));
        fake.set(&["radio", "wifi"], Ok("disabled\n"));
        assert_eq!(w.status().state, "off");
        fake.set(DEV, Ok("wlan0:wifi:disconnected\n"));
        fake.set(LIST, Ok(SCAN));
        w.join("Office", "pw-for-office", false).unwrap();
        assert_eq!(w.status().state, "unsupported");
        w.join("Not Here", "whatever1", false).unwrap();
        assert_eq!(w.status().state, "not-found");
    }
}
