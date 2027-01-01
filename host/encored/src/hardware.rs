// SPDX-License-Identifier: GPL-2.0-or-later
//! The PC's real hardware and how busy it is, for "About EncoreOS" and
//! "PC Monitor" in Mac OS (owner request, 2026-12-19): Mac OS only sees
//! the emulated Mac, so these come from Linux.
//!
//! `about()`: "Label\tValue" lines (computer, processor, memory, graphics,
//! storage, network, firmware, versions). `sample()`: one reading of CPU
//! use (overall and per core), memory, network and disk throughput,
//! temperature and the busiest processes, computed as differences from
//! the previous reading (so the first call after start reports 0 %).
//! Everything is read from /proc and /sys (ENCORED_PROC / ENCORED_SYSFS
//! point elsewhere in tests).

use std::collections::HashMap;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::Mutex;
use std::time::Instant;

pub(crate) fn read(p: impl AsRef<Path>) -> String {
    fs::read_to_string(p).map(|s| s.trim().to_string()).unwrap_or_default()
}

pub(crate) fn proc_dir() -> PathBuf {
    std::env::var_os("ENCORED_PROC").map(PathBuf::from).unwrap_or_else(|| PathBuf::from("/proc"))
}

pub(crate) fn human_bytes(n: u64) -> String {
    const G: f64 = 1024.0 * 1024.0 * 1024.0;
    let f = n as f64;
    if f >= 1000.0 * G {
        format!("{:.1} TB", f / (1024.0 * G))
    } else if f >= G {
        format!("{:.0} GB", f / G)
    } else {
        format!("{} MB", n / (1024 * 1024))
    }
}

/// Names for PCI vendors seen in PCs (graphics, network); the device
/// itself is named by its kernel driver when pci.ids is not installed.
fn vendor_name(id: &str) -> &'static str {
    match id.trim_start_matches("0x") {
        "8086" => "Intel",
        "1002" => "AMD",
        "10de" => "NVIDIA",
        "14e4" => "Broadcom",
        "10ec" => "Realtek",
        "14c3" => "MediaTek",
        "168c" | "17cb" => "Qualcomm",
        "1af4" => "Red Hat (virtual)",
        "1234" => "QEMU",
        "15ad" => "VMware",
        "80ee" => "VirtualBox",
        _ => "",
    }
}

/// pci.ids lookup ("vendor device" → name), when the file is present
pub(crate) fn pci_name(dev: &Path) -> String {
    let v = read(dev.join("vendor"));
    let d = read(dev.join("device"));
    let (v, d) = (v.trim_start_matches("0x").to_string(), d.trim_start_matches("0x").to_string());
    for ids in ["/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids"] {
        let Ok(text) = fs::read_to_string(ids) else { continue };
        let mut vname = String::new();
        for line in text.lines() {
            // get, not an index: names in the file are not all ASCII
            if !line.starts_with('\t') && line.get(..4).is_some_and(|x| x.eq_ignore_ascii_case(&v)) {
                vname = line.get(6..).unwrap_or("").trim().to_string();
            } else if !vname.is_empty() && line.starts_with('\t') && !line.starts_with("\t\t") {
                if line.get(1..5).is_some_and(|x| x.eq_ignore_ascii_case(&d)) {
                    return format!("{} {}", short_vendor(&vname), line.get(7..).unwrap_or("").trim());
                }
            } else if !vname.is_empty() && !line.starts_with('\t') {
                break;
            }
        }
    }
    let driver = fs::read_link(dev.join("driver"))
        .ok()
        .and_then(|p| p.file_name().map(|n| n.to_string_lossy().into_owned()))
        .unwrap_or_default();
    let vn = vendor_name(&v);
    match (vn.is_empty(), driver.is_empty()) {
        (false, false) => format!("{vn} ({driver})"),
        (false, true) => format!("{vn} device {d}"),
        (true, false) => driver,
        _ => format!("{v}:{d}"),
    }
}

fn short_vendor(v: &str) -> &str {
    if v.contains("Intel") { "Intel" }
    else if v.contains("Advanced Micro Devices") || v.contains("AMD") { "AMD" }
    else if v.contains("NVIDIA") { "NVIDIA" }
    else if v.contains("Realtek") { "Realtek" }
    else if v.contains("MEDIATEK") || v.contains("MediaTek") { "MediaTek" }
    else if v.contains("Qualcomm") { "Qualcomm" }
    else if v.contains("Broadcom") { "Broadcom" }
    else { v }
}

/// The PC as people know it: "Label\tValue" lines, most important first.
/// What a disk says about itself (smartmontools). A disk that sleeps is let
/// sleep.
fn smartctl(name: &str) -> Option<String> {
    let prog = std::env::var_os("ENCORED_SMARTCTL").unwrap_or("smartctl".into());
    let o = std::process::Command::new(prog).args(["-H", "-A", "-n", "standby"]).arg(format!("/dev/{name}"))
        .stdin(std::process::Stdio::null()).stderr(std::process::Stdio::null()).output().ok()?;
    Some(String::from_utf8_lossy(&o.stdout).into_owned())
}

/// The state of a disk in a few words; None when it does not say.
fn disk_health(text: &str) -> Option<String> {
    let verdict = text.lines().find_map(|l| {
        l.strip_prefix("SMART overall-health self-assessment test result:").or_else(|| l.strip_prefix("SMART Health Status:"))
    })?.trim();
    if !verdict.starts_with("PASSED") && verdict != "OK" {
        return Some(FAILING.into());
    }
    // NVMe: "Percentage Used: 3%", "Media and Data Integrity Errors: 0"
    let field = |name: &str| -> Option<u64> {
        let l = text.lines().find_map(|l| l.strip_prefix(name))?;
        l.trim().trim_end_matches('%').replace(',', "").parse().ok()
    };
    // ATA: "197 Current_Pending_Sector 0x0012 100 100 000 Old_age Always - 0"
    let raw = |id: &str| -> u64 {
        text.lines().filter_map(|l| {
            let mut w = l.split_whitespace();
            (w.next() == Some(id)).then(|| w.nth(8)).flatten()?.parse().ok()
        }).next().unwrap_or(0)
    };
    let bad = field("Media and Data Integrity Errors:").unwrap_or_else(|| raw("5") + raw("197") + raw("198"));
    let mut s = match bad {
        0 => "healthy".to_string(),
        1 => "1 damaged place".into(),
        n => format!("{n} damaged places"),
    };
    if let Some(used) = field("Percentage Used:") {
        s.push_str(&format!(", {used} % worn"));
    }
    Some(s)
}

/// The state of the disk /dev/NAME, asked from it.
pub(crate) fn health(name: &str) -> Option<String> {
    disk_health(&smartctl(name)?)
}

struct Disk {
    model: String,
    sectors: u64,
    kind: &'static str,
    health: Option<String>,
}

/// The PC's disks of a gigabyte and more.
fn disks(sys: &Path) -> Vec<Disk> {
    let mut out = Vec::new();
    let Ok(rd) = fs::read_dir(sys.join("block")) else { return out };
    let mut names: Vec<_> = rd.flatten().map(|e| e.file_name().to_string_lossy().into_owned()).collect();
    names.sort();
    for n in names {
        if ["loop", "ram", "zram", "sr", "dm-", "md"].iter().any(|p| n.starts_with(p)) {
            continue;
        }
        let base = sys.join("block").join(&n);
        let sectors: u64 = read(base.join("size")).parse().unwrap_or(0);
        if sectors < 2 * 1024 * 1024 {
            continue;
        }
        let model = read(base.join("device/model"));
        let removable = read(base.join("removable")) == "1";
        let kind = if n.starts_with("nvme") { "NVMe SSD" } else if removable { "removable" }
            else if read(base.join("queue/rotational")) == "1" { "hard disk" } else { "SSD" };
        // a disk behind USB may answer slowly or not at all: not asked
        let usb = fs::canonicalize(&base).is_ok_and(|p| p.to_string_lossy().contains("/usb"));
        let health = if removable || usb { None } else { smartctl(&n).and_then(|t| disk_health(&t)) };
        out.push(Disk { model: if model.is_empty() { n } else { model }, sectors, kind, health });
    }
    out
}

/// The disks that say themselves that they are about to fail.
pub fn failing(sys: &Path) -> Vec<String> {
    disks(sys).into_iter().filter(|d| d.health.as_deref() == Some(FAILING)).map(|d| d.model).collect()
}

pub(crate) const FAILING: &str = "FAILING: back it up now";

/// Model, cores and threads, top speed.
pub(crate) fn about_processor(sys: &Path) -> String {
    let cpuinfo = read(proc_dir().join("cpuinfo"));
    let model = cpuinfo
        .lines()
        .find(|l| l.starts_with("model name"))
        .and_then(|l| l.split(':').nth(1))
        .map(|s| s.split_whitespace().collect::<Vec<_>>().join(" "))
        .unwrap_or_else(|| "Unknown".into());
    let threads = cpuinfo.lines().filter(|l| l.starts_with("processor")).count();
    let mut cores: Vec<(String, String)> = Vec::new();
    let (mut phys, mut core) = (String::new(), String::new());
    for l in cpuinfo.lines() {
        if let Some(v) = l.strip_prefix("physical id") { phys = v.trim_start_matches([' ', '\t', ':']).into(); }
        if let Some(v) = l.strip_prefix("core id") { core = v.trim_start_matches([' ', '\t', ':']).into(); }
        if l.is_empty() && !core.is_empty() {
            if !cores.contains(&(phys.clone(), core.clone())) { cores.push((phys.clone(), core.clone())); }
            core.clear();
        }
    }
    let ncores = if cores.is_empty() { threads } else { cores.len() };
    let maxk: u64 = read(sys.join("devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq")).parse().unwrap_or(0);
    let speed = if maxk > 0 { format!(", up to {:.2} GHz", maxk as f64 / 1e6) } else { String::new() };
    let ct = if ncores != threads && threads > 0 {
        format!("{ncores} {}, {threads} threads", if ncores == 1 { "core" } else { "cores" })
    } else {
        format!("{threads} {}", if threads == 1 { "core" } else { "cores" })
    };
    format!("{model} ({ct}{speed})")
}

pub fn about(sys: &Path) -> Vec<String> {
    let mut out = Vec::new();
    let proc_ = proc_dir();
    let dmi = sys.join("class/dmi/id");
    let vendor = read(dmi.join("sys_vendor"));
    let product = read(dmi.join("product_name"));
    let version = read(dmi.join("product_version"));
    let mut computer = format!("{vendor} {product}").trim().to_string();
    if !version.is_empty() && !version.eq_ignore_ascii_case("none") && !computer.contains(&version)
        && version.len() < 24 && !version.to_lowercase().contains("to be filled")
    {
        computer = format!("{computer} ({version})");
    }
    if computer.is_empty() || computer.to_lowercase().contains("to be filled") {
        let board = format!("{} {}", read(dmi.join("board_vendor")), read(dmi.join("board_name")));
        computer = if board.trim().is_empty() { "PC".into() } else { board.trim().into() };
    }
    out.push(format!("Computer\t{computer}"));

    out.push(format!("Processor\t{}", about_processor(sys)));

    // memory
    let meminfo = read(proc_.join("meminfo"));
    let kb = |key: &str| -> u64 {
        meminfo.lines().find(|l| l.starts_with(key))
            .and_then(|l| l.split_whitespace().nth(1)).and_then(|v| v.parse().ok()).unwrap_or(0)
    };
    let total = kb("MemTotal:") * 1024;
    // memory as installed: round up to whole GB (the kernel reserves some)
    let gb = (total as f64 / (1024.0 * 1024.0 * 1024.0)).ceil() as u64;
    out.push(format!("Memory\t{gb} GB"));

    // graphics and network adapters on PCI
    let mut gpus = Vec::new();
    let mut nets = Vec::new();
    if let Ok(rd) = fs::read_dir(sys.join("bus/pci/devices")) {
        let mut devs: Vec<_> = rd.flatten().map(|e| e.path()).collect();
        devs.sort();
        for d in devs {
            let class = read(d.join("class"));
            if class.starts_with("0x0300") || class.starts_with("0x0302") || class.starts_with("0x0380") {
                gpus.push(pci_name(&d));
            } else if class.starts_with("0x0280") {
                nets.push(format!("{} (Wi-Fi)", pci_name(&d)));
            } else if class.starts_with("0x0200") {
                nets.push(format!("{} (Ethernet)", pci_name(&d)));
            }
        }
    }
    for g in &gpus {
        out.push(format!("Graphics\t{g}"));
    }
    // the display: the first connected connector and its preferred mode
    if let Ok(rd) = fs::read_dir(sys.join("class/drm")) {
        let mut conns: Vec<_> = rd.flatten().map(|e| e.path()).collect();
        conns.sort();
        for c in conns {
            if read(c.join("status")) == "connected" {
                if let Some(mode) = read(c.join("modes")).lines().next() {
                    let name = c.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
                    let kind = name.split('-').skip(1).take_while(|p| p.parse::<u32>().is_err())
                        .collect::<Vec<_>>().join("-");
                    let kind = if kind.starts_with("eDP") || kind.starts_with("LVDS") { "built-in".to_string() } else { kind };
                    out.push(format!("Display\t{mode} ({kind})"));
                    break;
                }
            }
        }
    }
    for d in disks(sys) {
        let state = d.health.map_or(String::new(), |s| format!(", {s}"));
        out.push(format!("Storage\t{}, {} ({}){state}", d.model, human_bytes(d.sectors * 512), d.kind));
    }
    for n in &nets {
        out.push(format!("Network\t{n}"));
    }
    // battery
    if let Ok(rd) = fs::read_dir(sys.join("class/power_supply")) {
        for e in rd.flatten() {
            let p = e.path();
            if read(p.join("type")) == "Battery" {
                let full: f64 = read(p.join("energy_full")).parse().unwrap_or(0.0);
                let design: f64 = read(p.join("energy_full_design")).parse().unwrap_or(0.0);
                let health = if full > 0.0 && design > 0.0 {
                    format!(", {:.0} % of its original capacity", 100.0 * full / design)
                } else { String::new() };
                let wh = if full > 0.0 { format!("{:.0} Wh", full / 1e6) } else { "present".into() };
                out.push(format!("Battery\t{wh}{health}"));
            }
        }
    }
    let fw = if !sys.join("firmware/efi").exists() {
        "BIOS (legacy)"
    } else {
        // the variable: four bytes of attributes, then 1 for on
        match fs::read(sys.join("firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c")) {
            Ok(v) if v.get(4) == Some(&1) => "UEFI, Secure Boot on",
            Ok(_) => "UEFI, Secure Boot off",
            Err(_) => "UEFI",
        }
    };
    let bios = format!("{} {}", read(dmi.join("bios_vendor")), read(dmi.join("bios_version")));
    out.push(format!("Firmware\t{fw}{}", if bios.trim().is_empty() { String::new() } else { format!(", {}", bios.trim()) }));
    let release = read("/etc/encoreos-release");
    out.push(format!("EncoreOS\t{}", if release.is_empty() { "development version".into() } else { release }));
    out.push(format!("Linux kernel\t{}", read(proc_.join("sys/kernel/osrelease"))));
    out
}

/// One busy-ness reading, as the previous one's difference.
pub struct Monitor {
    last: Mutex<Option<Snapshot>>,
}

#[derive(Clone)]
struct Snapshot {
    at: Instant,
    cpu: Vec<(u64, u64)>,           // (busy, total) jiffies: overall, then per core
    net: (u64, u64),                // rx, tx bytes (all real interfaces)
    disk: (u64, u64),               // read, written sectors (whole disks)
    procs: HashMap<u32, (String, u64, u32)>, // pid -> (name, utime+stime, parent)
}

pub struct Sample {
    pub cpu: u32,                   // overall, per mille
    pub cores: Vec<u32>,            // per mille each
    pub mem_used: u64,              // bytes
    pub mem_total: u64,
    pub net_rx: u64,                // bytes per second
    pub net_tx: u64,
    pub disk_read: u64,
    pub disk_write: u64,
    pub temp: u32,                  // tenths of a degree C, 0 = unknown
    pub uptime: u64,                // seconds
    pub procs: Vec<String>,         // "name\tcpu per mille\tmemory MB\tpid"
}

fn snapshot(sys: &Path) -> Snapshot {
    let proc_ = proc_dir();
    let stat = read(proc_.join("stat"));
    let mut cpu = Vec::new();
    for l in stat.lines().filter(|l| l.starts_with("cpu")) {
        let v: Vec<u64> = l.split_whitespace().skip(1).filter_map(|x| x.parse().ok()).collect();
        if v.len() < 4 { continue; }
        let idle = v[3] + v.get(4).copied().unwrap_or(0);
        let total: u64 = v.iter().take(8).sum();
        cpu.push((total - idle, total));
    }
    let mut net = (0, 0);
    for l in read(proc_.join("net/dev")).lines().skip(2) {
        let (name, rest) = match l.split_once(':') { Some(x) => x, None => continue };
        let name = name.trim();
        if name == "lo" || name.starts_with("veth") || name.starts_with("docker") || name.starts_with("br-") {
            continue;
        }
        let v: Vec<u64> = rest.split_whitespace().filter_map(|x| x.parse().ok()).collect();
        if v.len() >= 9 { net.0 += v[0]; net.1 += v[8]; }
    }
    let mut disk = (0, 0);
    for l in read(proc_.join("diskstats")).lines() {
        let f: Vec<&str> = l.split_whitespace().collect();
        if f.len() < 10 { continue; }
        let n = f[2];
        // whole disks only (sda, nvme0n1, vda, mmcblk0), not partitions
        let whole = sys.join("block").join(n).exists();
        if !whole || n.starts_with("loop") || n.starts_with("ram") || n.starts_with("zram") || n.starts_with("dm-") {
            continue;
        }
        disk.0 += f[5].parse::<u64>().unwrap_or(0);
        disk.1 += f[9].parse::<u64>().unwrap_or(0);
    }
    let mut procs = HashMap::new();
    if let Ok(rd) = fs::read_dir(&proc_) {
        for e in rd.flatten() {
            let Ok(pid) = e.file_name().to_string_lossy().parse::<u32>() else { continue };
            let s = read(e.path().join("stat"));
            let (Some(a), Some(b)) = (s.find('('), s.rfind(')')) else { continue };
            let name = s[a + 1..b].to_string();
            let f: Vec<&str> = s[b + 1..].split_whitespace().collect();
            if f.len() < 13 { continue; }
            let t = f[11].parse::<u64>().unwrap_or(0) + f[12].parse::<u64>().unwrap_or(0);
            procs.insert(pid, (name, t, f[1].parse().unwrap_or(0)));
        }
    }
    Snapshot { at: Instant::now(), cpu, net, disk, procs }
}

fn temperature(sys: &Path) -> u32 {
    // the CPU package sensor if there is one, else the hottest thermal zone
    let mut best = 0u32;
    if let Ok(rd) = fs::read_dir(sys.join("class/hwmon")) {
        for e in rd.flatten() {
            let name = read(e.path().join("name"));
            if matches!(name.as_str(), "coretemp" | "k10temp" | "zenpower" | "cpu_thermal") {
                let t: u32 = read(e.path().join("temp1_input")).parse().unwrap_or(0);
                if t > 0 { return t / 100; }
            }
        }
    }
    if let Ok(rd) = fs::read_dir(sys.join("class/thermal")) {
        for e in rd.flatten() {
            let t: u32 = read(e.path().join("temp")).parse().unwrap_or(0);
            if t / 100 > best && t < 150_000 { best = t / 100; }
        }
    }
    best
}

impl Monitor {
    pub fn new() -> Monitor {
        Monitor { last: Mutex::new(None) }
    }

    /// `app_name`: what a Linux app is called, from its desktop ID.
    pub fn sample(&self, sys: &Path, app_name: &dyn Fn(&str) -> String) -> Sample {
        let now = snapshot(sys);
        let mut g = self.last.lock().unwrap();
        let prev = g.clone().unwrap_or_else(|| now.clone());
        let secs = now.at.duration_since(prev.at).as_secs_f64().max(0.001);
        let pm = |(b1, t1): (u64, u64), (b0, t0): (u64, u64)| -> u32 {
            let dt = t1.saturating_sub(t0);
            if dt == 0 { 0 } else { (1000 * b1.saturating_sub(b0) / dt).min(1000) as u32 }
        };
        let cpu = pm(now.cpu.first().copied().unwrap_or((0, 0)), prev.cpu.first().copied().unwrap_or((0, 0)));
        let cores = now.cpu.iter().skip(1).enumerate()
            .map(|(i, c)| pm(*c, prev.cpu.get(i + 1).copied().unwrap_or(*c)))
            .collect();
        let rate = |a: u64, b: u64| (a.saturating_sub(b) as f64 / secs) as u64;
        // processes: share of one whole PC (all cores) since the last reading
        let total_jiffies = now.cpu.first().map(|c| c.1).unwrap_or(0)
            .saturating_sub(prev.cpu.first().map(|c| c.1).unwrap_or(0)).max(1);
        let proc_ = proc_dir();
        let apps = linux_apps(&proc_, &now.procs);
        // a Linux app's processes are one line: "Firefox (9 processes)"
        struct Line { pid: u32, name: String, jiffies: u64, own: u64, shared: u64, n: u32, app: bool }
        let mut lines: HashMap<String, Line> = HashMap::new();
        for (pid, (name, t, _)) in &now.procs {
            // programs only: kernel threads have no memory of their own
            let pages: Vec<u64> = read(proc_.join(pid.to_string()).join("statm"))
                .split_whitespace().skip(1).take(2).filter_map(|v| v.parse().ok()).collect();
            let (rss, shared) = (pages.first().copied().unwrap_or(0), pages.get(1).copied().unwrap_or(0));
            if rss == 0 { continue; }
            let dt = t.saturating_sub(prev.procs.get(pid).map(|p| p.1).unwrap_or(*t));
            let app = apps.get(pid);
            let l = lines.entry(app.cloned().unwrap_or_else(|| format!("/{pid}"))).or_insert_with(|| Line {
                pid: *pid, name: app.map_or_else(|| pretty_name(name), |a| app_name(a)), jiffies: 0, own: 0, shared: 0, n: 0, app: app.is_some() });
            l.pid = l.pid.min(*pid);
            l.jiffies += dt;
            l.n += 1;
            // what they share (the program itself, its libraries) counts once
            l.own += rss.saturating_sub(shared);
            l.shared = l.shared.max(shared);
        }
        let mut lines: Vec<Line> = lines.into_values().collect();
        lines.sort_by(|a, b| b.jiffies.cmp(&a.jiffies).then(b.app.cmp(&a.app)).then(a.pid.cmp(&b.pid)));
        let lines = lines.into_iter().take(40).map(|l| {
            let name = if l.app && l.n > 1 { format!("{} ({} processes)", l.name, l.n) } else { l.name };
            format!("{name}\t{}\t{}\t{}", (1000 * l.jiffies / total_jiffies).min(1000), (l.own + l.shared) * 4096 / (1024 * 1024), l.pid)
        }).collect();
        let meminfo = read(proc_.join("meminfo"));
        let kb = |key: &str| -> u64 {
            meminfo.lines().find(|l| l.starts_with(key))
                .and_then(|l| l.split_whitespace().nth(1)).and_then(|v| v.parse().ok()).unwrap_or(0)
        };
        let s = Sample {
            cpu,
            cores,
            mem_total: kb("MemTotal:") * 1024,
            mem_used: kb("MemTotal:").saturating_sub(kb("MemAvailable:")) * 1024,
            net_rx: rate(now.net.0, prev.net.0),
            net_tx: rate(now.net.1, prev.net.1),
            disk_read: rate(now.disk.0, prev.disk.0) * 512,
            disk_write: rate(now.disk.1, prev.disk.1) * 512,
            temp: temperature(sys),
            uptime: read(proc_.join("uptime")).split('.').next().and_then(|v| v.parse().ok()).unwrap_or(0),
            procs: lines,
        };
        *g = Some(now);
        s
    }
}

/// Which processes belong to which Linux app: linux-run has its desktop ID in
/// the environment, and what the app starts without that belongs to the app
/// of its parent.
fn linux_apps(proc_: &Path, procs: &HashMap<u32, (String, u64, u32)>) -> HashMap<u32, String> {
    let named: HashMap<u32, String> = procs.keys().filter_map(|pid| {
        let env = fs::read(proc_.join(pid.to_string()).join("environ")).ok()?;
        let id = env.split(|b| *b == 0).find_map(|v| v.strip_prefix(b"ENCOREOS_APP="))?;
        (!id.is_empty()).then(|| (*pid, String::from_utf8_lossy(id).into_owned()))
    }).collect();
    if named.is_empty() {
        return named;
    }
    procs.keys().filter_map(|pid| {
        let mut at = *pid;
        for _ in 0..32 {
            if let Some(a) = named.get(&at) {
                return Some((*pid, a.clone()));
            }
            at = procs.get(&at)?.2;
        }
        None
    }).collect()
}

/// What people would call the processes they recognise.
fn pretty_name(comm: &str) -> String {
    match comm {
        "qemu-system-ppc" | "macrt" => "Mac OS 9 (macrt)".into(),
        "encored" => "EncoreOS services (encored)".into(),
        "encore-ws" => "Linux apps' window server".into(),
        "headless_shell" | "chrome-headless" => "Full web renderer".into(),
        "wrp" => "Full web (WRP)".into(),
        "webgate" => "Web gateway".into(),
        "NetworkManager" => "Networking (NetworkManager)".into(),
        "wpa_supplicant" => "Wi-Fi (wpa_supplicant)".into(),
        "pipewire" | "wireplumber" | "pipewire-pulse" => format!("Sound ({comm})"),
        "systemd" => "System (systemd)".into(),
        _ => comm.into(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn what_disks_say_about_themselves() {
        let nvme = "smartctl 7.4\n\n=== START OF SMART DATA SECTION ===\nSMART overall-health self-assessment test result: PASSED\n\n\
            SMART/Health Information (NVMe Log 0x02)\nCritical Warning:                   0x00\nTemperature:                        41 Celsius\n\
            Percentage Used:                    3%\nMedia and Data Integrity Errors:    0\n";
        assert_eq!(disk_health(nvme).as_deref(), Some("healthy, 3 % worn"));
        assert_eq!(disk_health(&nvme.replace("Errors:    0", "Errors:    1,204")).as_deref(), Some("1204 damaged places, 3 % worn"));
        assert_eq!(disk_health(&nvme.replace("PASSED", "FAILED!")).as_deref(), Some("FAILING: back it up now"));
        let ata = "SMART overall-health self-assessment test result: PASSED\n\
            ID# ATTRIBUTE_NAME          FLAG     VALUE WORST THRESH TYPE      UPDATED  WHEN_FAILED RAW_VALUE\n\
              5 Reallocated_Sector_Ct   0x0033   100   100   010    Pre-fail  Always       -       8\n\
            194 Temperature_Celsius     0x0022   036   053   000    Old_age   Always       -       36 (Min/Max 14/53)\n\
            197 Current_Pending_Sector  0x0012   100   100   000    Old_age   Always       -       1\n";
        assert_eq!(disk_health(ata).as_deref(), Some("9 damaged places"));
        assert_eq!(disk_health(&ata.replace("-       8", "-       0").replace("-       1\n", "-       0\n")).as_deref(), Some("healthy"));
        assert_eq!(disk_health("Device is in STANDBY mode, exit(2)\n"), None);
        assert_eq!(disk_health("/dev/vda: Unable to detect device type\n"), None);
    }

    #[test]
    fn about_and_sample_from_a_fake_pc() {
        let d = std::env::temp_dir().join(format!("encored-hw-{}", std::process::id()));
        let sys = d.join("sys");
        let pr = d.join("proc");
        let w = |p: PathBuf, s: &str| { fs::create_dir_all(p.parent().unwrap()).unwrap(); fs::write(p, s).unwrap(); };
        w(sys.join("class/dmi/id/sys_vendor"), "Acer\n");
        w(sys.join("class/dmi/id/product_name"), "Nitro AN515-54\n");
        w(sys.join("class/dmi/id/product_version"), "V1.25\n");
        w(pr.join("cpuinfo"), "processor\t: 0\nmodel name\t: Intel(R) Core(TM) i5-9300H CPU @ 2.40GHz\nphysical id\t: 0\ncore id\t: 0\n\nprocessor\t: 1\nmodel name\t: Intel(R) Core(TM) i5-9300H CPU @ 2.40GHz\nphysical id\t: 0\ncore id\t: 0\n\n");
        w(pr.join("meminfo"), "MemTotal:       16200000 kB\nMemAvailable:    8100000 kB\n");
        w(pr.join("stat"), "cpu  100 0 100 800 0 0 0 0\ncpu0 50 0 50 400 0 0 0 0\ncpu1 50 0 50 400 0 0 0 0\n");
        w(pr.join("net/dev"), "h\nh\n  lo: 5 0 0 0 0 0 0 0 5 0\n wlan0: 1000 0 0 0 0 0 0 0 500 0\n");
        w(pr.join("diskstats"), "");
        w(pr.join("uptime"), "123.45 1.0\n");
        w(pr.join("sys/kernel/osrelease"), "6.18.2\n");
        w(sys.join("bus/pci/devices/0000:01:00.0/class"), "0x030000\n");
        w(sys.join("bus/pci/devices/0000:01:00.0/vendor"), "0x10de\n");
        w(sys.join("bus/pci/devices/0000:01:00.0/device"), "0x1f91\n");
        w(sys.join("block/sda/size"), "1000215216\n");
        w(sys.join("block/sda/queue/rotational"), "0\n");
        fs::create_dir_all(sys.join("firmware/efi/efivars")).unwrap();
        fs::write(sys.join("firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c"), [6, 0, 0, 0, 1]).unwrap();
        unsafe { std::env::set_var("ENCORED_PROC", &pr); std::env::set_var("ENCORED_SMARTCTL", "/bin/false"); }
        let a = about(&sys);
        assert!(a.iter().any(|l| l.starts_with("Firmware\tUEFI, Secure Boot on")), "{a:?}");
        assert!(a.iter().any(|l| l.starts_with("Storage\tsda, ") && l.ends_with("(SSD)")), "{a:?}");
        assert!(a.iter().any(|l| l == "Computer\tAcer Nitro AN515-54 (V1.25)"), "{a:?}");
        assert!(a.iter().any(|l| l.starts_with("Processor\tIntel(R) Core(TM) i5-9300H") && l.contains("1 core, 2 threads")), "{a:?}");
        assert!(a.iter().any(|l| l == "Memory\t16 GB"), "{a:?}");
        assert!(a.iter().any(|l| l.starts_with("Graphics\tNVIDIA")), "{a:?}");
        let m = Monitor::new();
        let s0 = m.sample(&sys, &|a| a.into());
        assert_eq!(s0.cpu, 0);
        // Firefox: linux-run's first process, a child without the name, and
        // one of another program
        for (pid, parent, t, env, mem) in [(10, 1, 0, "A=b\0ENCOREOS_APP=firefox\0", "9 5120 2560"), (11, 10, 50, "", "9 5120 2560"), (12, 1, 10, "X=1\0", "9 256 0")] {
            let d = pr.join(pid.to_string());
            w(d.join("stat"), &format!("{pid} (a) S {parent} 0 0 0 0 0 0 0 0 0 0 {t} 0 0\n"));
            w(d.join("environ"), env);
            w(d.join("statm"), mem);
        }
        m.sample(&sys, &|a| a.into());
        w(pr.join("11/stat"), "11 (a) S 10 0 0 0 0 0 0 0 0 0 0 90 0 0\n");
        w(pr.join("stat"), "cpu  300 0 100 1000 0 0 0 0\ncpu0 150 0 50 500 0 0 0 0\ncpu1 150 0 50 500 0 0 0 0\n");
        w(pr.join("net/dev"), "h\nh\n  lo: 5 0 0 0 0 0 0 0 5 0\n wlan0: 3000 0 0 0 0 0 0 0 500 0\n");
        let s1 = m.sample(&sys, &|a| if a == "firefox" { "Firefox".into() } else { a.into() });
        assert_eq!(s1.procs, ["Firefox (2 processes)\t100\t30\t10", "a\t0\t1\t12"]);
        assert_eq!(s1.cpu, 500);           // 200 busy of 400 jiffies
        assert_eq!(s1.cores, vec![500, 500]);
        assert!(s1.net_rx > 0);
        assert_eq!(s1.mem_total, 16200000 * 1024);
        assert_eq!(s1.uptime, 123);
        unsafe { std::env::remove_var("ENCORED_PROC") };
        let _ = fs::remove_dir_all(d);
    }
}
