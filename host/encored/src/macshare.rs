// SPDX-License-Identifier: GPL-2.0-or-later
//! Mac OS's own File Sharing, reachable from the network.
//!
//! Mac OS sits behind macrt's address translation (10.0.2.15), so what is
//! shared in its File Sharing control panel could not be reached from
//! outside. macrt forwards 127.0.0.1:5548 to Mac OS's AFP port; encored
//! asks there every few seconds whether a file server answers, and while
//! one does, passes port 548 of the PC's own network addresses on to it
//! and announces it as an AppleShare server (Bonjour, _afpovertcp._tcp).
//!
//! So the switch is Apple's: File Sharing on, with "Enable File Sharing
//! clients to connect over TCP/IP". Off, or without that box, the port is
//! closed. Users, passwords and privileges are Mac OS's. Only private
//! network addresses are served, never an Internet-facing one.

use std::collections::HashMap;
use std::io::{Read, Write};
use std::net::{Ipv4Addr, Shutdown, SocketAddrV4, TcpListener, TcpStream};
use std::process::{Child, Command, Stdio};
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::time::Duration;

const LOOK_EVERY: Duration = Duration::from_secs(5);
const CLIENTS_MAX: usize = 32;

/// The file server's name from a DSIGetStatus reply's data (FPGetSrvrInfo:
/// the name is a Pascal string at offset 10), in Mac OS Roman.
fn server_name(info: &[u8]) -> Option<Vec<u8>> {
    let n = *info.get(10)? as usize;
    (n > 0).then(|| info.get(11..11 + n).map(<[u8]>::to_vec)).flatten()
}

/// Asks for the server's status; None when no file server answers.
fn ask(port: u16) -> Option<Vec<u8>> {
    let at = SocketAddrV4::new(Ipv4Addr::LOCALHOST, port);
    let mut c = TcpStream::connect_timeout(&at.into(), Duration::from_secs(2)).ok()?;
    c.set_read_timeout(Some(Duration::from_secs(4))).ok()?;
    // request, DSIGetStatus, id 1, no data
    c.write_all(&[0, 3, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]).ok()?;
    let mut h = [0u8; 16];
    c.read_exact(&mut h).ok()?;
    let len = u32::from_be_bytes([h[8], h[9], h[10], h[11]]) as usize;
    if h[0] != 1 || h[1] != 3 || len > 65536 { return None; }
    let mut data = vec![0; len];
    c.read_exact(&mut data).ok()?;
    server_name(&data)
}

/// ASCII is itself; other Mac OS Roman characters are few in computer
/// names and shown as a space in the announcement.
fn announce_name(roman: &[u8]) -> String {
    let s: String = roman.iter().map(|b| if (0x20..0x7f).contains(b) { *b as char } else { ' ' }).collect();
    let s = s.trim().trim_start_matches('-').to_string();
    if s.is_empty() { "Macintosh".into() } else { s }
}

/// The PC's private IPv4 addresses.
fn addresses() -> Vec<Ipv4Addr> {
    let mut v = Vec::new();
    // SAFETY: getifaddrs' list is walked while it is valid and freed once
    unsafe {
        let mut list: *mut libc::ifaddrs = std::ptr::null_mut();
        if libc::getifaddrs(&mut list) != 0 { return v; }
        let mut i = list;
        while !i.is_null() {
            let a = (*i).ifa_addr;
            if !a.is_null() && i32::from((*a).sa_family) == libc::AF_INET && (*i).ifa_flags & libc::IFF_UP as u32 != 0 {
                let sin = &*(a as *const libc::sockaddr_in);
                v.push(Ipv4Addr::from(u32::from_be(sin.sin_addr.s_addr)));
            }
            i = (*i).ifa_next;
        }
        libc::freeifaddrs(list);
    }
    v.retain(|a| a.is_private() || a.is_link_local());
    v
}

fn pump(mut from: TcpStream, mut to: TcpStream) {
    let _ = std::io::copy(&mut from, &mut to);
    let _ = to.shutdown(Shutdown::Write);
}

fn pass_on(client: TcpStream, mac_port: u16, clients: Arc<AtomicUsize>) {
    if clients.fetch_add(1, Ordering::SeqCst) < CLIENTS_MAX
        && let Ok(mac) = TcpStream::connect((Ipv4Addr::LOCALHOST, mac_port))
        && let (Ok(c2), Ok(m2)) = (client.try_clone(), mac.try_clone()) {
        let t = std::thread::spawn(move || pump(c2, m2));
        pump(mac, client);
        let _ = t.join();
    }
    clients.fetch_sub(1, Ordering::SeqCst);
}

/// An open port on one address; closed when dropped.
struct Door {
    at: SocketAddrV4,
    closing: Arc<AtomicBool>,
}

impl Door {
    fn open(address: Ipv4Addr, port: u16, mac_port: u16) -> std::io::Result<Door> {
        let l = TcpListener::bind((address, port))?;
        let std::net::SocketAddr::V4(at) = l.local_addr()? else { return Err(std::io::ErrorKind::Unsupported.into()) };
        let closing = Arc::new(AtomicBool::new(false));
        let (stop, clients) = (Arc::clone(&closing), Arc::new(AtomicUsize::new(0)));
        std::thread::spawn(move || {
            for c in l.incoming().flatten() {
                if stop.load(Ordering::SeqCst) { break; }
                let n = Arc::clone(&clients);
                std::thread::spawn(move || pass_on(c, mac_port, n));
            }
        });
        Ok(Door { at, closing })
    }
}

impl Drop for Door {
    fn drop(&mut self) {
        self.closing.store(true, Ordering::SeqCst);
        let _ = TcpStream::connect_timeout(&self.at.into(), Duration::from_secs(1));    // wakes accept
    }
}

fn announce(name: &str, port: u16) -> Option<Child> {
    Command::new(std::env::var("ENCORED_AVAHI_PUBLISH").unwrap_or_else(|_| "avahi-publish".into()))
        .args(["-s", name, "_afpovertcp._tcp", &port.to_string()])
        .stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null()).spawn().ok()
}

/// What is open now; `look` brings it in step with File Sharing.
struct Share {
    mac_port: u16,
    port: u16,
    doors: HashMap<Ipv4Addr, Door>,
    told: Option<(String, Child)>,
    misses: u32,
}

impl Share {
    fn look(&mut self, addresses: &[Ipv4Addr]) {
        let Some(name) = ask(self.mac_port).map(|n| announce_name(&n)) else {
            // a busy Mac may miss one question
            self.misses += 1;
            if self.misses >= 2 { self.close(); }
            return;
        };
        self.misses = 0;
        self.doors.retain(|a, _| addresses.contains(a));
        for a in addresses {
            if !self.doors.contains_key(a) && let Ok(d) = Door::open(*a, self.port, self.mac_port) {
                self.doors.insert(*a, d);
            }
        }
        if self.told.as_ref().is_none_or(|(n, _)| *n != name) {
            self.hush();
            self.told = announce(&name, self.port).map(|c| (name, c));
        }
    }

    fn hush(&mut self) {
        if let Some((_, mut c)) = self.told.take() {
            let _ = c.kill();
            let _ = c.wait();
        }
    }

    fn close(&mut self) {
        self.doors.clear();
        self.hush();
    }
}

/// `$ENCORED_MACSHARE` is "MACPORT:PORT" (5548:548), or 0 for off.
pub fn start() {
    let v = std::env::var("ENCORED_MACSHARE").unwrap_or_else(|_| "5548:548".into());
    let Some((mac_port, port)) = v.split_once(':').and_then(|(a, b)| Some((a.parse().ok()?, b.parse().ok()?))) else { return };
    std::thread::spawn(move || {
        let mut s = Share { mac_port, port, doors: HashMap::new(), told: None, misses: 0 };
        loop {
            s.look(&addresses());
            std::thread::sleep(LOOK_EVERY);
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A stand-in for Mac OS's file server: answers DSIGetStatus as 9.2.2
    /// does (name at offset 10), anything else is sent back.
    fn mac(l: TcpListener, on: Arc<AtomicBool>) {
        for mut c in l.incoming().flatten() {
            if !on.load(Ordering::SeqCst) { continue; }
            std::thread::spawn(move || {
                let mut h = [0u8; 16];
                if c.read_exact(&mut h).is_err() { return; }
                if h[1] == 3 {
                    let mut d = vec![0, 24, 0, 34, 0, 87, 0, 176, 128, 59, 9];
                    d.extend_from_slice(b"EncoreMac\0\0");
                    let mut r = vec![1, 3, 0, 1, 0, 0, 0, 0];
                    r.extend_from_slice(&(d.len() as u32).to_be_bytes());
                    r.extend_from_slice(&[0; 4]);
                    r.extend(d);
                    let _ = c.write_all(&r);
                } else { let _ = c.write_all(&h); }
            });
        }
    }

    #[test]
    fn follows_file_sharing() {
        let l = TcpListener::bind("127.0.0.1:0").unwrap();
        let mac_port = l.local_addr().unwrap().port();
        let on = Arc::new(AtomicBool::new(false));
        let o = Arc::clone(&on);
        std::thread::spawn(move || mac(l, o));
        // a free port on another loopback address stands for the network's
        let me = Ipv4Addr::new(127, 0, 0, 2);
        let port = TcpListener::bind((me, 0)).unwrap().local_addr().unwrap().port();
        let mut s = Share { mac_port, port, doors: HashMap::new(), told: None, misses: 0 };
        s.look(&[me]);
        assert!(TcpStream::connect((me, port)).is_err(), "closed while File Sharing is off");
        on.store(true, Ordering::SeqCst);
        s.look(&[me]);
        let mut c = TcpStream::connect((me, port)).unwrap();
        c.write_all(b"\0\x04sixteen bytes!").unwrap();
        c.write_all(b"!").unwrap();
        let mut b = [0u8; 16];
        c.read_exact(&mut b).unwrap();
        assert_eq!(&b[2..], b"sixteen bytes!");
        // one missed answer is forgiven, two are not
        on.store(false, Ordering::SeqCst);
        s.look(&[me]);
        assert_eq!(s.doors.len(), 1);
        s.look(&[me]);
        std::thread::sleep(Duration::from_millis(100));
        assert!(TcpStream::connect((me, port)).is_err(), "closed again");
    }

    #[test]
    fn names() {
        assert_eq!(server_name(&[0; 11]), None);
        assert_eq!(server_name(b"\0\0\0\0\0\0\0\0\0\0\x05ab"), None);
        assert_eq!(announce_name(b"Caf\x8e"), "Caf");
        assert_eq!(announce_name(b"--help"), "help");
        assert_eq!(announce_name(b"\x8e"), "Macintosh");
    }
}
