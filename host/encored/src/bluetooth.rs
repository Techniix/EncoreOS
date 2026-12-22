// SPDX-License-Identifier: GPL-2.0-or-later
//! Bluetooth for Mac OS 9 (the Bluetooth control panel, os/bluetooth):
//! what is nearby, pairing, connecting and forgetting, through BlueZ's
//! `bluetoothctl` (or `$ENCORED_BLUETOOTHCTL`).
//!
//! One-shot commands read the state (`show`, `devices`, `info`). They run
//! on a thread that keeps a cached list fresh while someone is looking, so
//! a Bridge call never waits for a dozen of them. Searching is a child of
//! its own (`scan on` lasts as long as its process), and so is pairing: an
//! interactive bluetoothctl acts as BlueZ's agent, whose questions become
//! states the panel shows ("type 123456 on the keyboard", "does the phone
//! show 123456?").

use crate::within::Within;
use std::io::{Read, Write};
use std::process::{Child, Command, Stdio};
use std::sync::mpsc::{Receiver, RecvTimeoutError, Sender, channel};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

const REFRESH: Duration = Duration::from_secs(2);
const PAIR_LIMIT: Duration = Duration::from_secs(60);

fn program() -> String {
    std::env::var("ENCORED_BLUETOOTHCTL").unwrap_or_else(|_| "bluetoothctl".into())
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Device {
    pub address: String,
    pub name: String,
    /// "Keyboard", "Mouse", "Game Controller", ... or empty
    pub kind: String,
    pub paired: bool,
    pub connected: bool,
    pub battery: Option<u8>,
    pub signal: i32,
}

impl Device {
    /// ADDRESS TAB NAME TAB KIND TAB paired TAB connected TAB battery (-1: unknown)
    fn line(&self) -> String {
        format!("{}\t{}\t{}\t{}\t{}\t{}", self.address, self.name.replace('\t', " "), self.kind,
                u8::from(self.paired), u8::from(self.connected), self.battery.map_or(-1, i32::from))
    }
}

/// What a pairing or connection is doing: idle, pairing, type-code (code
/// to type on the device), confirm-code (does the device show it?),
/// connecting, done, failed (with a message).
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Job {
    pub state: String,
    pub address: String,
    pub code: String,
    pub message: String,
}

#[derive(Default)]
struct Inner {
    /// no-device, off, on
    state: String,
    devices: Vec<Device>,
    read_at: Option<Instant>,
    reading: bool,
    scan: Option<Child>,
    job: Job,
    answer: Option<Sender<bool>>,
}

pub struct Bluetooth {
    inner: Arc<Mutex<Inner>>,
}

type Error = (String, String);

fn run(args: &[&str]) -> Result<String, String> {
    let out = Command::new(program()).args(args).env("LC_ALL", "C").stdin(Stdio::null()).output_within(30)
        .map_err(|e| format!("bluetoothctl: {e}"))?;
    let text = plain(&String::from_utf8_lossy(&out.stdout));
    if out.status.success() { Ok(text) } else { Err(text.trim().to_string()) }
}

/// Text without terminal colours, prompts' control characters and returns.
fn plain(s: &str) -> String {
    let mut out = String::new();
    let mut c = s.chars();
    while let Some(ch) = c.next() {
        match ch {
            '\x1b' => {
                if c.next() == Some('[') {
                    for x in c.by_ref() {
                        if x.is_ascii_alphabetic() { break; }
                    }
                }
            }
            '\r' | '\x01' | '\x02' => {}
            _ => out.push(ch),
        }
    }
    out
}

pub fn valid_address(a: &str) -> bool {
    a.len() == 17 && a.bytes().enumerate().all(|(i, b)| if i % 3 == 2 { b == b':' } else { b.is_ascii_hexdigit() })
}

fn kind(icon: &str) -> &'static str {
    match icon {
        "input-keyboard" => "Keyboard",
        "input-mouse" => "Mouse",
        "input-tablet" => "Tablet",
        "input-gaming" => "Game Controller",
        "audio-headset" | "audio-headphones" => "Headphones",
        i if i.starts_with("audio") || i == "multimedia-player" => "Sound",
        "phone" => "Phone",
        "computer" => "Computer",
        "printer" => "Printer",
        "camera-photo" | "camera-video" => "Camera",
        _ => "",
    }
}

/// `info ADDRESS`, as fields.
fn parse_info(address: &str, text: &str) -> Device {
    let mut d = Device { address: address.to_string(), signal: -200, ..Default::default() };
    for l in text.lines() {
        let Some((k, v)) = l.trim().split_once(": ") else { continue };
        // numbers come as "0x55 (85)"
        let number = || v.rsplit_once('(').and_then(|(_, n)| n.trim_end_matches(')').parse::<i32>().ok())
            .or_else(|| v.parse().ok());
        match k {
            "Alias" => d.name = v.to_string(),
            "Name" if d.name.is_empty() => d.name = v.to_string(),
            "Icon" => d.kind = kind(v).to_string(),
            "Paired" => d.paired = v == "yes",
            "Connected" => d.connected = v == "yes",
            "RSSI" => d.signal = number().unwrap_or(-200),
            "Battery Percentage" => d.battery = number().and_then(|n| u8::try_from(n).ok()).filter(|n| *n <= 100),
            _ => {}
        }
    }
    d
}

/// Reads the adapter and every device BlueZ knows. Devices that have not
/// told their name (it is their address then) are left out unless paired.
/// Whether the PC has an adapter: without one bluetoothd does not run, and
/// bluetoothctl would wait for it for ever.
fn adapter() -> bool {
    std::env::var_os("ENCORED_BLUETOOTHCTL").is_some() ||
        std::fs::read_dir("/sys/class/bluetooth").is_ok_and(|mut d| d.next().is_some())
}

fn read_all() -> (String, Vec<Device>) {
    if !adapter() {
        return ("no-device".into(), vec![]);
    }
    let state = match run(&["show"]) {
        Ok(t) if t.lines().any(|l| l.trim() == "Powered: yes") => "on",
        Ok(t) if t.contains("Powered:") => "off",
        _ => "no-device",
    };
    if state != "on" {
        return (state.into(), vec![]);
    }
    let mut v: Vec<Device> = run(&["devices"]).unwrap_or_default().lines()
        .filter_map(|l| l.trim().strip_prefix("Device ")?.split(' ').next().map(str::to_string))
        .filter(|a| valid_address(a))
        .filter_map(|a| run(&["info", &a]).ok().map(|t| parse_info(&a, &t)))
        .filter(|d| d.paired || (!d.name.is_empty() && d.name.replace('-', ":") != d.address))
        .collect();
    v.sort_by_key(|d| (!d.connected, !d.paired, d.kind.is_empty(), -d.signal, d.name.to_lowercase()));
    (state.into(), v)
}

fn failure(text: &str) -> String {
    let has = |s: &str| text.contains(s);
    if has("AuthenticationFailed") || has("AuthenticationRejected") {
        "The code was not accepted. Try again."
    } else if has("AuthenticationTimeout") || has("AuthenticationCanceled") {
        "The device stopped answering. Make sure it is still ready to pair, then try again."
    } else if has("ConnectionAttemptFailed") || has("PageTimeout") || has("page-timeout") || has("not available") {
        "The device is not in range or not ready. Turn it on, or hold its pairing button until its light blinks, then try again."
    } else if has("AlreadyExists") {
        "The device is already paired."
    } else {
        "The device could not be paired."
    }.to_string()
}

/// Digits after `label` in the newest output.
fn digits_after(text: &str, label: &str) -> Option<String> {
    let rest = &text[text.rfind(label)? + label.len()..];
    let d: String = rest.trim_start().chars().take_while(char::is_ascii_digit).collect();
    (!d.is_empty()).then_some(d)
}

/// Pairs, then trusts (so the device may connect by itself later) and
/// connects. `set` publishes each state; `answers` has the person's yes or
/// no to a code.
fn pair(address: &str, set: &dyn Fn(&str, &str, &str), answers: &Receiver<bool>) -> Result<(), String> {
    let mut child = Command::new(program()).args(["--agent", "KeyboardDisplay"]).env("LC_ALL", "C")
        .stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null()).spawn()
        .map_err(|_| "Bluetooth is not running.".to_string())?;
    let (mut stdin, mut stdout) = (child.stdin.take().unwrap(), child.stdout.take().unwrap());
    let (tx, rx) = channel::<String>();
    std::thread::spawn(move || {
        let mut b = [0u8; 1024];
        while let Ok(n) = stdout.read(&mut b) {
            if n == 0 || tx.send(String::from_utf8_lossy(&b[..n]).into_owned()).is_err() { break; }
        }
    });
    let mut say = |s: &str| stdin.write_all(format!("{s}\n").as_bytes()).map_err(|_| "Bluetooth stopped.".to_string());
    let deadline = Instant::now() + PAIR_LIMIT;
    let mut text = String::new();
    let mut paired = false;
    let mut waiting = false;            // for the person's answer
    let result = (|| {
        say(&format!("pair {address}"))?;
        loop {
            if waiting && let Ok(yes) = answers.try_recv() {
                waiting = false;
                say(if yes { "yes" } else { "no" })?;
                if !yes { return Err(String::new()); }
                set("pairing", "", "");
            }
            match rx.recv_timeout(Duration::from_millis(200)) {
                Ok(t) => text.push_str(&plain(&t)),
                Err(RecvTimeoutError::Timeout) if Instant::now() < deadline => continue,
                Err(_) if paired => return Ok(()),      // paired, and it will connect by itself
                Err(_) => return Err("The device did not answer in time. Make sure it is ready to pair, then try again.".into()),
            }
            // each question once: the text is used up when it was understood
            if text.contains("(yes/no)") {
                if let Some(c) = digits_after(&text, "Confirm passkey") {
                    set("confirm-code", &c, "");
                    waiting = true;
                } else {
                    say("yes")?;                        // "Authorize service", "Accept pairing"
                }
                text.clear();
            } else if text.contains("Enter PIN code:") {
                say("0000")?;                           // what old devices without a keypad expect
                text.clear();
            } else if text.contains("Enter passkey") {
                return Err("This device needs a code that only it can show, which is not supported yet.".into());
            } else if text.contains("Failed to pair") && !text.contains("AlreadyExists") {
                return Err(failure(&text));
            } else if text.contains("Pairing successful") || text.contains("AlreadyExists") {
                paired = true;
                set("connecting", "", "");
                say(&format!("trust {address}"))?;
                say(&format!("connect {address}"))?;
                text.clear();
            } else if paired && (text.contains("Connection successful") || text.contains("Failed to connect")) {
                return Ok(());
            } else if let Some(c) = digits_after(&text, "Passkey:").or_else(|| digits_after(&text, "PIN code:")) {
                // it comes again for every key typed on the device
                if c.len() >= 4 { set("type-code", &c, ""); text.clear(); }
            }
        }
    })();
    let _ = say("quit");
    std::thread::sleep(Duration::from_millis(100));
    let _ = child.kill();
    let _ = child.wait();
    result
}

impl Bluetooth {
    pub fn new() -> Bluetooth {
        Bluetooth { inner: Arc::new(Mutex::new(Inner::default())) }
    }

    /// Brings the cached list up to date in the background; waits only the
    /// first time.
    fn refresh(&self) {
        let first = {
            let mut g = self.inner.lock().unwrap();
            if g.reading || g.read_at.is_some_and(|t| t.elapsed() < REFRESH) {
                return;
            }
            g.reading = true;
            g.read_at.is_none()
        };
        let inner = Arc::clone(&self.inner);
        let t = std::thread::spawn(move || {
            let (state, devices) = read_all();
            let mut g = inner.lock().unwrap();
            (g.state, g.devices, g.reading, g.read_at) = (state, devices, false, Some(Instant::now()));
        });
        if first {
            let _ = t.join();
        }
    }

    fn stale(&self) {
        let mut g = self.inner.lock().unwrap();
        if let Some(t) = g.read_at { g.read_at = t.checked_sub(REFRESH).or(Some(t)); }
    }

    /// The adapter's state, whether it is searching, and the running job.
    pub fn status(&self) -> (String, bool, Job) {
        self.refresh();
        let mut g = self.inner.lock().unwrap();
        if g.scan.as_mut().is_some_and(|c| !matches!(c.try_wait(), Ok(None))) {
            g.scan = None;
        }
        (g.state.clone(), g.scan.is_some(), g.job.clone())
    }

    pub fn devices(&self) -> Vec<String> {
        self.refresh();
        self.inner.lock().unwrap().devices.iter().map(Device::line).collect()
    }

    /// Searches for a minute; asked again, for another minute.
    pub fn scan(&self, on: bool) -> Result<(), Error> {
        let mut g = self.inner.lock().unwrap();
        if let Some(mut c) = g.scan.take() {
            let _ = c.kill();
            let _ = c.wait();
        }
        if on {
            g.scan = Some(Command::new(program()).args(["--timeout", "60", "scan", "on"])
                .stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null()).spawn()
                .map_err(|_| ("failed".to_string(), "Bluetooth is not running.".to_string()))?);
        }
        Ok(())
    }

    pub fn power(&self, on: bool) -> Result<(), Error> {
        if !on { let _ = self.scan(false); }
        let r = run(&["power", if on { "on" } else { "off" }]).map(|_| ())
            .map_err(|_| ("failed".into(), format!("Bluetooth could not be turned {}.", if on { "on" } else { "off" })));
        self.stale();
        r
    }

    /// Runs a pairing or connection on a thread; one at a time.
    fn start(&self, address: &str, first: &str,
             work: impl FnOnce(&str, &dyn Fn(&str, &str, &str), &Receiver<bool>) -> Result<(), String> + Send + 'static)
             -> Result<(), Error> {
        if !valid_address(address) {
            return Err(("bad-args".into(), "not a Bluetooth address".into()));
        }
        let (tx, rx) = channel();
        {
            let mut g = self.inner.lock().unwrap();
            if !matches!(g.job.state.as_str(), "" | "idle" | "done" | "failed") {
                return Err(("busy".into(), "Another device is being connected.".into()));
            }
            g.job = Job { state: first.into(), address: address.into(), ..Default::default() };
            g.answer = Some(tx);
        }
        let (inner, address) = (Arc::clone(&self.inner), address.to_string());
        std::thread::spawn(move || {
            let set = |state: &str, code: &str, message: &str| {
                let mut g = inner.lock().unwrap();
                (g.job.state, g.job.code, g.job.message) = (state.into(), code.into(), message.into());
            };
            match work(&address, &set, &rx) {
                Ok(()) => set("done", "", ""),
                Err(m) if m.is_empty() => set("idle", "", ""),       // the person said no
                Err(m) => set("failed", "", &m),
            }
            let mut g = inner.lock().unwrap();
            g.answer = None;
            if let Some(t) = g.read_at { g.read_at = t.checked_sub(REFRESH).or(Some(t)); }
        });
        Ok(())
    }

    pub fn pair(&self, address: &str) -> Result<(), Error> {
        self.start(address, "pairing", pair)
    }

    /// Yes or no to "does the device show this code?".
    pub fn answer(&self, yes: bool) -> Result<(), Error> {
        match &self.inner.lock().unwrap().answer {
            Some(tx) if tx.send(yes).is_ok() => Ok(()),
            _ => Err(("not-asked".into(), "Nothing is waiting for an answer.".into())),
        }
    }

    pub fn connect(&self, address: &str, on: bool) -> Result<(), Error> {
        self.start(address, "connecting", move |a, _, _| {
            run(&["--timeout", "20", if on { "connect" } else { "disconnect" }, a]).map(|_| ()).map_err(|t| {
                if on { failure(&format!("{t} not available")) } else { "The device could not be disconnected.".into() }
            })
        })
    }

    pub fn forget(&self, address: &str) -> Result<(), Error> {
        if !valid_address(address) {
            return Err(("bad-args".into(), "not a Bluetooth address".into()));
        }
        let r = run(&["remove", address]).map(|_| ())
            .map_err(|_| ("failed".into(), "The device could not be removed.".into()));
        self.stale();
        r
    }
}

#[cfg(test)]
pub mod tests {
    use super::*;

    // `bluetoothctl info` as BlueZ 5.7x prints it, colours included
    const INFO: &str = "Device DC:2C:26:01:02:03 (public)\n\tName: Keychron K2\n\tAlias: My Keyboard\n\tClass: 0x00002540 (9536)\n\tIcon: input-keyboard\n\tPaired: yes\n\tBonded: yes\n\tTrusted: yes\n\tConnected: yes\n\tRSSI: 0xffffffc4 (-60)\n\tBattery Percentage: 0x55 (85)\n";

    #[test]
    fn info_becomes_a_line() {
        let d = parse_info("DC:2C:26:01:02:03", INFO);
        assert_eq!(d.line(), "DC:2C:26:01:02:03\tMy Keyboard\tKeyboard\t1\t1\t85");
        assert_eq!(d.signal, -60);
        let d = parse_info("00:11:22:33:44:55", "\tAlias: Pad\n\tIcon: input-gaming\n\tPaired: no\n");
        assert_eq!(d.line(), "00:11:22:33:44:55\tPad\tGame Controller\t0\t0\t-1");
    }

    #[test]
    fn text_and_addresses() {
        assert_eq!(plain("\x1b[0;94m[bluetooth]\x1b[0m# hi\r\n"), "[bluetooth]# hi\n");
        assert_eq!(digits_after("[agent] Passkey: 012345", "Passkey:").as_deref(), Some("012345"));
        assert_eq!(digits_after("nothing", "Passkey:"), None);
        assert!(valid_address("DC:2C:26:01:02:03"));
        for bad in ["", "DC:2C:26:01:02", "DC-2C-26-01-02-03", "DC:2C:26:01:02:0;", "--help-me-please-"] {
            assert!(!valid_address(bad), "{bad}");
        }
    }

    /// The whole service against tests/fake-bluetoothctl.sh. One test, as
    /// the program's name and the stand-in's memory are process-wide.
    #[test]
    fn pairs_connects_and_forgets() {
        let dir = std::env::temp_dir().join(format!("encored-bt-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        // SAFETY: no other test reads or writes these two variables
        unsafe {
            std::env::set_var("ENCORED_BLUETOOTHCTL", concat!(env!("CARGO_MANIFEST_DIR"), "/tests/fake-bluetoothctl.sh"));
            std::env::set_var("FAKE_BT", &dir);
        }
        let b = Bluetooth::new();
        let wait = |want: &str| {
            for _ in 0..100 {
                let j = b.status().2;
                if j.state == want { return j; }
                std::thread::sleep(Duration::from_millis(50));
            }
            panic!("no {want}: {:?}", b.status().2);
        };
        assert_eq!(b.status().0, "off");
        b.power(true).unwrap();
        std::thread::sleep(Duration::from_millis(100));
        for _ in 0..40 {
            if b.status().0 == "on" && b.devices().len() == 4 { break; }
            std::thread::sleep(Duration::from_millis(100));
        }
        let l = b.devices();
        assert_eq!(l[0], "AA:00:00:00:00:01\tOld Mouse\tMouse\t1\t0\t-1", "paired first: {l:?}");
        assert!(!l.iter().any(|x| x.starts_with("AA:00:00:00:00:09")), "devices without a name are left out");

        // a keyboard: a code to type on it
        b.pair("AA:00:00:00:00:02").unwrap();
        assert_eq!(wait("type-code").code, "123456");
        assert_eq!(b.pair("AA:00:00:00:00:03").unwrap_err().0, "busy");
        wait("done");
        // a phone: the same code on both; saying no is not an error
        b.pair("AA:00:00:00:00:03").unwrap();
        assert_eq!(wait("confirm-code").code, "654321");
        b.answer(false).unwrap();
        wait("idle");
        b.pair("AA:00:00:00:00:03").unwrap();
        wait("confirm-code");
        b.answer(true).unwrap();
        wait("done");
        // a pad that is not ready
        b.pair("AA:00:00:00:00:04").unwrap();
        assert!(wait("failed").message.contains("pairing button"));
        assert!(b.answer(true).is_err());

        b.connect("AA:00:00:00:00:01", true).unwrap();
        wait("done");
        b.forget("AA:00:00:00:00:01").unwrap();
        assert!(b.pair("rm -rf").is_err() && b.forget("-x").is_err());
        let calls = std::fs::read_to_string(dir.join("calls")).unwrap();
        for want in ["trust AA:00:00:00:00:02", "connect AA:00:00:00:00:02", "remove AA:00:00:00:00:01"] {
            assert!(calls.contains(want), "{want} in {calls}");
        }
        b.scan(true).unwrap();
        assert!(b.status().1);
        b.scan(false).unwrap();
        assert!(!b.status().1);
    }
}
