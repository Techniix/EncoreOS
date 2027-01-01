// SPDX-License-Identifier: GPL-2.0-or-later
//! Backstage: every part of the real PC, for the hardware inspector in Mac
//! OS (docs/design/system-apps.md). Apple System Profiler shows the Mac that
//! Mac OS believes in; this is what is behind it, with the Linux driver of
//! each part and what the kernel complained about. It only looks.
//!
//! `system.backstage` gives one group at a time as lines: `*NAME TAB STATE`
//! begins a device, `LABEL TAB VALUE` lines below it are its details. STATE
//! is empty for what simply works, and begins with `!` for trouble.

use crate::hardware::{human_bytes, proc_dir, read};
use std::fs;
use std::path::{Path, PathBuf};

pub const GROUPS: [&str; 12] = ["Overview", "Processor", "Memory", "Graphics & Displays", "Sound", "Storage", "Network",
                                "USB", "PCI", "Input", "Power", "Sensors"];

#[derive(Default, Debug, PartialEq)]
pub struct Part {
    name: String,
    state: String,
    details: Vec<(&'static str, String)>,
}

impl Part {
    fn new(name: impl Into<String>) -> Part {
        Part { name: name.into(), ..Part::default() }
    }
    fn add(&mut self, label: &'static str, value: impl Into<String>) {
        let v = value.into();
        if !v.trim().is_empty() {
            self.details.push((label, v));
        }
    }
}

/// One line for the Bridge: no control characters, and not too long.
fn plain(s: &str) -> String {
    s.chars().map(|c| if c.is_control() { ' ' } else { c }).take(200).collect::<String>().trim().to_string()
}

/// A reply over the Bridge holds 64 KB; what is over this is left out.
const ROOM: usize = 40 << 10;

pub fn lines(parts: &[Part]) -> Vec<String> {
    let mut out = Vec::new();
    let mut size = 0;
    for p in parts {
        let mut part = vec![format!("*{}\t{}", plain(&p.name), plain(&p.state))];
        part.extend(p.details.iter().map(|(l, v)| format!("{l}\t{}", plain(v))));
        size += part.iter().map(|l| l.len() + 4).sum::<usize>();
        if size > ROOM {
            out.push("*More parts than fit here\t".into());
            break;
        }
        out.append(&mut part);
    }
    out
}

// --- reading --------------------------------------------------------------

/// The entries of a folder in sysfs, by name; 2 before 10.
fn dir(p: impl AsRef<Path>) -> Vec<PathBuf> {
    let mut v: Vec<PathBuf> = fs::read_dir(p).into_iter().flatten().flatten().map(|e| e.path()).collect();
    v.sort_by_key(|p| {
        let n = name(p);
        let digits = n.chars().rev().take_while(char::is_ascii_digit).count();
        let at = n.len() - digits;
        (n[..at].to_string(), n[at..].parse::<u64>().unwrap_or(0))
    });
    v
}

fn name(p: &Path) -> String {
    p.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default()
}

/// Where a link leads to, by its last name: a device's driver.
fn link(p: impl AsRef<Path>) -> String {
    fs::read_link(p).ok().map(|l| name(&l)).unwrap_or_default()
}

fn number(p: impl AsRef<Path>) -> Option<u64> {
    read(p).parse().ok()
}

/// "0x8086" without its 0x.
fn hex(p: impl AsRef<Path>) -> String {
    read(p).trim_start_matches("0x").to_string()
}

/// What the kernel has logged, read once for a whole group.
pub struct Log(String);

impl Log {
    /// Warnings and worse: lines "<4>[ 1.2] text".
    fn now() -> Log {
        if let Some(f) = std::env::var_os("ENCORED_KMSG") {
            return Log(fs::read_to_string(f).unwrap_or_default());
        }
        let mut buf = vec![0u8; 1 << 20];
        // SAFETY: 3 (SYSLOG_ACTION_READ_ALL) writes at most the length given
        let n = unsafe { libc::klogctl(3, buf.as_mut_ptr().cast(), buf.len() as libc::c_int) };
        buf.truncate(n.max(0) as usize);
        Log(String::from_utf8_lossy(&buf).into_owned())
    }

    /// The last of them about the device with this address, e.g. 0000:05:00.0
    fn about(&self, address: &str) -> Vec<String> {
        let mut v: Vec<String> = self.0.lines().filter_map(|l| {
            let (level, rest) = l.strip_prefix('<')?.split_once('>')?;
            let level: u32 = level.parse().ok()?;
            let text = rest.trim_start().strip_prefix('[').and_then(|r| r.split_once(']')).map_or(rest, |(_, t)| t).trim();
            let at = text.find(address)?;
            // 1-1 is not 1-10, nor 1-1.2
            let after = text[at + address.len()..].chars().next();
            let before = text[..at].chars().next_back();
            (level & 7 <= 4 && !after.is_some_and(|c| c.is_ascii_digit() || c == '.') &&
                !before.is_some_and(|c| c.is_ascii_alphanumeric() || c == '-')).then(|| text.to_string())
        }).collect();
        v.dedup();
        v.split_off(v.len().saturating_sub(3))
    }
}

/// A firmware file the driver asked for and did not find.
fn missing_firmware(messages: &[String]) -> Option<String> {
    messages.iter().find_map(|m| {
        let rest = m.split_once("firmware load for ")?.1;
        rest.contains("failed with error -2").then(|| rest.split_whitespace().next().unwrap_or("").to_string())
    })
}

fn with_log(p: &mut Part, log: &Log, address: &str) {
    let messages = log.about(address);
    if let Some(f) = missing_firmware(&messages) {
        if p.state.is_empty() {
            p.state = "!firmware not found".into();
        }
        p.add("Firmware missing", f);
    }
    for m in messages {
        p.add("The kernel says", m);
    }
}

// --- groups ---------------------------------------------------------------

/// Kinds of PCI parts by class; true: it does nothing without a driver.
fn pci_kind(class: &str) -> (&'static str, bool) {
    match class.get(..4).unwrap_or("") {
        "0100" => ("SCSI controller", true),
        "0101" => ("IDE controller", true),
        "0104" => ("RAID controller", true),
        "0106" => ("SATA controller", true),
        "0108" => ("NVMe drive", true),
        c if c.starts_with("01") => ("Disk controller", true),
        "0200" => ("Ethernet", true),
        "0280" => ("Wi-Fi", true),
        c if c.starts_with("02") => ("Network", true),
        "0300" | "0302" | "0380" => ("Graphics", true),
        "0401" | "0403" => ("Sound", true),
        c if c.starts_with("04") => ("Multimedia", true),
        c if c.starts_with("05") => ("Memory controller", false),
        "0600" => ("Host bridge", false),
        "0601" => ("ISA bridge", false),
        "0604" => ("PCI bridge", false),
        c if c.starts_with("06") => ("Bridge", false),
        "0700" => ("Serial port", true),
        c if c.starts_with("07") => ("Communication", false),
        "0805" => ("SD card reader", true),
        c if c.starts_with("08") => ("System part", false),
        "0c03" => ("USB controller", true),
        "0c05" => ("SMBus", false),
        "0d11" => ("Bluetooth", true),
        c if c.starts_with("0c") => ("Serial bus", false),
        c if c.starts_with("10") => ("Encryption", false),
        c if c.starts_with("11") => ("Signal processing", false),
        c if c.starts_with("12") => ("Accelerator", false),
        _ => ("Other", false),
    }
}

/// A maker as people say it.
fn short(name: &str) -> String {
    for (long, short) in [("Advanced Micro Devices, Inc. [AMD/ATI]", "AMD"), ("Advanced Micro Devices, Inc. [AMD]", "AMD"), ("NVIDIA Corporation", "NVIDIA"),
                          ("Intel Corporation", "Intel"), ("Realtek Semiconductor Co., Ltd.", "Realtek"), ("MEDIATEK Corp.", "MediaTek"),
                          ("Samsung Electronics Co Ltd", "Samsung"), ("Broadcom Inc. and subsidiaries", "Broadcom")] {
        if let Some(rest) = name.strip_prefix(long) {
            return format!("{short}{rest}");
        }
    }
    name.to_string()
}

/// From pci.ids with the maker's short name, or from systemd's database.
fn pci_name(d: &Path) -> String {
    let n = crate::hardware::pci_name(d);
    // "Intel (e1000e)", "1234:5678": not in pci.ids
    if n.ends_with(')') || n.contains(':') || n.contains(" device ") || !n.contains(' ') {
        return crate::realhw::card_name(&read(d.join("modalias"))).map_or(n, |n| short(&n));
    }
    n
}

fn pci_part(d: &Path, log: &Log) -> Part {
    let class = hex(d.join("class"));
    let (kind, needs) = pci_kind(&class);
    let known = pci_name(d);
    let mut p = Part::new(known);
    let driver = link(d.join("driver"));
    p.add("Kind", kind);
    p.add("Driver", if driver.is_empty() { "none" } else { &driver });
    if driver == "vfio-pci" {
        p.state = "given to Mac OS".into();
    } else if driver.is_empty() && needs {
        p.state = "!no driver".into();
    }
    let speed = |a: &str, b: &str| {
        let (s, w) = (read(d.join(a)), read(d.join(b)));
        // "16.0 GT/s PCIe"; none of it for parts inside the processor
        (!s.is_empty() && !s.starts_with("Unknown") && w != "0" && !w.is_empty()).then(|| format!("{}, {w} {}", s.trim_end_matches(" PCIe"), if w == "1" { "lane" } else { "lanes" }))
    };
    if let Some(now) = speed("current_link_speed", "current_link_width") {
        let top = speed("max_link_speed", "max_link_width").unwrap_or_default();
        p.add("Connection", if top.is_empty() || top == now { now } else { format!("{now} (up to {top})") });
    }
    p.add("Number", format!("{}:{}", hex(d.join("vendor")), hex(d.join("device"))));
    p.add("Address", name(d));
    with_log(&mut p, log, &name(d));
    p
}

fn pci(sys: &Path, log: &Log) -> Vec<Part> {
    dir(sys.join("bus/pci/devices")).iter().map(|d| pci_part(d, log)).collect()
}

/// PCI parts of some classes.
fn pci_of(sys: &Path, log: &Log, classes: &[&str]) -> Vec<Part> {
    dir(sys.join("bus/pci/devices")).iter().filter(|d| classes.iter().any(|c| hex(d.join("class")).starts_with(c)))
        .map(|d| (d, pci_part(d, log))).map(|(d, mut p)| {
            if let Some(v) = number(d.join("mem_info_vram_total")) {        // amdgpu
                p.add("Memory of its own", human_bytes(v));
            }
            p
        }).collect()
}

/// A monitor's name, maker, size and year, as it says itself (EDID).
pub fn edid(e: &[u8]) -> Option<(String, String)> {
    if e.len() < 128 || e[..8] != [0, 255, 255, 255, 255, 255, 255, 0] {
        return None;
    }
    let m = u16::from_be_bytes([e[8], e[9]]);
    let maker: String = [m >> 10, m >> 5, m].iter().map(|l| char::from(b'@' + (l & 31) as u8)).collect();
    let text = |tag: u8| (0..4).map(|i| &e[54 + 18 * i..72 + 18 * i]).find(|d| d[..3] == [0, 0, 0] && d[3] == tag)
        .map(|d| String::from_utf8_lossy(&d[5..]).split('\n').next().unwrap_or("").trim().to_string()).filter(|s| !s.is_empty());
    let name = text(0xFC).or_else(|| text(0xFE)).unwrap_or_else(|| format!("{maker} {:04X}", u16::from_le_bytes([e[10], e[11]])));
    let (w, h) = (f64::from(e[21]), f64::from(e[22]));
    let mut about = format!("maker {maker}");
    if w > 0.0 && h > 0.0 {
        about.push_str(&format!(", {:.1} inches", w.hypot(h) / 2.54));
    }
    if e[17] > 0 && e[16] != 255 {
        about.push_str(&format!(", made in {}", 1990 + u32::from(e[17])));
    }
    Some((name, about))
}

fn graphics(sys: &Path, log: &Log) -> Vec<Part> {
    let mut out = pci_of(sys, log, &["0300", "0302", "0380"]);
    for c in dir(sys.join("class/drm")) {
        if read(c.join("status")) != "connected" {
            continue;
        }
        let n = name(&c);
        let port = n.split_once('-').map_or(n.as_str(), |(_, p)| p).to_string();
        let said = edid(&fs::read(c.join("edid")).unwrap_or_default());
        let mut p = Part::new(said.as_ref().map_or_else(|| format!("Display at {port}"), |s| s.0.clone()));
        p.add("Connected at", if port.starts_with("eDP") || port.starts_with("LVDS") { format!("{port} (built in)") } else { port });
        let modes = read(c.join("modes"));
        p.add("Its own size", modes.lines().next().unwrap_or(""));
        if let Some((_, about)) = said {
            p.add("The display says", about);
        }
        p.add("In use", if read(c.join("enabled")) == "enabled" { "yes" } else { "no" });
        out.push(p);
    }
    out
}

fn processor(sys: &Path) -> Vec<Part> {
    let info = read(proc_dir().join("cpuinfo"));
    let field = |k: &str| info.lines().find_map(|l| l.split_once(':').filter(|(n, _)| n.trim() == k)).map(|(_, v)| v.trim().to_string()).unwrap_or_default();
    let about = crate::hardware::about_processor(sys);
    let (model, rest) = about.rsplit_once(" (").unwrap_or((&about, ""));
    let mut p = Part::new(model);
    p.add("Cores", rest.trim_end_matches(')'));
    let cpu = sys.join("devices/system/cpu");
    let speeds: Vec<u64> = dir(&cpu).iter().filter_map(|c| number(c.join("cpufreq/scaling_cur_freq"))).collect();
    if let (Some(a), Some(b)) = (speeds.iter().min(), speeds.iter().max()) {
        p.add("Speed now", format!("{:.2} to {:.2} GHz", *a as f64 / 1e6, *b as f64 / 1e6));
    }
    p.add("Speed is set by", [read(cpu.join("cpu0/cpufreq/scaling_driver")), read(cpu.join("cpu0/cpufreq/scaling_governor"))].iter()
        .filter(|s| !s.is_empty()).cloned().collect::<Vec<_>>().join(", "));
    for c in dir(cpu.join("cpu0/cache")) {
        let (level, kind, size) = (read(c.join("level")), read(c.join("type")), read(c.join("size")));
        let label = match (level.as_str(), kind.as_str()) {
            ("1", "Data") => "Level 1 cache, data",
            ("1", "Instruction") => "Level 1 cache, code",
            ("2", _) => "Level 2 cache",
            ("3", _) => "Level 3 cache",
            _ => continue,
        };
        let shared = read(c.join("shared_cpu_list"));
        let size = size.strip_suffix('K').and_then(|k| k.parse::<u64>().ok()).map_or(size.clone(), |k| if k >= 1024 && k % 512 == 0 { format!("{} MB", k as f64 / 1024.0) } else { format!("{k} KB") });
        p.add(label, format!("{size}, for threads {shared}"));
    }
    let flags = field("flags");
    let has = |f: &str| flags.split_whitespace().any(|x| x == f);
    let good: Vec<&str> = [("sse4_2", "SSE 4.2"), ("avx", "AVX"), ("avx2", "AVX2"), ("avx512f", "AVX-512"), ("fma", "FMA"), ("aes", "AES"), ("sha_ni", "SHA")]
        .iter().filter(|(f, _)| has(f)).map(|(_, n)| *n).collect();
    p.add("Instructions", good.join(", "));
    p.add("Virtual machines", if has("vmx") { "VT-x" } else if has("svm") { "AMD-V" } else { "" });
    p.add("Family, model", format!("{}, {}, {}", field("cpu family"), field("model"), field("stepping")));
    p.add("Microcode", field("microcode"));
    vec![p]
}

/// The memory modules from the PC's own table (SMBIOS, type 17).
pub fn modules(table: &[u8]) -> Vec<Part> {
    let mut out = Vec::new();
    let mut at = 0;
    while at + 4 <= table.len() {
        let (kind, len) = (table[at], usize::from(table[at + 1]));
        if len < 4 || at + len > table.len() {
            break;
        }
        let s = &table[at..at + len];
        // its texts follow, each ended by a zero, all by another
        let mut texts = Vec::new();
        let mut i = at + len;
        while i < table.len() && table[i] != 0 {
            let end = table[i..].iter().position(|b| *b == 0).map_or(table.len(), |n| i + n);
            texts.push(String::from_utf8_lossy(&table[i..end]).trim().to_string());
            i = end + 1;
        }
        let next = if texts.is_empty() { at + len + 2 } else { i + 1 };
        let word = |o: usize| s.get(o..o + 2).map_or(0, |b| u16::from_le_bytes([b[0], b[1]]));
        let text = |o: usize| s.get(o).and_then(|n| usize::from(*n).checked_sub(1)).and_then(|n| texts.get(n)).cloned().unwrap_or_default();
        if kind == 17 {
            let size = match word(0x0C) {
                0 | 0xFFFF => 0,
                0x7FFF => u64::from(word(0x1C)) | u64::from(word(0x1E)) << 16,
                n if n & 0x8000 != 0 => 0,          // kilobytes: nothing of today
                n => n.into(),
            };
            let slot = text(0x10);
            if size == 0 {
                let mut p = Part::new(slot);
                p.state = "empty".into();
                out.push(p);
            } else {
                let sort = match s.get(0x12) {
                    Some(0x18) => "DDR3", Some(0x1A) => "DDR4", Some(0x1B) => "LPDDR", Some(0x1C) => "LPDDR2", Some(0x1D) => "LPDDR3",
                    Some(0x1E) => "LPDDR4", Some(0x22) => "DDR5", Some(0x23) => "LPDDR5", Some(0x13) => "DDR2", _ => "",
                };
                let mut p = Part::new(format!("{} {sort}", human_bytes(size << 20)).trim());
                p.state = slot.clone();
                p.add("Slot", [slot, text(0x11)].iter().filter(|s| !s.is_empty()).cloned().collect::<Vec<_>>().join(", "));
                let (rated, now) = (word(0x15), word(0x20));
                if now > 0 || rated > 0 {
                    p.add("Speed", if now == 0 || now == rated { format!("{rated} MT/s") } else { format!("{now} MT/s (made for {rated})") });
                }
                p.add("Maker", text(0x17));
                p.add("Part number", text(0x1A));
                out.push(p);
            }
        }
        if kind == 127 {
            break;
        }
        at = next;
    }
    out
}

fn memory(sys: &Path) -> Vec<Part> {
    let info = read(proc_dir().join("meminfo"));
    let kb = |k: &str| info.lines().find_map(|l| l.strip_prefix(k)?.split_whitespace().next()?.parse::<u64>().ok()).unwrap_or(0) << 10;
    let mut p = Part::new("All memory");
    p.add("For programs", human_bytes(kb("MemTotal:")));
    p.add("Free now", human_bytes(kb("MemAvailable:")));
    if kb("SwapTotal:") > 0 {
        p.add("Swap", format!("{} of {} in use", human_bytes(kb("SwapTotal:") - kb("SwapFree:")), human_bytes(kb("SwapTotal:"))));
    }
    let mut out = vec![p];
    out.extend(modules(&fs::read(sys.join("firmware/dmi/tables/DMI")).unwrap_or_default()));
    out
}

fn sound(sys: &Path, log: &Log) -> Vec<Part> {
    let mut out = pci_of(sys, log, &["0401", "0403"]);
    for c in dir(sys.join("class/sound")) {
        let n = name(&c);
        if !n.strip_prefix("card").is_some_and(|k| k.bytes().all(|b| b.is_ascii_digit())) {
            continue;
        }
        let asound = proc_dir().join("asound").join(&n);
        let mut p = Part::new(format!("Sound card {}", read(c.join("id"))));
        p.add("Driver", link(c.join("device/driver")));
        for f in dir(&asound).iter().filter(|f| name(f).starts_with("codec#")) {
            p.add("Chip", read(f).lines().next().unwrap_or("").trim_start_matches("Codec:"));
        }
        for f in dir(&asound).iter().filter(|f| name(f).starts_with("pcm")) {
            let what = read(f.join("info"));
            let id = what.lines().find_map(|l| l.strip_prefix("id: ")).unwrap_or("");
            p.add(if name(f).ends_with('c') { "Records from" } else { "Plays to" }, id);
        }
        out.push(p);
    }
    out
}

fn storage(sys: &Path, log: &Log) -> Vec<Part> {
    let mut out = Vec::new();
    for b in dir(sys.join("block")) {
        let n = name(&b);
        if ["loop", "ram", "zram", "dm-", "md"].iter().any(|p| n.starts_with(p)) {
            continue;
        }
        let sectors = number(b.join("size")).unwrap_or(0);
        let disc = n.starts_with("sr");
        if sectors == 0 && !disc {
            continue;               // a card reader without a card
        }
        let model = [read(b.join("device/vendor")), read(b.join("device/model"))].iter()
            .filter(|s| !s.is_empty() && !s.starts_with("0x") && *s != "ATA").cloned().collect::<Vec<_>>().join(" ");
        let mut p = Part::new(if model.is_empty() { n.clone() } else { model });
        let way = fs::canonicalize(&b).map(|p| p.to_string_lossy().into_owned()).unwrap_or_default();
        let usb = way.contains("/usb");
        p.add("Kind", if disc { "CD or DVD drive" } else if usb { "USB disk" } else if n.starts_with("nvme") { "NVMe SSD" }
              else if n.starts_with("mmcblk") { "memory card" } else if read(b.join("queue/rotational")) == "1" { "hard disk" } else { "SSD" });
        if !disc {
            p.add("Size", human_bytes(sectors * 512));
        }
        if !disc && !usb && read(b.join("removable")) != "1" {
            if let Some(h) = crate::hardware::health(&n) {
                if h == crate::hardware::FAILING {
                    p.state = "!about to fail".into();
                }
                p.add("Health", h);
            }
        }
        for part in dir(&b).iter().filter(|q| q.join("partition").exists()) {
            p.add("Partition", format!("{}, {}", name(part), human_bytes(number(part.join("size")).unwrap_or(0) * 512)));
        }
        let firmware = read(b.join("device/firmware_rev"));
        p.add("Firmware", if firmware.is_empty() { read(b.join("device/rev")) } else { firmware });
        p.add("In Linux", format!("/dev/{n}"));
        with_log(&mut p, log, &n);
        out.push(p);
    }
    out
}

fn network(sys: &Path, log: &Log) -> Vec<Part> {
    let mut out = Vec::new();
    let mut named = Vec::new();
    for i in dir(sys.join("class/net")) {
        let dev = i.join("device");
        if !dev.exists() {
            continue;               // made by software
        }
        let wifi = i.join("wireless").exists() || i.join("phy80211").exists();
        let real = fs::canonicalize(&dev).unwrap_or_else(|_| dev.clone());
        let known = if dev.join("vendor").exists() { pci_name(&dev) }
            else { real.parent().and_then(crate::realhw::usb_name).unwrap_or_else(|| name(&i)) };
        let mut p = Part::new(known);
        p.add("Kind", if wifi { "Wi-Fi" } else { "Ethernet" });
        let up = read(i.join("carrier")) == "1";
        p.state = if up { "connected".into() } else { String::new() };
        p.add("State", if up { "connected" } else { "not connected" });
        if up && !wifi {
            p.add("Speed", number(i.join("speed")).map(|s| if s >= 1000 { format!("{} Gbit/s", s as f64 / 1000.0) } else { format!("{s} Mbit/s") }).unwrap_or_default());
        }
        p.add("Hardware address", read(i.join("address")));
        p.add("Driver", link(dev.join("driver")));
        p.add("In Linux", name(&i));
        with_log(&mut p, log, &name(&real));
        named.push(name(&real));
        out.push(p);
    }
    // cards that no driver took have no name in Linux
    out.extend(pci_of(sys, log, &["02", "0d11"]).into_iter()
        .filter(|p| !p.state.is_empty() && !p.details.iter().any(|(l, v)| *l == "Address" && named.contains(v))));
    for b in dir(sys.join("class/bluetooth")) {
        if name(&b).contains(':') {
            continue;               // a connection, not an adapter
        }
        let real = fs::canonicalize(b.join("device")).unwrap_or_default();
        let known = real.parent().and_then(crate::realhw::usb_name);
        let mut p = Part::new(known.unwrap_or_else(|| "Bluetooth".into()));
        p.add("Kind", "Bluetooth");
        p.add("Driver", link(b.join("device/driver")));
        p.add("In Linux", name(&b));
        with_log(&mut p, log, &name(&b));
        out.push(p);
    }
    out
}

fn usb(sys: &Path, log: &Log) -> Vec<Part> {
    let mut out = Vec::new();
    for d in dir(sys.join("bus/usb/devices")) {
        let n = name(&d);
        if n.contains(':') || !d.join("idVendor").exists() {
            continue;
        }
        let hub = read(d.join("bDeviceClass")) == "09";
        let root = n.starts_with("usb");
        let mut p = Part::new(crate::realhw::usb_name(&d).unwrap_or_else(|| "USB device".into()));
        p.add("Kind", if root { "the PC's own ports" } else if hub { "hub" } else { "device" });
        p.add("Speed", match read(d.join("speed")).as_str() {
            "1.5" => "1.5 Mbit/s (USB 1, low)".into(), "12" => "12 Mbit/s (USB 1)".into(), "480" => "480 Mbit/s (USB 2)".into(),
            "" => String::new(),
            s => s.parse::<u32>().map_or(String::new(), |m| format!("{} Gbit/s (USB 3 or later)", m / 1000)),
        });
        let interfaces: Vec<PathBuf> = dir(&d).into_iter().filter(|i| i.join("bInterfaceClass").exists()).collect();
        let mut drivers: Vec<String> = interfaces.iter().map(|i| link(i.join("driver"))).filter(|s| !s.is_empty()).collect();
        drivers.sort();
        drivers.dedup();
        // programs drive some kinds themselves: printers, scanners, readers
        let by_itself = interfaces.iter().any(|i| matches!(read(i.join("bInterfaceClass")).as_str(), "07" | "06" | "0b" | "fe" | "ff"));
        if drivers.is_empty() && !hub && !interfaces.is_empty() && !by_itself {
            p.state = "!no driver".into();
        }
        p.add("Driver", if drivers.is_empty() { if by_itself { "none (programs use it directly)".into() } else { "none".to_string() } } else { drivers.join(", ") });
        if !root {
            p.add("Takes up to", read(d.join("bMaxPower")));
            p.add("Serial number", read(d.join("serial")));
        }
        p.add("Number", format!("{}:{}", read(d.join("idVendor")), read(d.join("idProduct"))));
        p.add("Address", n.clone());
        with_log(&mut p, log, &n);
        out.push(p);
    }
    out
}

/// /proc/bus/input/devices: what can be typed on, pointed or played with.
fn input() -> Vec<Part> {
    let text = read(proc_dir().join("bus/input/devices"));
    let mut out = Vec::new();
    for block in text.split("\n\n") {
        let get = |k: &str| block.lines().find_map(|l| l.strip_prefix(k)).unwrap_or("").trim();
        let n = get("N: Name=").trim_matches('"');
        if n.is_empty() {
            continue;
        }
        let handlers = get("H: Handlers=");
        let has = |h: &str| handlers.split_whitespace().any(|x| x.starts_with(h));
        let kind = if has("js") { "game controller" } else if has("mouse") { "mouse, touchpad or tablet" } else if has("sysrq") || has("leds") { "keyboard" }
                   else { "buttons and switches" };
        let mut p = Part::new(n);
        p.add("Kind", kind);
        let ids = get("I: ");
        let id = |k: &str| ids.split_whitespace().find_map(|x| x.strip_prefix(k)).unwrap_or("").to_string();
        p.add("Connected by", match id("Bus=").as_str() { "0003" => "USB", "0005" => "Bluetooth", "0011" => "the keyboard controller", "0018" => "I2C", "0019" => "the PC itself", "001c" | "001d" => "the mainboard", "0006" => "software", _ => "" });
        p.add("Number", format!("{}:{}", id("Vendor="), id("Product=")));
        p.add("In Linux", handlers);
        out.push(p);
    }
    out
}

fn power(sys: &Path) -> Vec<Part> {
    let mut out = Vec::new();
    for s in dir(sys.join("class/power_supply")) {
        let kind = read(s.join("type"));
        let battery = kind == "Battery";
        let called = [read(s.join("manufacturer")), read(s.join("model_name"))].iter().filter(|x| !x.is_empty()).cloned().collect::<Vec<_>>().join(" ");
        let mut p = Part::new(if !called.is_empty() { called } else if battery { "Battery".into() } else { "Power adapter".to_string() });
        if battery {
            let charge = read(s.join("capacity"));
            p.state = if charge.is_empty() { String::new() } else { format!("{charge} %") };
            p.add("State", read(s.join("status")));
            let micro = |k: &str| number(s.join(k)).map(|v| v as f64 / 1e6);
            // energy in watt-hours, or charge at the voltage it is made for
            let volt = micro("voltage_min_design").or_else(|| micro("voltage_now"));
            let energy = |k: &str| micro(&format!("energy_{k}")).or_else(|| Some(micro(&format!("charge_{k}"))? * volt?));
            if let (Some(full), Some(design)) = (energy("full"), energy("full_design")) {
                p.add("Full, it holds", format!("{full:.1} Wh of {design:.1} when new ({:.0} %)", 100.0 * full / design.max(0.01)));
            }
            if let Some(w) = micro("power_now").or_else(|| Some(micro("current_now")? * micro("voltage_now")?)) {
                p.add("Power now", format!("{w:.1} W"));
            }
            p.add("Times charged", number(s.join("cycle_count")).filter(|n| *n > 0).map(|n| n.to_string()).unwrap_or_default());
            p.add("Made of", read(s.join("technology")));
        } else {
            let on = read(s.join("online")) != "0";
            p.state = if on { "connected".into() } else { String::new() };
            p.add("State", if on { "connected" } else { "not connected" });
        }
        out.push(p);
    }
    out
}

fn sensors(sys: &Path) -> Vec<Part> {
    let mut out = Vec::new();
    for h in dir(sys.join("class/hwmon")) {
        let chip = read(h.join("name"));
        let mut p = Part::new(match chip.as_str() {
            "coretemp" | "k10temp" | "zenpower" => "Processor".to_string(),
            "amdgpu" | "nouveau" | "i915" | "xe" => "Graphics".into(),
            "nvme" => format!("NVMe disk {}", read(h.join("device/model"))),
            "drivetemp" => format!("Disk {}", read(h.join("device/model"))),
            "acpitz" => "Mainboard".into(),
            "iwlwifi_1" | "mt7921_phy0" | "mt7925_phy0" => "Wi-Fi".into(),
            _ => chip.clone(),
        });
        let mut hottest = 0;
        for f in dir(&h) {
            let n = name(&f);
            let Some(stem) = n.strip_suffix("_input") else { continue };
            let Ok(v) = read(&f).parse::<i64>() else { continue };
            let label = read(h.join(format!("{stem}_label")));
            let number: String = stem.chars().filter(char::is_ascii_digit).collect();
            let (what, text) = match stem.trim_end_matches(|c: char| c.is_ascii_digit()) {
                "temp" if (-40_000..200_000).contains(&v) => {
                    hottest = hottest.max(v);
                    let limit = crate::backstage::number(h.join(format!("{stem}_crit"))).filter(|c| (1..200_000).contains(c)).map_or(String::new(), |c| format!(" (at most {})", c / 1000));
                    ("Temperature", format!("{} \u{b0}C{limit}", v / 1000))
                }
                "fan" => ("Fan", if v == 0 { "stands still".into() } else { format!("{v} turns a minute") }),
                "in" => ("Voltage", format!("{:.2} V", v as f64 / 1000.0)),
                "power" => ("Power", format!("{:.1} W", v as f64 / 1e6)),
                _ => continue,
            };
            p.add(what, format!("{}: {text}", if label.is_empty() { number } else { label }));
        }
        if hottest > 0 {
            p.state = format!("{} \u{b0}C", hottest / 1000);
        }
        p.add("Sensor chip", chip);
        if p.details.len() > 1 {
            out.push(p);
        }
    }
    out
}

fn overview(sys: &Path, log: &Log) -> Vec<Part> {
    let mut pc = Part::new("This PC");
    for l in crate::hardware::about(sys) {
        if let Some((k, v)) = l.split_once('\t') {
            // the label is one of a few words the program knows
            pc.details.push((match k {
                "Computer" => "Computer", "Processor" => "Processor", "Memory" => "Memory", "Graphics" => "Graphics", "Display" => "Display",
                "Storage" => "Storage", "Network" => "Network", "Battery" => "Battery", "Firmware" => "Firmware", "EncoreOS" => "EncoreOS",
                "Linux kernel" => "Linux kernel", _ => "Other",
            }, v.to_string()));
        }
    }
    let mut out = vec![pc];
    // what needs looking after, wherever it is
    out.extend([pci(sys, log), usb(sys, log), storage(sys, log)].into_iter().flatten().filter(|p| p.state.starts_with('!')));
    out
}

pub fn group(sys: &Path, which: usize) -> Vec<Part> {
    let log = Log::now();
    match which {
        0 => overview(sys, &log),
        1 => processor(sys),
        2 => memory(sys),
        3 => graphics(sys, &log),
        4 => sound(sys, &log),
        5 => storage(sys, &log),
        6 => network(sys, &log),
        7 => usb(sys, &log),
        8 => pci(sys, &log),
        9 => input(),
        10 => power(sys),
        11 => sensors(sys),
        _ => Vec::new(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    struct Tree(PathBuf);
    impl Tree {
        fn new(n: &str) -> Tree {
            let d = std::env::temp_dir().join(format!("backstage-{n}-{}", std::process::id()));
            let _ = fs::remove_dir_all(&d);
            Tree(d)
        }
        fn put(&self, path: &str, text: &str) {
            let p = self.0.join(path);
            fs::create_dir_all(p.parent().unwrap()).unwrap();
            fs::write(p, text).unwrap();
        }
        fn link(&self, path: &str, to: &str) {
            let p = self.0.join(path);
            fs::create_dir_all(p.parent().unwrap()).unwrap();
            std::os::unix::fs::symlink(to, p).unwrap();
        }
    }
    impl Drop for Tree {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }
    fn detail<'a>(p: &'a Part, label: &str) -> &'a str {
        p.details.iter().find(|(l, _)| *l == label).map_or("", |(_, v)| v)
    }

    #[test]
    fn drivers_and_trouble() {
        let t = Tree::new("pci");
        for (a, class, driver) in [("0000:00:00.0", "0x060000", ""), ("0000:00:02.0", "0x030000", "i915"), ("0000:03:00.0", "0x020000", ""), ("0000:05:00.0", "0x028000", "mt7921e"), ("0000:06:00.0", "0x0c0330", "vfio-pci")] {
            let d = format!("bus/pci/devices/{a}");
            t.put(&format!("{d}/class"), class);
            t.put(&format!("{d}/vendor"), "0x8086");
            t.put(&format!("{d}/device"), "0x1234");
            if !driver.is_empty() { t.link(&format!("{d}/driver"), &format!("../../drivers/{driver}")); }
        }
        t.put("bus/pci/devices/0000:05:00.0/current_link_speed", "5.0 GT/s PCIe");
        t.put("bus/pci/devices/0000:05:00.0/current_link_width", "1");
        t.put("bus/pci/devices/0000:05:00.0/max_link_speed", "8.0 GT/s PCIe");
        t.put("bus/pci/devices/0000:05:00.0/max_link_width", "1");
        let log = Log("<4>[    3.1] mt7921e 0000:05:00.0: Direct firmware load for mediatek/x.bin failed with error -2\n\
                       <6>[    3.2] i915 0000:00:02.0: fine\n<3>[    4.0] usb 1-10: device not accepting address\n".into());
        let all = pci(&t.0, &log);
        let states: Vec<&str> = all.iter().map(|p| p.state.as_str()).collect();
        assert_eq!(states, ["", "", "!no driver", "!firmware not found", "given to Mac OS"]);
        assert_eq!(detail(&all[3], "Firmware missing"), "mediatek/x.bin");
        assert_eq!(detail(&all[3], "Connection"), "5.0 GT/s, 1 lane (up to 8.0 GT/s, 1 lane)");
        assert_eq!(detail(&all[1], "The kernel says"), "");
        assert!(log.about("1-1").is_empty() && log.about("1-10").len() == 1);
        let text = lines(&all);
        assert!(text[0].starts_with('*') && text.contains(&"Kind\tHost bridge".to_string()));
    }

    #[test]
    fn displays() {
        let mut e = vec![0, 255, 255, 255, 255, 255, 255, 0, 0x10, 0xAC, 1, 2, 0, 0, 0, 0, 10, 31, 1, 4, 0, 60, 34];
        e.resize(128, 0);
        e[72..90].copy_from_slice(b"\0\0\0\xFC\0DELL U2723\n  ");
        assert_eq!(edid(&e), Some(("DELL U2723".into(), "maker DEL, 27.2 inches, made in 2021".into())));
        assert_eq!(edid(&e[..100]), None);
    }

    #[test]
    fn memory_modules() {
        let mut s = vec![17u8, 0x28, 0, 0];
        s.resize(0x28, 0);
        s[0x0C..0x0E].copy_from_slice(&16384u16.to_le_bytes());
        s[0x10] = 1;
        s[0x12] = 0x22;
        s[0x15..0x17].copy_from_slice(&5600u16.to_le_bytes());
        s[0x17] = 2;
        s[0x1A] = 3;
        s[0x20..0x22].copy_from_slice(&4800u16.to_le_bytes());
        let mut table = s.clone();
        table.extend_from_slice(b"DIMM 1\0Kingston\0KF556\0\0");
        s[0x0C] = 0; s[0x0D] = 0;
        table.extend_from_slice(&s);
        table.extend_from_slice(b"DIMM 2\0\0");
        table.extend_from_slice(&[127, 4, 0, 0, 0, 0]);
        let m = modules(&table);
        assert_eq!((m[0].name.as_str(), detail(&m[0], "Speed"), detail(&m[0], "Maker")), ("16 GB DDR5", "4800 MT/s (made for 5600)", "Kingston"));
        assert_eq!((m[1].name.as_str(), m[1].state.as_str(), m.len()), ("DIMM 2", "empty", 2));
        for n in 0..table.len() { modules(&table[..n]); }
    }

    #[test]
    fn usb_power_and_sensors() {
        let t = Tree::new("usb");
        for (n, class) in [("1-2", "03"), ("1-3", "07"), ("1-4", "0e")] {
            t.put(&format!("bus/usb/devices/{n}/idVendor"), "1234");
            t.put(&format!("bus/usb/devices/{n}/idProduct"), "0001");
            t.put(&format!("bus/usb/devices/{n}/speed"), "480");
            t.put(&format!("bus/usb/devices/{n}/{n}:1.0/bInterfaceClass"), class);
        }
        t.link("bus/usb/devices/1-2/1-2:1.0/driver", "../usbhid");
        let u = usb(&t.0, &Log(String::new()));
        assert_eq!(u.iter().map(|p| p.state.as_str()).collect::<Vec<_>>(), ["", "", "!no driver"]);
        assert_eq!(detail(&u[0], "Driver"), "usbhid");
        t.put("class/power_supply/BAT0/type", "Battery");
        t.put("class/power_supply/BAT0/capacity", "80");
        t.put("class/power_supply/BAT0/charge_full", "4000000");
        t.put("class/power_supply/BAT0/charge_full_design", "5000000");
        t.put("class/power_supply/BAT0/voltage_min_design", "10000000");
        let b = power(&t.0);
        assert_eq!((b[0].state.as_str(), detail(&b[0], "Full, it holds")), ("80 %", "40.0 Wh of 50.0 when new (80 %)"));
        t.put("class/hwmon/hwmon0/name", "k10temp");
        t.put("class/hwmon/hwmon0/temp1_input", "45250");
        t.put("class/hwmon/hwmon0/temp1_label", "Tctl");
        t.put("class/hwmon/hwmon1/name", "empty");
        let s = sensors(&t.0);
        assert_eq!((s.len(), s[0].state.as_str(), detail(&s[0], "Temperature")), (1, "45 \u{b0}C", "Tctl: 45 \u{b0}C"));
    }
}
