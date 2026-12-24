// SPDX-License-Identifier: GPL-2.0-or-later
//! Real hardware for Mac OS 9 (the Real Hardware control panel): serial
//! ports of the PC as the Mac's modem and printer port, USB devices that
//! Mac OS 9 has drivers for, given to it whole, and CD and DVD drives and
//! other SCSI devices (scanners, tapes, optical disks), which it sees as
//! USB drives that take every command, those for burning a disc, too.
//!
//! Nothing is given to Mac OS unless the person chose it, but for CD and
//! DVD drives: a disc put into a Mac appears on its desktop, and nothing
//! else in EncoreOS reads it. What was chosen
//! is kept in real-hardware.conf ("KEY\tUSE\tNAME" lines) and follows the
//! device: it goes to Mac OS when it is plugged in and back to the PC when
//! the choice is taken back or Mac OS stops. macrt is told over a QMP
//! socket of its own (`-qmp unix:/run/encoreos/hardware-qmp.sock` and the
//! character devices "modem" and "printer" in the session's command).
//!
//! Never offered: hubs, keyboards and mice, disks and card readers (their
//! volumes are in Mac OS already), Bluetooth and network adapters, and
//! what is built into the PC: without them the PC could not be used.

use std::collections::BTreeMap;
use std::io::{BufRead, BufReader, Write};
use std::os::unix::fs::MetadataExt;
use std::os::unix::net::UnixStream;
use std::path::{Path, PathBuf};
use std::sync::Mutex;
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::Duration;

const PORTS: [&str; 2] = ["modem", "printer"];

fn read(p: impl AsRef<Path>) -> String {
    std::fs::read_to_string(p).map(|s| s.trim().to_string()).unwrap_or_default()
}

/// Text for one field of a line.
fn field(s: &str) -> String {
    s.split_whitespace().collect::<Vec<_>>().join(" ").chars().filter(|c| !c.is_control()).take(80).collect()
}

#[derive(Clone, Debug, PartialEq)]
pub enum Place {
    /// a character device, with its inode: plugged in again it is another
    Serial(PathBuf, u64),
    /// bus and address
    Usb(u32, u32),
    /// the SCSI generic device, with its inode
    Scsi(PathBuf, u64),
}

#[derive(Clone, Debug)]
pub struct Device {
    pub key: String,
    pub name: String,
    /// "serial", "disc", "scsi", or what a USB device is: "sound", "printer",
    /// "camera", "other"
    pub kind: &'static str,
    pub place: Place,
}

/// Manufacturer and product of the USB device above a sysfs directory.
fn usb_name(dir: &Path) -> Option<String> {
    let real = std::fs::canonicalize(dir).ok()?;
    let d = real.ancestors().find(|a| a.join("idVendor").exists())?;
    let (maker, product) = (read(d.join("manufacturer")), read(d.join("product")));
    let name = if product.to_lowercase().starts_with(&maker.to_lowercase()) { product } else { format!("{maker} {product}") };
    let name = field(&name);
    Some(if name.is_empty() { format!("USB device {}:{}", read(d.join("idVendor")), read(d.join("idProduct"))) } else { name })
}

/// Serial adapters (by udev's stable names) and the PC's own ports.
fn serial(dev: &Path, sysfs: &Path) -> Vec<Device> {
    let mut out = Vec::new();
    let mut add = |id: String, path: PathBuf, name: String| {
        if let Ok(m) = std::fs::metadata(&path) {
            out.push(Device { key: format!("serial:{id}"), name, kind: "serial", place: Place::Serial(path, m.ino()) });
        }
    };
    let mut ids: Vec<_> = std::fs::read_dir(dev.join("serial/by-id")).into_iter().flatten().flatten().map(|e| e.path()).collect();
    ids.sort();
    for p in ids {
        let id = p.file_name().unwrap_or_default().to_string_lossy().to_string();
        let tty = std::fs::canonicalize(&p).unwrap_or_default();
        let tty = tty.file_name().unwrap_or_default().to_string_lossy().to_string();
        let name = usb_name(&sysfs.join("class/tty").join(tty).join("device")).unwrap_or_else(|| field(&id.replace('_', " ")));
        if !id.contains(char::is_whitespace) {
            add(id, p, name);
        }
    }
    for n in 0..4 {
        let tty = format!("ttyS{n}");
        // type 0: the kernel has a name for it, but no chip is there
        if !matches!(read(sysfs.join("class/tty").join(&tty).join("type")).as_str(), "" | "0") {
            add(tty.clone(), dev.join(&tty), format!("Serial port {} of this PC", n + 1));
        }
    }
    out
}

/// USB devices that may be given away (see the top of the file).
fn usb(sysfs: &Path) -> Vec<Device> {
    let mut dirs: Vec<_> = std::fs::read_dir(sysfs.join("bus/usb/devices")).into_iter().flatten().flatten()
        .map(|e| e.path()).filter(|p| p.join("idVendor").exists()).collect();
    dirs.sort();
    let mut out: Vec<Device> = Vec::new();
    for d in dirs {
        if matches!(read(d.join("bDeviceClass")).as_str(), "09" | "e0") || read(d.join("removable")) == "fixed" {
            continue;
        }
        let (mut kind, mut offer, mut any) = ("other", true, false);
        for i in std::fs::read_dir(&d).into_iter().flatten().flatten().map(|e| e.path()) {
            let class = read(i.join("bInterfaceClass"));
            if class.is_empty() {
                continue;
            }
            any = true;
            let taken = |what: &str| i.join(what).exists();
            match class.as_str() {
                "08" | "09" | "e0" => offer = false,
                // a keyboard or mouse; game pads and dongles say 00
                "03" if read(i.join("bInterfaceProtocol")) != "00" => offer = false,
                "01" => kind = "sound",
                "07" => kind = "printer",
                "06" | "0e" => kind = "camera",
                _ => {}
            }
            let tty = taken("tty") || std::fs::read_dir(&i).into_iter().flatten().flatten()
                .any(|e| e.file_name().to_string_lossy().starts_with("ttyUSB"));
            if taken("net") || taken("bluetooth") || taken("ieee80211") || tty {
                offer = false;
            }
        }
        let (Ok(bus), Ok(addr)) = (read(d.join("busnum")).parse(), read(d.join("devnum")).parse()) else { continue };
        if !offer || !any {
            continue;
        }
        let serial: String = read(d.join("serial")).chars().filter(|c| c.is_ascii_alphanumeric()).take(40).collect();
        let key = format!("usb:{}:{}:{}", read(d.join("idVendor")), read(d.join("idProduct")), serial);
        if out.iter().any(|x| x.key == key) {
            continue;       // two alike without serial numbers: the first
        }
        let name = usb_name(&d).unwrap_or_default();
        out.push(Device { key, name, kind, place: Place::Usb(bus, addr) });
    }
    out
}

/// CD and DVD drives and other SCSI devices but disks. A drive whose disc
/// the PC has mounted (EncoreOS may run from it) is left out.
fn scsi(dev: &Path, sysfs: &Path, mounts: &str) -> Vec<Device> {
    let mut names: Vec<String> = std::fs::read_dir(sysfs.join("class/scsi_generic")).into_iter().flatten().flatten()
        .map(|e| e.file_name().to_string_lossy().to_string()).collect();
    names.sort_by_key(|n| n.trim_start_matches("sg").parse::<u32>().unwrap_or(u32::MAX));
    let mut out: Vec<Device> = Vec::new();
    for sg in names {
        let d = sysfs.join("class/scsi_generic").join(&sg).join("device");
        let kind = match read(d.join("type")).as_str() {
            "4" | "5" => "disc",
            "1" | "2" | "3" | "6" | "7" | "8" => "scsi",
            _ => continue,
        };
        let blocks = std::fs::read_dir(d.join("block")).into_iter().flatten().flatten();
        if blocks.map(|b| format!("/dev/{} ", b.file_name().to_string_lossy())).any(|b| mounts.lines().any(|l| l.starts_with(&b))) {
            continue;
        }
        let path = dev.join(&sg);
        let Ok(m) = std::fs::metadata(&path) else { continue };
        let name = field(&format!("{} {}", read(d.join("vendor")), read(d.join("model"))));
        let id: String = name.chars().map(|c| if c.is_ascii_alphanumeric() { c } else { '_' }).collect();
        let same = out.iter().filter(|x| x.name == name).count();
        let key = format!("scsi:{id}{}", if same > 0 { format!("#{}", same + 1) } else { String::new() });
        let name = if name.is_empty() { "SCSI device".into() } else { name };
        out.push(Device { key, name, kind, place: Place::Scsi(path, m.ino()) });
    }
    out
}

fn dev_dir() -> PathBuf {
    std::env::var_os("ENCORED_DEV").map(PathBuf::from).unwrap_or_else(|| "/dev".into())
}

pub fn plugged(sysfs: &Path) -> Vec<Device> {
    let mut v = serial(&dev_dir(), sysfs);
    v.extend(scsi(&dev_dir(), sysfs, &read("/proc/mounts")));
    v.extend(usb(sysfs));
    v
}

/* --- what was chosen --- */

#[derive(Clone, Debug, PartialEq)]
struct Choice {
    usage: String,
    name: String,
}

fn conf(state: &Path) -> PathBuf {
    state.join("real-hardware.conf")
}

fn choices(state: &Path) -> BTreeMap<String, Choice> {
    std::fs::read_to_string(conf(state)).unwrap_or_default().lines().filter_map(|l| {
        let mut f = l.split('\t');
        let (key, usage, name) = (f.next()?, f.next()?, f.next().unwrap_or(""));
        valid(key, usage).then(|| (key.to_string(), Choice { usage: usage.into(), name: field(name) }))
    }).collect()
}

fn valid(key: &str, usage: &str) -> bool {
    match key.split_once(':') {
        Some(("serial", id)) => !id.is_empty() && PORTS.contains(&usage),
        Some(("usb", id)) => !id.is_empty() && usage == "mac",
        // "none" is kept: the person took a drive back
        Some(("scsi", id)) => !id.is_empty() && matches!(usage, "mac" | "none"),
        _ => false,
    }
}

/// How a device is used: as chosen, a disc drive by Mac OS otherwise.
fn usage<'a>(all: &'a BTreeMap<String, Choice>, d: &Device) -> &'a str {
    all.get(&d.key).map(|c| c.usage.as_str()).unwrap_or(if d.kind == "disc" { "mac" } else { "none" })
}

type Error = (String, String);

/// Give a device to Mac OS ("modem", "printer", "mac") or take it back
/// ("none"). A port has one device: the one it had goes back.
pub fn choose(state: &Path, sysfs: &Path, run: &Path, key: &str, usage: &str) -> Result<(), Error> {
    let mut all = choices(state);
    if usage == "none" && !key.starts_with("scsi:") {
        all.remove(key);
    } else {
        if !valid(key, usage) {
            return Err(("bad-args".into(), "This device cannot be used that way.".into()));
        }
        let name = plugged(sysfs).into_iter().find(|d| d.key == key).map(|d| d.name)
            .or_else(|| all.get(key).map(|c| c.name.clone()))
            .ok_or(("not-found".to_string(), "This device is not plugged in any more.".to_string()))?;
        if PORTS.contains(&usage) {
            all.retain(|_, c| c.usage != usage);
        }
        all.insert(key.into(), Choice { usage: usage.into(), name });
    }
    let text: String = all.iter().map(|(k, c)| format!("{k}\t{}\t{}\n", c.usage, c.name)).collect();
    let tmp = state.join("real-hardware.conf.new");
    std::fs::create_dir_all(state).and_then(|_| std::fs::write(&tmp, text)).and_then(|_| std::fs::rename(&tmp, conf(state)))
        .map_err(|e| ("save-failed".to_string(), e.to_string()))?;
    apply(state, sysfs, run);
    Ok(())
}

/// "KEY TAB name TAB kind TAB use TAB state" lines, plugged in ones first.
/// State: "" (the PC has it), "on" (Mac OS has it), "waiting" (for Mac OS
/// to take it), "absent", or why it did not work.
pub fn list(state: &Path, sysfs: &Path) -> Vec<String> {
    let all = choices(state);
    let now = NOW.lock().unwrap_or_else(|e| e.into_inner());
    let here = plugged(sysfs);
    let mut out: Vec<String> = here.iter().map(|d| {
        let usage = usage(&all, d);
        let state = match (usage, now.given.get(&d.key)) {
            ("none", _) => "",
            (_, Some(g)) if g.why.is_empty() => "on",
            (_, Some(g)) => &g.why,
            (_, None) => "waiting",
        };
        format!("{}\t{}\t{}\t{usage}\t{state}", d.key, d.name, d.kind)
    }).collect();
    out.extend(all.iter().filter(|(k, c)| c.usage != "none" && !here.iter().any(|d| d.key == **k)).map(|(k, c)| {
        format!("{k}\t{}\t{}\t{}\tabsent", c.name, match k.split(':').next() { Some("serial") => "serial", Some("scsi") => "scsi", _ => "other" }, c.usage)
    }));
    out
}

/* --- telling macrt --- */

struct Given {
    usage: String,
    place: Place,
    /// empty: it worked
    why: String,
}

struct Now {
    /// the running macrt: its socket's inode and time
    macrt: (u64, i64),
    /// Mac OS had asked encored this much when that one was first seen
    calls: u64,
    given: BTreeMap<String, Given>,
}

static NOW: Mutex<Now> = Mutex::new(Now { macrt: (0, 0), calls: 0, given: BTreeMap::new() });
static CALLS: AtomicU64 = AtomicU64::new(0);

/// Mac OS called: it is up. Before that the firmware writes its log to the
/// modem port, which must not go to a real modem.
pub fn mac_called() {
    CALLS.fetch_add(1, Ordering::Relaxed);
}

fn quote(s: &str) -> String {
    let mut o = String::from("\"");
    for c in s.chars() {
        match c {
            '"' | '\\' => { o.push('\\'); o.push(c) }
            c if (c as u32) < 32 => o.push_str(&format!("\\u{:04x}", c as u32)),
            c => o.push(c),
        }
    }
    o.push('"');
    o
}

/// QMP commands, one after the other; the first error's description.
fn qmp(sock: &Path, commands: &[String]) -> Result<(), String> {
    let io = |e: std::io::Error| e.to_string();
    let mut s = UnixStream::connect(sock).map_err(io)?;
    s.set_read_timeout(Some(Duration::from_secs(3))).map_err(io)?;
    s.set_write_timeout(Some(Duration::from_secs(3))).map_err(io)?;
    let mut r = BufReader::new(s.try_clone().map_err(io)?);
    let mut line = String::new();
    r.read_line(&mut line).map_err(io)?;                  // the greeting
    for c in std::iter::once("{\"execute\":\"qmp_capabilities\"}").chain(commands.iter().map(String::as_str)) {
        s.write_all(c.as_bytes()).and_then(|_| s.write_all(b"\n")).map_err(io)?;
        loop {
            line.clear();
            if r.read_line(&mut line).map_err(io)? == 0 {
                return Err("Mac OS has stopped.".into());
            }
            if line.starts_with("{\"return\"") {
                break;
            }
            if line.contains("\"error\"") {
                let d = line.split("\"desc\": \"").nth(1).unwrap_or("").split("\"}").next().unwrap_or("");
                return Err(field(&d.replace("\\\"", "'").replace("\\\\", "\\")));
            }
        }
    }
    Ok(())
}

fn device_id(key: &str) -> String {
    let id: String = key.chars().map(|c| if c.is_ascii_alphanumeric() { c } else { '-' }).collect();
    format!("hw-{id}")
}

fn execute(command: &str, arguments: &str) -> String {
    format!("{{\"execute\":\"{command}\",\"arguments\":{{{arguments}}}}}")
}

fn give(sock: &Path, key: &str, usage: &str, place: &Place) -> Result<(), String> {
    let id = device_id(key);
    match place {
        Place::Serial(path, _) => qmp(sock, &[execute("chardev-change", &format!(
            "\"id\":\"{usage}\",\"backend\":{{\"type\":\"serial\",\"data\":{{\"device\":{}}}}}", quote(&path.to_string_lossy())))]),
        Place::Usb(bus, addr) => qmp(sock, &[execute("device_add", &format!(
            "\"driver\":\"usb-host\",\"id\":\"{id}\",\"hostbus\":{bus},\"hostaddr\":{addr}"))]),
        Place::Scsi(path, _) => qmp(sock, &[
            execute("blockdev-add", &format!("\"driver\":\"host_device\",\"node-name\":\"{}\",\"filename\":{}",
                node(&id), quote(&path.to_string_lossy()))),
            execute("device_add", &format!("\"driver\":\"usb-bot\",\"id\":\"{id}\"")),
            execute("device_add", &format!("\"driver\":\"scsi-generic\",\"bus\":\"{id}.0\",\"drive\":\"{}\",\"scsi-id\":0,\"lun\":0",
                node(&id))),
            execute("qom-set", &format!("\"path\":\"/machine/peripheral/{id}\",\"property\":\"attached\",\"value\":true")),
        ]).inspect_err(|_| {
            // what was made on the way goes again
            let _ = qmp(sock, &[execute("device_del", &format!("\"id\":\"{id}\""))]);
            let _ = qmp(sock, &[execute("blockdev-del", &format!("\"node-name\":\"{}\"", node(&id)))]);
        }),
    }
}

/// A block node's name: at most 31 characters.
fn node(id: &str) -> String {
    let sum = id.bytes().fold(5381u32, |h, b| h.wrapping_mul(33) ^ u32::from(b));
    format!("hw-{sum:08x}")
}

fn take_back(sock: &Path, key: &str, g: &Given) {
    if !g.why.is_empty() {
        return;
    }
    let id = device_id(key);
    let del = execute("device_del", &format!("\"id\":\"{id}\""));
    let r = match g.place {
        Place::Serial(..) => qmp(sock, &[execute("chardev-change",
            &format!("\"id\":\"{}\",\"backend\":{{\"type\":\"null\",\"data\":{{}}}}", g.usage))]),
        Place::Usb(..) => qmp(sock, &[del]),
        Place::Scsi(..) => qmp(sock, &[del, execute("blockdev-del", &format!("\"node-name\":\"{}\"", node(&id)))]),
    };
    if let Err(e) = r {
        eprintln!("encored: taking back {key}: {e}");
    }
}

/// Makes what macrt has the same as what was chosen and is plugged in.
pub fn apply(state: &Path, sysfs: &Path, run: &Path) {
    let all = choices(state);
    let mut now = NOW.lock().unwrap_or_else(|e| e.into_inner());
    let sock = run.join("hardware-qmp.sock");
    let Ok(m) = std::fs::metadata(&sock) else {
        now.given.clear();                                // Mac OS is not running
        return;
    };
    let calls = CALLS.load(Ordering::Relaxed);
    if now.macrt != (m.ino(), m.mtime()) {
        *now = Now { macrt: (m.ino(), m.mtime()), calls, given: BTreeMap::new() };
    }
    if calls == now.calls {
        return;
    }
    let here = plugged(sysfs);
    let want: Vec<(String, String, Place)> = here.iter().map(|d| (d.key.clone(), usage(&all, d).to_string(), d.place.clone()))
        .filter(|(_, u, _)| u != "none").collect();
    let old: Vec<String> = now.given.iter()
        .filter(|(k, g)| !want.iter().any(|(wk, u, p)| wk == *k && *u == g.usage && *p == g.place))
        .map(|(k, _)| k.clone()).collect();
    for k in old {
        if let Some(g) = now.given.remove(&k) {
            take_back(&sock, &k, &g);
        }
    }
    for (k, usage, place) in want {
        if !now.given.contains_key(&k) {
            let why = give(&sock, &k, &usage, &place).err().unwrap_or_default();
            if !why.is_empty() {
                eprintln!("encored: giving {k} to Mac OS: {why}");
            }
            now.given.insert(k, Given { usage, place, why });
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::os::unix::net::UnixListener;

    fn put(p: PathBuf, text: &str) {
        std::fs::create_dir_all(p.parent().unwrap()).unwrap();
        std::fs::write(p, text).unwrap();
    }

    fn device(sys: &Path, name: &str, ids: (&str, &str, &str), addr: u32, class: &str, protocol: &str) -> PathBuf {
        let d = sys.join("bus/usb/devices").join(name);
        for (f, v) in [("idVendor", ids.0), ("idProduct", ids.1), ("serial", ids.2), ("bDeviceClass", "00"),
                       ("busnum", "1"), ("devnum", &addr.to_string()), ("manufacturer", "Maker"), ("product", name)] {
            put(d.join(f), v);
        }
        put(d.join(format!("{name}:1.0/bInterfaceClass")), class);
        put(d.join(format!("{name}:1.0/bInterfaceProtocol")), protocol);
        d
    }

    #[test]
    fn only_devices_the_pc_can_do_without() {
        let sys = std::env::temp_dir().join(format!("encored-realhw-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&sys);
        device(&sys, "1-1", ("0763", "1002", "AB 1"), 5, "01", "00");
        device(&sys, "1-2", ("046d", "c31c", ""), 6, "03", "01");        // a keyboard
        device(&sys, "1-3", ("0781", "5567", "x"), 7, "08", "50");       // a stick
        device(&sys, "1-4", ("04b8", "0101", ""), 8, "ff", "ff");        // a scanner
        let wifi = device(&sys, "1-5", ("0bda", "8812", ""), 9, "ff", "ff");
        std::fs::create_dir_all(wifi.join("1-5:1.0/net/wlan0")).unwrap();
        let inside = device(&sys, "1-6", ("1234", "0001", ""), 10, "0e", "00");
        put(inside.join("removable"), "fixed");
        let v = usb(&sys);
        assert_eq!(v.iter().map(|d| d.key.as_str()).collect::<Vec<_>>(), ["usb:0763:1002:AB1", "usb:04b8:0101:"]);
        assert_eq!((v[0].kind, v[0].name.as_str(), &v[0].place), ("sound", "Maker 1-1", &Place::Usb(1, 5)));
        std::fs::remove_dir_all(&sys).unwrap();
    }

    #[test]
    fn disc_drives_go_to_mac_os_by_themselves() {
        let d = std::env::temp_dir().join(format!("encored-realhw3-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        let sys = d.join("sys");
        for (sg, kind, model) in [("sg0", "0", "Disk"), ("sg1", "5", "DVD+-RW DU-8A5"), ("sg2", "6", "SCANNER 1"), ("sg10", "5", "DVD+-RW DU-8A5")] {
            let g = sys.join("class/scsi_generic").join(sg).join("device");
            put(g.join("type"), kind);
            put(g.join("vendor"), "PLDS    ");
            put(g.join("model"), model);
            std::fs::create_dir_all(g.join(format!("block/{}", sg.replace("sg", "sr")))).unwrap();
            put(d.join("dev").join(sg), "");
        }
        let v = scsi(&d.join("dev"), &sys, "");
        assert_eq!(v.iter().map(|x| (x.key.as_str(), x.kind)).collect::<Vec<_>>(),
            [("scsi:PLDS_DVD__RW_DU_8A5", "disc"), ("scsi:PLDS_SCANNER_1", "scsi"), ("scsi:PLDS_DVD__RW_DU_8A5#2", "disc")]);
        assert_eq!(scsi(&d.join("dev"), &sys, "/dev/sr1 /run/media iso9660 ro 0 0\n").len(), 2);
        let none = BTreeMap::new();
        assert_eq!((usage(&none, &v[0]), usage(&none, &v[1])), ("mac", "none"));
        let state = d.join("state");
        put(conf(&state), "scsi:PLDS_DVD__RW_DU_8A5\tnone\tPLDS\n");
        assert_eq!(usage(&choices(&state), &v[0]), "none");
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn devices_go_to_mac_os_and_back() {
        let d = std::env::temp_dir().join(format!("encored-realhw2-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        let (sys, run, state) = (d.join("sys"), d.join("run"), d.join("state"));
        device(&sys, "1-1", ("0763", "1002", ""), 5, "01", "00");
        std::fs::create_dir_all(&run).unwrap();
        let l = UnixListener::bind(run.join("hardware-qmp.sock")).unwrap();
        let (tx, rx) = std::sync::mpsc::channel();
        std::thread::spawn(move || for c in l.incoming().flatten() {
            let mut w = c.try_clone().unwrap();
            w.write_all(b"{\"QMP\": {}}\n").unwrap();
            for line in BufReader::new(c).lines().map_while(Result::ok) {
                if !line.contains("qmp_capabilities") {
                    tx.send(line.clone()).unwrap();
                }
                let bad = line.contains("\"hostaddr\":6");
                w.write_all(if bad { b"{\"error\": {\"class\": \"GenericError\", \"desc\": \"no 'free' port\"}}\n" as &[u8] }
                            else { b"{\"event\": \"X\"}\n{\"return\": {}}\n" }).unwrap();
            }
        });
        let key = "usb:0763:1002:";
        choose(&state, &sys, &run, key, "mac").unwrap();
        assert!(rx.try_recv().is_err());                       // Mac OS has not started yet
        assert!(list(&state, &sys)[0].ends_with("\tmac\twaiting"));
        mac_called();
        apply(&state, &sys, &run);
        assert_eq!(rx.recv().unwrap(), "{\"execute\":\"device_add\",\"arguments\":{\"driver\":\"usb-host\",\"id\":\"hw-usb-0763-1002-\",\"hostbus\":1,\"hostaddr\":5}}");
        assert_eq!(list(&state, &sys), ["usb:0763:1002:\tMaker 1-1\tsound\tmac\ton"]);
        apply(&state, &sys, &run);
        assert!(rx.try_recv().is_err());                       // nothing changed
        put(sys.join("bus/usb/devices/1-1/devnum"), "6");      // plugged in again
        apply(&state, &sys, &run);
        assert!(rx.recv().unwrap().contains("device_del"));
        assert!(rx.recv().unwrap().contains("\"hostaddr\":6"));
        assert!(list(&state, &sys)[0].ends_with("\tmac\tno 'free' port"));
        std::fs::remove_dir_all(sys.join("bus")).unwrap();
        assert_eq!(list(&state, &sys), ["usb:0763:1002:\tMaker 1-1\tother\tmac\tabsent"]);
        choose(&state, &sys, &run, key, "none").unwrap();
        assert!(list(&state, &sys).is_empty());
        assert!(choose(&state, &sys, &run, key, "mac").is_err());
        assert!(choose(&state, &sys, &run, key, "modem").is_err());
        std::fs::remove_dir_all(&d).unwrap();
    }
}
