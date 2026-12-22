// SPDX-License-Identifier: GPL-2.0-or-later
//! The PC's own network connections for Mac OS (the PC Network control
//! panel): what is connected, with which addresses, and whether they come
//! from the network (DHCP) or were typed in. NetworkManager does the work,
//! through nmcli as in wifi.rs. Mac OS itself sits behind the PC's
//! connection and its TCP/IP control panel stays as it is.

use crate::wifi::{Nmcli, Runner};
use std::net::Ipv4Addr;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Link {
    pub device: String,
    /// "Ethernet" or "Wi-Fi"
    pub kind: &'static str,
    /// connected, connecting, disconnected, or unplugged (no cable, or off)
    pub state: &'static str,
    pub connection: String,
    /// "dhcp", "manual", or "" when nothing is connected
    pub method: &'static str,
    pub address: String,
    pub mask: String,
    pub router: String,
    pub dns: Vec<String>,
    /// the name servers were typed in although the address comes by DHCP
    pub own_dns: bool,
    /// "1 Gb/s", from the cable; empty for Wi-Fi
    pub speed: String,
}

impl Link {
    /// One tab-separated line for the Bridge.
    pub fn line(&self) -> String {
        [self.device.as_str(), self.kind, self.state, &self.connection.replace('\t', " "), self.method, &self.address,
         &self.mask, &self.router, &self.dns.join(" "), if self.own_dns { "1" } else { "0" }, &self.speed].join("\t")
    }
}

/// How far the last change has come.
#[derive(Clone, Debug, PartialEq)]
pub enum Change {
    None,
    Running,
    Done,
    Failed(String),
}

#[derive(Clone, Debug, PartialEq)]
pub struct Settings {
    pub manual: bool,
    pub address: String,
    pub mask: String,
    pub router: String,
    pub dns: String,
}

pub struct Network {
    pub runner: Arc<dyn Runner>,
    pub sysfs: PathBuf,
    change: Arc<Mutex<Change>>,
}

impl Network {
    pub fn new(sysfs: &Path) -> Self {
        Network { runner: Arc::new(Nmcli), sysfs: sysfs.into(), change: Arc::new(Mutex::new(Change::None)) }
    }

    pub fn change(&self) -> Change {
        self.change.lock().unwrap().clone()
    }

    pub fn list(&self) -> Result<Vec<Link>, String> {
        let out = self.runner.run(&["-t", "-e", "yes", "-f", "DEVICE,TYPE,STATE,CONNECTION", "device"])?;
        let mut v = Vec::new();
        for l in out.lines() {
            let f = crate::wifi::split_terse(l);
            let kind = match f.get(1).map(String::as_str) {
                Some("ethernet") => "Ethernet",
                Some("wifi") => "Wi-Fi",
                _ => continue,
            };
            let mut n = Link { device: f[0].clone(), kind, ..Default::default() };
            n.state = match f.get(2).map(String::as_str).unwrap_or("") {
                s if s.starts_with("connected") => "connected",
                s if s.starts_with("connecting") => "connecting",
                "unavailable" => "unplugged",
                "unmanaged" => continue, // another program's (virtual machines, for one)
                _ => "disconnected",
            };
            if kind == "Ethernet" {
                n.speed = speed(&self.sysfs, &n.device);
            }
            if n.state == "connected" || n.state == "connecting" {
                n.connection = f.get(3).cloned().unwrap_or_default();
                self.addresses(&mut n);
            }
            v.push(n);
        }
        // what is in use first, cables before Wi-Fi
        v.sort_by_key(|n| (n.state != "connected", n.kind != "Ethernet"));
        Ok(v)
    }

    fn addresses(&self, n: &mut Link) {
        let show = self.runner.run(&["-t", "-e", "no", "-f", "IP4.ADDRESS,IP4.GATEWAY,IP4.DNS", "device", "show", &n.device]);
        for l in show.unwrap_or_default().lines() {
            let Some((k, val)) = l.split_once(':') else { continue };
            if k.starts_with("IP4.ADDRESS") && n.address.is_empty() {
                if let Some((a, p)) = val.split_once('/') {
                    n.address = a.into();
                    n.mask = p.parse().ok().and_then(mask_of).map(|m| m.to_string()).unwrap_or_default();
                }
            } else if k == "IP4.GATEWAY" && val != "--" {
                n.router = val.into();
            } else if k.starts_with("IP4.DNS") {
                n.dns.push(val.into());
            }
        }
        if let Some(u) = self.uuid(&n.device) {
            let get = |k: &str| self.runner.run(&["-g", k, "connection", "show", "uuid", &u]).unwrap_or_default().trim().to_string();
            n.method = match get("ipv4.method").as_str() {
                "manual" => "manual",
                "auto" => "dhcp",
                _ => "",
            };
            n.own_dns = n.method == "dhcp" && get("ipv4.ignore-auto-dns") == "yes";
        }
    }

    fn uuid(&self, device: &str) -> Option<String> {
        let u = self.runner.run(&["-g", "GENERAL.CON-UUID", "device", "show", device]).ok()?.trim().to_string();
        (!u.is_empty() && u != "--").then_some(u)
    }

    /// Change a connection. Wrong input is an error at once; the change
    /// itself runs on (see `change`). When the PC cannot connect with the
    /// new addresses, the old settings come back.
    pub fn set(&self, device: &str, want: &Settings) -> Result<(), (String, String)> {
        let bad = |m: &str| ("bad-args".to_string(), m.to_string());
        let args = arguments(want).map_err(|m| bad(&m))?;
        if device.is_empty() || device.len() > 15 || device.starts_with('-') || device.contains('/') {
            return Err(bad("There is no such connection."));
        }
        let Some(uuid) = self.uuid(device) else {
            return Err(("not-connected".into(), "This connection is not in use. Plug in the cable or join the network first.".into()));
        };
        {
            let mut c = self.change.lock().unwrap();
            if *c == Change::Running {
                return Err(("busy".into(), "Another change is still being made.".into()));
            }
            *c = Change::Running;
        }
        let (run, change) = (self.runner.clone(), self.change.clone());
        let work = move || {
            let result = apply(&*run, &uuid, &args);
            *change.lock().unwrap() = match result { Ok(()) => Change::Done, Err(m) => Change::Failed(m) };
        };
        if cfg!(test) { work() } else { std::thread::spawn(work); }
        Ok(())
    }
}

const KEYS: [&str; 5] = ["ipv4.method", "ipv4.addresses", "ipv4.gateway", "ipv4.dns", "ipv4.ignore-auto-dns"];

/// The values for KEYS, or what is wrong with the input.
fn arguments(s: &Settings) -> Result<[String; 5], String> {
    let ip = |t: &str, what: &str| t.trim().parse::<Ipv4Addr>().ok()
        .filter(|a| !a.is_unspecified() && !a.is_broadcast() && !a.is_multicast() && !a.is_loopback())
        .ok_or_else(|| format!("The {what} is not a valid address. It is four numbers with points, like 192.168.1.20."));
    let mut dns = Vec::new();
    for d in s.dns.split([' ', ',', '\r', '\n']).filter(|d| !d.is_empty()) {
        dns.push(ip(d, &format!("name server \u{201c}{d}\u{201d}"))?.to_string());
    }
    if !s.manual {
        let own = if dns.is_empty() { "no" } else { "yes" };
        return Ok(["auto".into(), String::new(), String::new(), dns.join(" "), own.into()]);
    }
    let address = ip(&s.address, "IP address")?;
    let prefix = s.mask.trim().parse::<Ipv4Addr>().ok().map(u32::from)
        .filter(|m| m.leading_ones() + m.trailing_zeros() == 32 && (1..=30).contains(&m.leading_ones()))
        .map(|m| m.leading_ones())
        .ok_or("The subnet mask is not valid. Most networks use 255.255.255.0.")?;
    let mask = u32::MAX << (32 - prefix);
    let host = u32::from(address) & !mask;
    if host == 0 || host == !mask {
        return Err("The IP address is the network's own. Choose another last number.".into());
    }
    let router = if s.router.trim().is_empty() { String::new() } else {
        let r = ip(&s.router, "router address")?;
        if u32::from(r) & mask != u32::from(address) & mask || r == address {
            return Err("The router is not on the same network as the IP address. Check both, and the subnet mask.".into());
        }
        r.to_string()
    };
    Ok(["manual".into(), format!("{address}/{prefix}"), router, dns.join(" "), "no".into()])
}

fn apply(nm: &dyn Runner, uuid: &str, want: &[String; 5]) -> Result<(), String> {
    let old: Vec<String> = KEYS.iter()
        .map(|k| nm.run(&["-g", k, "connection", "show", "uuid", uuid]).map(|o| o.trim().to_string()))
        .collect::<Result<_, _>>()?;
    let write = |vals: &[String]| {
        let mut a = vec!["connection", "modify", "uuid", uuid];
        for (k, v) in KEYS.iter().zip(vals) {
            a.extend([*k, v.as_str()]);
        }
        nm.run(&a).map(|_| ())
    };
    let up = || nm.run(&["--wait", "30", "connection", "up", "uuid", uuid]).map(|_| ());
    write(want)?;
    up().map_err(|e| {
        let back = write(&old).and_then(|_| up());
        eprintln!("encored: network settings refused: {e}");
        if back.is_ok() {
            "The PC could not connect with these settings, so the earlier ones are in use again.".into()
        } else {
            "The PC could not connect with these settings, nor with the earlier ones.".into()
        }
    })
}

fn mask_of(prefix: u32) -> Option<Ipv4Addr> {
    (1..=32).contains(&prefix).then(|| Ipv4Addr::from(u32::MAX << (32 - prefix)))
}

fn speed(sysfs: &Path, device: &str) -> String {
    let mb = std::fs::read_to_string(sysfs.join("class/net").join(device).join("speed")).ok()
        .and_then(|s| s.trim().parse::<i64>().ok()).unwrap_or(-1);
    match mb {
        m if m <= 0 => String::new(),
        2500 => "2.5 Gb/s".into(),
        m if m >= 1000 => format!("{} Gb/s", m / 1000),
        m => format!("{m} Mb/s"),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    struct Fake {
        calls: Mutex<Vec<String>>,
        up_fails: bool,
    }
    impl Runner for Fake {
        fn run(&self, a: &[&str]) -> Result<String, String> {
            let line = a.join(" ");
            self.calls.lock().unwrap().push(line.clone());
            let manual_now = self.calls.lock().unwrap().iter().rev().find(|c| c.contains("modify")).is_some_and(|c| c.contains("manual"));
            Ok(match line.as_str() {
                "-t -e yes -f DEVICE,TYPE,STATE,CONNECTION device" =>
                    "wlp5s0:wifi:connected:Home\\: upstairs\nenp4s0:ethernet:connected:Wired connection 1\n\
                     enp6s0:ethernet:unavailable:\ndocker0:bridge:connected:docker0\nlo:loopback:unmanaged:\n",
                l if l.ends_with("device show enp4s0") && l.contains("IP4") =>
                    "IP4.ADDRESS[1]:192.168.86.40/23\nIP4.GATEWAY:192.168.86.1\nIP4.DNS[1]:192.168.86.1\nIP4.DNS[2]:1.1.1.1\n",
                l if l.contains("CON-UUID") && l.ends_with("enp6s0") => "\n",
                l if l.contains("CON-UUID") => "u-1\n",
                l if l.starts_with("-g ipv4.method") => "auto\n",
                l if l.starts_with("-g ipv4.ignore") => "no\n",
                l if l.contains("connection up") && self.up_fails && manual_now => return Err("Error: timed out".into()),
                _ => "",
            }.into())
        }
    }
    fn net(up_fails: bool) -> (Arc<Fake>, Network) {
        let f = Arc::new(Fake { calls: Mutex::new(vec![]), up_fails });
        let mut n = Network::new(Path::new("/nonexistent"));
        n.runner = f.clone();
        (f, n)
    }
    fn manual(a: &str, m: &str, r: &str, d: &str) -> Settings {
        Settings { manual: true, address: a.into(), mask: m.into(), router: r.into(), dns: d.into() }
    }

    #[test]
    fn lists_cables_and_wifi() {
        let (_, n) = net(false);
        let v = n.list().unwrap();
        assert_eq!(v.iter().map(|l| l.device.as_str()).collect::<Vec<_>>(), ["enp4s0", "wlp5s0", "enp6s0"]);
        assert_eq!(v[0].line(), "enp4s0\tEthernet\tconnected\tWired connection 1\tdhcp\t192.168.86.40\t255.255.254.0\t\
                                 192.168.86.1\t192.168.86.1 1.1.1.1\t0\t");
        assert_eq!(v[1].connection, "Home: upstairs");
        assert_eq!((v[2].state, v[2].method), ("unplugged", ""));
    }

    #[test]
    fn typed_addresses_are_checked() {
        let ok = |s: &Settings| arguments(s);
        assert_eq!(ok(&manual("10.0.0.5", "255.255.255.0", "10.0.0.1", "10.0.0.1, 8.8.8.8")).unwrap(),
                   ["manual", "10.0.0.5/24", "10.0.0.1", "10.0.0.1 8.8.8.8", "no"]);
        assert!(ok(&manual("10.0.0.5", "255.255.255.0", "", "")).is_ok(), "a network without a way out");
        for (a, m, r, d, word) in [("10.0.0", "255.255.255.0", "", "", "IP address"), ("10.0.0.5", "255.0.255.0", "", "", "mask"),
                                   ("10.0.0.5", "255.255.255.0", "10.0.1.1", "", "router"), ("10.0.0.0", "255.255.255.0", "", "", "own"),
                                   ("10.0.0.255", "255.255.255.0", "", "", "own"), ("10.0.0.5", "255.255.255.0", "10.0.0.5", "", "router"),
                                   ("10.0.0.5", "255.255.255.0", "", "dns.example", "name server")] {
            let e = ok(&manual(a, m, r, d)).unwrap_err();
            assert!(e.contains(word), "{a} {m} {r} {d}: {e}");
        }
        let dhcp = Settings { manual: false, ..manual("junk", "", "", "9.9.9.9") };
        assert_eq!(ok(&dhcp).unwrap(), ["auto", "", "", "9.9.9.9", "yes"]);
    }

    #[test]
    fn a_change_that_does_not_connect_is_taken_back() {
        let (f, n) = net(false);
        n.set("enp4s0", &manual("10.0.0.5", "255.255.255.0", "10.0.0.1", "")).unwrap();
        assert_eq!(n.change(), Change::Done);
        assert!(f.calls.lock().unwrap().iter().any(|c| c.contains("modify uuid u-1 ipv4.method manual ipv4.addresses 10.0.0.5/24")));
        let (f, n) = net(true);
        n.set("enp4s0", &manual("10.0.0.5", "255.255.255.0", "10.0.0.1", "")).unwrap();
        assert!(matches!(n.change(), Change::Failed(m) if m.contains("earlier ones are in use again")));
        let calls = f.calls.lock().unwrap();
        assert!(calls.iter().rev().find(|c| c.contains("modify")).unwrap().contains("ipv4.method auto"));
        drop(calls);
        assert_eq!(n.set("enp6s0", &manual("10.0.0.5", "255.255.255.0", "", "")).unwrap_err().0, "not-connected");
        assert_eq!(n.set("--help", &manual("10.0.0.5", "255.255.255.0", "", "")).unwrap_err().0, "bad-args");
    }
}
