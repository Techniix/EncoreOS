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
//! PCI cards (FireWire, SCSI, sound, video capture, serial, old video
//! cards) go to Mac OS when it starts, by vfio-pci: a Mac's cards cannot
//! come and go. `encored --pci-args` binds the chosen ones and prints
//! macrt's arguments for the session. A start with cards leaves a mark that
//! goes when Mac OS is up; found at the next start, the cards are left out.
//!
//! One device is always there: the Internet modem, which encored plays
//! itself (modem.rs) at a port of the person's choice.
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

use crate::modem;

const MODEM: &str = "serial:internet-modem";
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
    /// encored's own (modem.rs)
    Modem,
    /// bus and address
    Usb(u32, u32),
    /// the SCSI generic device, with its inode
    Scsi(PathBuf, u64),
    /// a card's address ("0000:05:00.0"), and why it cannot be given
    Pci(String, &'static str),
}

#[derive(Clone, Debug)]
pub struct Device {
    pub key: String,
    pub name: String,
    /// "serial", "disc", "scsi", "pci", or what a USB device is: "sound", "printer",
    /// "camera", "other"
    pub kind: &'static str,
    pub place: Place,
}

/// Manufacturer and product of the USB device above a sysfs directory.
pub(crate) fn usb_name(dir: &Path) -> Option<String> {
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

/// Whether a function's configuration has the PCI Express capability.
fn express(config: &[u8]) -> bool {
    let mut at = config.get(0x34).copied().unwrap_or(0) as usize & !3;
    for _ in 0..48 {
        match (config.get(at), config.get(at + 1)) {
            _ if at < 0x40 => return false,
            (Some(0x10), _) => return true,
            (Some(_), Some(next)) => at = *next as usize & !3,
            _ => return false,
        }
    }
    false
}

/// Cards of a kind Mac OS 9 had drivers for. Not what is on the PC's board
/// (bus 0), nor modern video cards, which no Mac OS 9 driver knows, nor the
/// card with the PC's screen.
fn mac_card(d: &Path) -> bool {
    let class = read(d.join("class"));
    let class = class.trim_start_matches("0x");
    match class.get(..4).unwrap_or("") {
        "0c00" | "0100" | "0400" | "0401" | "0480" | "0700" | "0702" | "0703" | "0780" => true,
        "0300" | "0380" => read(d.join("boot_vga")) != "1" && !express(&std::fs::read(d.join("config")).unwrap_or_default()),
        _ => false,
    }
}

const NO_IOMMU: &str = "This PC cannot lend cards: turn on VT-d or AMD-Vi (IOMMU) in its setup.";
/// VT-d is there, but Linux was started without it. This one can be chosen:
/// the next start of the PC turns it on (tools/encoreos/update.py iommu).
const VTD_OFF: &str = "VT-d is off.";
const VTD_FAILED: &str = "This PC did not start properly with VT-d on, so EncoreOS turned it off again.";
const SHARED: &str = "It shares its connection with a part this PC needs. Try another slot.";
const IN_USE: &str = "This PC uses a disk on it.";

/// Maker and model from systemd's hardware database. (udev's own record of
/// a device loses them when the device changes its driver.)
pub(crate) fn card_name(modalias: &str) -> Option<String> {
    static KNOWN: Mutex<BTreeMap<String, Option<String>>> = Mutex::new(BTreeMap::new());
    if !modalias.starts_with("pci:") {
        return None;
    }
    KNOWN.lock().unwrap_or_else(|e| e.into_inner()).entry(modalias.to_string()).or_insert_with(|| {
        let out = std::process::Command::new("udevadm").arg("hwdb").arg(format!("--test={modalias}")).output().ok()?;
        card_name_in(&String::from_utf8_lossy(&out.stdout))
    }).clone()
}

fn card_name_in(props: &str) -> Option<String> {
    let prop = |k: &str| props.lines().find_map(|l| l.strip_prefix(k)?.strip_prefix('=')).unwrap_or("");
    Some(field(&format!("{} {}", prop("ID_VENDOR_FROM_DATABASE"), prop("ID_MODEL_FROM_DATABASE")))).filter(|n| !n.is_empty())
}

/// PCI cards, in a slot or a Thunderbolt box.
fn pci(sysfs: &Path, mounts: &str, off: &'static str) -> Vec<Device> {
    let all = sysfs.join("bus/pci/devices");
    let mut names: Vec<String> = std::fs::read_dir(&all).into_iter().flatten().flatten()
        .map(|e| e.file_name().to_string_lossy().to_string()).collect();
    names.sort();
    // where the mounted disks are
    let disks: Vec<PathBuf> = mounts.lines().filter_map(|l| l.split(' ').next()?.strip_prefix("/dev/"))
        .filter_map(|b| std::fs::canonicalize(sysfs.join("class/block").join(b)).ok()).collect();
    let mut out: Vec<Device> = Vec::new();
    for bdf in names {
        let d = all.join(&bdf);
        if bdf.split(':').nth(1).is_none_or(|bus| bus == "00") || !mac_card(&d) {
            continue;
        }
        let real = std::fs::canonicalize(&d).unwrap_or_else(|_| d.clone());
        let why = if disks.iter().any(|x| x.starts_with(&real)) {
            IN_USE
        } else {
            match group(&d) {
                None => off,
                Some(g) if g.iter().any(|m| !mac_card(m)) => SHARED,
                Some(_) => "",
            }
        };
        let id = format!("pci:{}:{}", read(d.join("vendor")).trim_start_matches("0x"), read(d.join("device")).trim_start_matches("0x"));
        let same = out.iter().filter(|x| x.key.split('#').next() == Some(&id)).count();
        let name = card_name(&read(d.join("modalias"))).unwrap_or_else(|| format!("Card {}", &id[4..]));
        let key = if same > 0 { format!("{id}#{}", same + 1) } else { id };
        out.push(Device { key, name, kind: "pci", place: Place::Pci(bdf, why) });
    }
    out
}

/// Why a PC without IOMMU groups has none. Intel's is off unless asked for;
/// firmware describes it in the DMAR table when it is on in the PC's setup.
fn no_iommu(sysfs: &Path) -> &'static str {
    let started = read("/proc/cmdline").split(' ').any(|a| a == "intel_iommu=on");
    if sysfs.join("firmware/acpi/tables/DMAR").exists() && !started { VTD_OFF } else { NO_IOMMU }
}

/// VT-d at the PC's next start, or not any more.
fn vtd(on: bool) -> bool {
    std::process::Command::new("python3").args(["-m", "encoreos.update", "iommu", if on { "on" } else { "off" }])
        .env("PYTHONPATH", "/usr/lib/encoreos/python").status().is_ok_and(|s| s.success())
}

/// The devices that go together with one (its IOMMU group), but bridges,
/// which stay. None: the PC has no IOMMU, or it is off.
fn group(d: &Path) -> Option<Vec<PathBuf>> {
    let g = std::fs::read_dir(d.join("iommu_group/devices")).ok()?;
    Some(g.flatten().map(|e| e.path()).filter(|m| !read(m.join("class")).starts_with("0x06")).collect())
}

fn dev_dir() -> PathBuf {
    std::env::var_os("ENCORED_DEV").map(PathBuf::from).unwrap_or_else(|| "/dev".into())
}

pub fn plugged(sysfs: &Path) -> Vec<Device> {
    let mut v = serial(&dev_dir(), sysfs);
    v.extend(scsi(&dev_dir(), sysfs, &read("/proc/mounts")));
    v.extend(usb(sysfs));
    v.extend(pci(sysfs, &read("/proc/mounts"), no_iommu(sysfs)));
    v.push(Device { key: MODEM.into(), name: "Internet modem".into(), kind: "serial", place: Place::Modem });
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
        Some(("usb" | "pci", id)) => !id.is_empty() && usage == "mac",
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
        let had = all.remove(key).is_some();
        if had && key.starts_with("pci:") && !all.keys().any(|k| k.starts_with("pci:")) && sysfs.join("firmware/acpi/tables/DMAR").exists() {
            vtd(false);         // no card needs it any more
        }
    } else {
        if !valid(key, usage) {
            return Err(("bad-args".into(), "This device cannot be used that way.".into()));
        }
        let found = plugged(sysfs).into_iter().find(|d| d.key == key);
        if let Some(Device { place: Place::Pci(_, why), .. }) = &found {
            if *why == VTD_OFF {
                if !vtd(true) {
                    return Err(("not-possible".into(), "Install EncoreOS on this PC first. Cards need a setting of its startup.".into()));
                }
            } else if !why.is_empty() {
                return Err(("not-possible".into(), (*why).into()));
            }
        }
        let name = found.map(|d| d.name)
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
/// to take it), "restart" (a card: when Mac OS starts again), "restart-pc"
/// (when the PC does), "absent", or
/// why it did not work.
pub fn list(state: &Path, sysfs: &Path, run: &Path) -> Vec<String> {
    let state_dir = state;
    let all = choices(state);
    let now = NOW.lock().unwrap_or_else(|e| e.into_inner());
    let here = plugged(sysfs);
    let cards = pci_given(run);
    let mut out: Vec<String> = here.iter().map(|d| {
        let usage = usage(&all, d);
        let state = match (usage, now.given.get(&d.key)) {
            ("mac", _) if matches!(d.place, Place::Pci(_, VTD_OFF)) =>
                if state_dir.join("iommu-failed").exists() { VTD_FAILED } else { "restart-pc" },
            _ if matches!(d.place, Place::Pci(_, VTD_OFF)) => "",
            _ if d.kind == "pci" => match (usage, cards.get(&d.key).map(String::as_str)) {
                ("none", None) => match &d.place { Place::Pci(_, why) => why, _ => "" },
                ("mac", Some("")) => "on",
                ("mac", Some(why)) => why,
                _ => "restart",             // Mac OS has it still, or not yet
            },
            ("none", _) => "",
            (_, Some(g)) if g.why.is_empty() => "on",
            (_, Some(g)) => &g.why,
            (_, None) => "waiting",
        };
        format!("{}\t{}\t{}\t{usage}\t{state}", d.key, d.name, d.kind)
    }).collect();
    out.extend(all.iter().filter(|(k, c)| c.usage != "none" && !here.iter().any(|d| d.key == **k)).map(|(k, c)| {
        format!("{k}\t{}\t{}\t{}\tabsent", c.name, match k.split(':').next() { Some("serial") => "serial", Some("scsi") => "scsi", Some("pci") => "pci", _ => "other" }, c.usage)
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

/* --- cards: at the start of Mac OS --- */

/// Cards the running Mac OS was started with: key, and why not (empty: it has it).
fn pci_given(run: &Path) -> BTreeMap<String, String> {
    std::fs::read_to_string(run.join("pci-given")).unwrap_or_default().lines()
        .filter_map(|l| l.split_once('\t')).map(|(k, w)| (k.into(), w.into())).collect()
}

fn mark(state: &Path) -> PathBuf {
    state.join("pci-trying")
}

/// Hands a PCI function to a driver: "vfio-pci", or "" for the PC's own.
fn bind(sysfs: &Path, d: &Path, driver: &str) -> Result<(), String> {
    let bdf = d.file_name().unwrap_or_default().to_string_lossy().to_string();
    let now = || std::fs::read_link(d.join("driver")).ok().and_then(|l| l.file_name().map(|n| n.to_string_lossy().to_string()));
    if now().as_deref() == Some(driver) {
        return Ok(());
    }
    let put = |p: PathBuf, text: &str| std::fs::write(&p, text).map_err(|e| format!("{}: {e}", p.display()));
    put(d.join("driver_override"), &format!("{driver}\n"))?;
    if now().is_some() {
        put(d.join("driver/unbind"), &bdf)?;
    }
    let probed = put(sysfs.join("bus/pci/drivers_probe"), &bdf);
    if driver.is_empty() {
        return Ok(());          // the PC may have no driver for it
    }
    probed?;
    if now().as_deref() == Some(driver) { Ok(()) } else { Err("the card could not be taken from this PC".into()) }
}

/// Before macrt starts: the chosen cards go to vfio-pci, others that had
/// been there back to the PC. macrt's arguments, one per line.
pub fn pci_args(state: &Path, sysfs: &Path, run: &Path) -> Vec<String> {
    let all = choices(state);
    let failed = mark(state).exists();
    let _ = std::fs::remove_file(mark(state));
    let (mut args, mut given, mut lent) = (Vec::new(), String::new(), Vec::new());
    for d in plugged(sysfs) {
        let Place::Pci(bdf, why) = &d.place else { continue };
        if usage(&all, &d) != "mac" {
            continue;
        }
        let why = if failed {
            "Mac OS did not start with it last time. It is tried again at the next start.".to_string()
        } else if !why.is_empty() {
            (*why).to_string()
        } else {
            let members = group(&sysfs.join("bus/pci/devices").join(bdf)).unwrap_or_default();
            lent.extend(members.iter().filter_map(|m| m.file_name()).map(|n| n.to_string_lossy().to_string()));
            if !sysfs.join("bus/pci/drivers/vfio-pci").exists() {
                let _ = std::process::Command::new("modprobe").arg("vfio-pci").status();
            }
            members.iter().try_for_each(|m| bind(sysfs, m, "vfio-pci")).err().unwrap_or_default()
        };
        if why.is_empty() {
            args.push("-device".into());
            args.push(format!("vfio-pci,host={bdf},id=hw-card{}", args.len() / 2));
        } else {
            eprintln!("encored: {} stays with the PC: {why}", d.name);
        }
        given.push_str(&format!("{}\t{}\n", d.key, field(&why)));
    }
    for e in std::fs::read_dir(sysfs.join("bus/pci/drivers/vfio-pci")).into_iter().flatten().flatten() {
        let n = e.file_name().to_string_lossy().to_string();
        if n.contains(':') && !lent.contains(&n) {
            let _ = bind(sysfs, &sysfs.join("bus/pci/devices").join(&n), "");
        }
    }
    let _ = std::fs::write(run.join("pci-given"), given);
    if !args.is_empty() && std::fs::write(mark(state), "").is_err() {
        // without the mark a card that stops Mac OS would stop it for good
        args.clear();
        let _ = std::fs::write(run.join("pci-given"), "");
    }
    args
}

fn device_id(key: &str) -> String {
    let id: String = key.chars().map(|c| if c.is_ascii_alphanumeric() { c } else { '-' }).collect();
    format!("hw-{id}")
}

fn execute(command: &str, arguments: &str) -> String {
    format!("{{\"execute\":\"{command}\",\"arguments\":{{{arguments}}}}}")
}

fn give(state: &Path, sock: &Path, key: &str, usage: &str, place: &Place) -> Result<(), String> {
    let id = device_id(key);
    match place {
        Place::Pci(..) => Ok(()),           // pci_args
        Place::Serial(path, _) => port(sock, usage, path),
        Place::Modem => port(sock, usage, &modem::start(state)?).inspect_err(|_| modem::stop()),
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

/// macrt's port takes this terminal.
fn port(sock: &Path, usage: &str, path: &Path) -> Result<(), String> {
    qmp(sock, &[execute("chardev-change", &format!(
        "\"id\":\"{usage}\",\"backend\":{{\"type\":\"serial\",\"data\":{{\"device\":{}}}}}", quote(&path.to_string_lossy())))])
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
        Place::Pci(..) => return,
        Place::Serial(..) | Place::Modem => qmp(sock, &[execute("chardev-change",
            &format!("\"id\":\"{}\",\"backend\":{{\"type\":\"null\",\"data\":{{}}}}", g.usage))]),
        Place::Usb(..) => qmp(sock, &[del]),
        Place::Scsi(..) => qmp(sock, &[del, execute("blockdev-del", &format!("\"node-name\":\"{}\"", node(&id)))]),
    };
    if g.place == Place::Modem {
        modem::stop();
    }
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
        modem::stop();
        return;
    };
    let calls = CALLS.load(Ordering::Relaxed);
    if now.macrt != (m.ino(), m.mtime()) {
        *now = Now { macrt: (m.ino(), m.mtime()), calls, given: BTreeMap::new() };
        modem::stop();                                    // it hung up with Mac OS
    }
    if calls == now.calls {
        return;
    }
    let _ = std::fs::remove_file(mark(state));             // it started, with its cards
    let here = plugged(sysfs);
    let want: Vec<(String, String, Place)> = here.iter().map(|d| (d.key.clone(), usage(&all, d).to_string(), d.place.clone()))
        .filter(|(_, u, p)| u != "none" && !matches!(p, Place::Pci(..))).collect();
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
            let why = give(state, &sock, &k, &usage, &place).err().unwrap_or_default();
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

    /// The list but for the Internet modem, which is always there.
    fn real(state: &Path, sys: &Path, run: &Path) -> Vec<String> {
        let mut l = list(state, sys, run);
        assert_eq!(l.iter().filter(|l| l.starts_with(MODEM)).count(), 1);
        l.retain(|l| !l.starts_with(MODEM));
        l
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
    fn cards_are_lent_when_mac_os_starts() {
        use std::os::unix::fs::symlink;
        let d = std::env::temp_dir().join(format!("encored-realhw4-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        let (sys, run, state) = (d.join("sys"), d.join("run"), d.join("state"));
        std::fs::create_dir_all(&run).unwrap();
        std::fs::create_dir_all(&state).unwrap();
        let all = sys.join("bus/pci/devices");
        let card = |bdf: &str, class: &str, id: &str, with: &[&str]| {
            let c = all.join(bdf);
            put(c.join("class"), class);
            put(c.join("vendor"), "0x1234");
            put(c.join("device"), &format!("0x{id}"));
            for w in with {
                std::fs::create_dir_all(c.join("iommu_group/devices")).unwrap();
                symlink(all.join(w), c.join("iommu_group/devices").join(w)).unwrap();
            }
        };
        card("0000:00:1f.0", "0x0c0010", "0001", &["0000:00:1f.0"]);                       // on the board
        card("0000:05:00.0", "0x0c0010", "0002", &["0000:05:00.0", "0000:04:00.0"]);       // FireWire behind a bridge
        card("0000:04:00.0", "0x060400", "0003", &[]);
        card("0000:06:00.0", "0x010000", "0004", &["0000:06:00.0", "0000:06:00.1"]);       // shares with a network card
        card("0000:06:00.1", "0x020000", "0005", &[]);
        card("0000:07:00.0", "0x040100", "0006", &[]);                                     // no IOMMU
        card("0000:08:00.0", "0x030000", "0007", &["0000:08:00.0"]);                       // the PC's screen
        put(all.join("0000:08:00.0/boot_vga"), "1");
        let l = pci(&sys, "", NO_IOMMU);
        let why = |w: &'static str| w;
        assert_eq!(l.iter().map(|x| match &x.place { Place::Pci(b, w) => (x.key.as_str(), b.as_str(), *w), _ => panic!() }).collect::<Vec<_>>(),
            [("pci:1234:0002", "0000:05:00.0", ""), ("pci:1234:0004", "0000:06:00.0", why(SHARED)), ("pci:1234:0006", "0000:07:00.0", why(NO_IOMMU))]);
        assert_eq!(choose(&state, &sys, &run, "pci:1234:0004", "mac").unwrap_err().1, SHARED);
        choose(&state, &sys, &run, "pci:1234:0002", "mac").unwrap();
        assert!(list(&state, &sys, &run).iter().any(|l| l.starts_with("pci:1234:0002\t") && l.ends_with("\tpci\tmac\trestart")));
        // the kernel's part: it is with vfio-pci already
        std::fs::create_dir_all(sys.join("bus/pci/drivers/vfio-pci")).unwrap();
        symlink(sys.join("bus/pci/drivers/vfio-pci"), all.join("0000:05:00.0/driver")).unwrap();
        assert_eq!(pci_args(&state, &sys, &run), ["-device", "vfio-pci,host=0000:05:00.0,id=hw-card0"]);
        assert!(list(&state, &sys, &run)[0].ends_with("\tmac\ton"));
        // Mac OS did not come up: without the card this time, with it the next
        assert!(pci_args(&state, &sys, &run).is_empty());
        assert!(list(&state, &sys, &run)[0].contains("did not start with it"));
        assert_eq!(pci_args(&state, &sys, &run).len(), 2);
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn a_card_is_called_by_maker_and_model() {
        assert_eq!(card_name_in("ID_VENDOR_FROM_DATABASE=Ensoniq\nID_MODEL_FROM_DATABASE=ES1370 [AudioPCI]\n").as_deref(), Some("Ensoniq ES1370 [AudioPCI]"));
        assert_eq!(card_name_in(""), None);
    }

    #[test]
    fn pci_express_is_told_by_its_capability() {
        let mut c = vec![0u8; 256];
        assert!(!express(&c));
        (c[0x34], c[0x50], c[0x51]) = (0x50, 0x01, 0x60);
        c[0x60] = 0x05;
        assert!(!express(&c));
        c[0x60] = 0x10;
        assert!(express(&c));
        assert!(!express(&[]));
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
        assert!(real(&state, &sys, &run)[0].ends_with("\tmac\twaiting"));
        mac_called();
        apply(&state, &sys, &run);
        assert_eq!(rx.recv().unwrap(), "{\"execute\":\"device_add\",\"arguments\":{\"driver\":\"usb-host\",\"id\":\"hw-usb-0763-1002-\",\"hostbus\":1,\"hostaddr\":5}}");
        assert_eq!(real(&state, &sys, &run), ["usb:0763:1002:\tMaker 1-1\tsound\tmac\ton"]);
        apply(&state, &sys, &run);
        assert!(rx.try_recv().is_err());                       // nothing changed
        put(sys.join("bus/usb/devices/1-1/devnum"), "6");      // plugged in again
        apply(&state, &sys, &run);
        assert!(rx.recv().unwrap().contains("device_del"));
        assert!(rx.recv().unwrap().contains("\"hostaddr\":6"));
        assert!(real(&state, &sys, &run)[0].ends_with("\tmac\tno 'free' port"));
        std::fs::remove_dir_all(sys.join("bus")).unwrap();
        assert_eq!(real(&state, &sys, &run), ["usb:0763:1002:\tMaker 1-1\tother\tmac\tabsent"]);
        choose(&state, &sys, &run, key, "none").unwrap();
        assert!(real(&state, &sys, &run).is_empty());
        assert!(choose(&state, &sys, &run, key, "mac").is_err());
        assert!(choose(&state, &sys, &run, key, "modem").is_err());
        std::fs::remove_dir_all(&d).unwrap();
    }
}
