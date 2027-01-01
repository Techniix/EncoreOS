// SPDX-License-Identifier: GPL-2.0-or-later
//! The Internet modem: a Hayes modem for Mac OS 9's modem or printer port
//! whose telephone network is the Internet. `ATDTbbs.example.com` calls a
//! bulletin board over telnet; `ATDT192.168.1.20` (or 192*168*1*20, or
//! 192168001020, for programs that take digits only) calls another EncoreOS
//! PC or anything else that answers at port 6400, so that programs and games
//! that play over a modem reach each other.
//!
//! macrt opens a pseudo-terminal as the serial port. The port's speed and
//! DTR can be read at this end: macrt sets HUPCL while DTR is off (a
//! pseudo-terminal has no control lines), and as on a real modem that hangs
//! up. Calls from outside are taken only while a program in Mac OS has the
//! port open; they ring, and the program answers (ATA, or S0).
//!
//! The commands, and port 6400, are those of tcpser (GPL-2.0), the usual
//! program for this, so both can call each other. tcpser itself is not used:
//! what comes from the network overruns its buffers, it cannot see DTR on a
//! pseudo-terminal, and it always takes calls (docs/PROJECT.md, decisions).

use std::io::{ErrorKind, Read, Write};
use std::net::{Ipv4Addr, TcpListener, TcpStream, ToSocketAddrs};
use std::os::fd::{AsRawFd, FromRawFd, OwnedFd, RawFd};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{Receiver, channel};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

/// Where other modems of this kind answer.
pub const PORT: u16 = 6400;
const TELNET: u16 = 23;
const ID: &str = "EncoreOS Internet Modem";
/// What waits for one side while the other is slower.
const WAITING: usize = 16 * 1024;

/* --- numbers --- */

/// The addresses to try for what was dialled, in their order; empty: such a
/// number has nobody.
fn addresses(dialled: &str) -> Vec<(String, u16)> {
    let s: String = dialled.trim().trim_matches('"').trim_end_matches(';').trim().into();
    if s.chars().any(|c| c.is_ascii_alphabetic()) {
        // a name, with its port after a colon or a space
        let (host, port) = s.split_once([':', ' ']).unwrap_or((&s, ""));
        let port = if port.trim().is_empty() { TELNET } else { match port.trim().parse() { Ok(p) if p > 0 => p, _ => return vec![] } };
        let good = host.len() <= 253 && host.chars().all(|c| c.is_ascii_alphanumeric() || matches!(c, '.' | '-' | '_'));
        return if good && !host.is_empty() { vec![(host.to_ascii_lowercase(), port)] } else { vec![] };
    }
    let s: String = s.chars().filter_map(|c| match c {
        '0'..='9' | '.' | ':' => Some(c),
        '*' => Some('.'),
        '#' => Some(':'),
        _ => None,              // pauses, brackets, dashes
    }).collect();
    let (host, port) = s.split_once(':').map(|(h, p)| (h, Some(p))).unwrap_or((&s, None));
    let parts: Vec<&str> = if host.len() == 12 && !host.contains('.') {
        (0..4).map(|i| &host[i * 3..i * 3 + 3]).collect()
    } else {
        host.split('.').collect()
    };
    let bytes: Vec<u8> = parts.iter().filter_map(|p| if p.len() <= 3 { p.parse().ok() } else { None }).collect();
    let (4, 4, [a, b, c, d]) = (parts.len(), bytes.len(), bytes[..].first_chunk::<4>().copied().unwrap_or_default()) else {
        return vec![];
    };
    let ip = Ipv4Addr::new(a, b, c, d).to_string();
    match port.map(str::parse::<u16>) {
        Some(Ok(p)) if p > 0 => vec![(ip, p)],
        Some(_) => vec![],
        None => vec![(ip.clone(), PORT), (ip, TELNET)],
    }
}

enum Called {
    Connected(TcpStream),
    Busy,
    Nobody,
}

fn call(to: Vec<(String, u16)>) -> Called {
    let mut end = Called::Nobody;
    for (host, port) in to {
        for a in (host.as_str(), port).to_socket_addrs().into_iter().flatten().take(4) {
            match TcpStream::connect_timeout(&a, Duration::from_secs(15)) {
                Ok(s) => return Called::Connected(s),
                Err(e) if e.kind() == ErrorKind::ConnectionRefused => end = Called::Busy,
                Err(_) => {}
            }
        }
    }
    end
}

/* --- telnet --- */

const IAC: u8 = 255;
const DONT: u8 = 254;
const DO: u8 = 253;
const WONT: u8 = 252;
const WILL: u8 = 251;
const SB: u8 = 250;
const SE: u8 = 240;
const BINARY: u8 = 0;
const ECHO: u8 = 1;
const GO_AHEAD: u8 = 3;
const TERMINAL: u8 = 24;

#[derive(Default)]
struct Telnet {
    /// something came: from then on it is known whether this is telnet
    seen: bool,
    on: bool,
    /// a command that is not complete yet
    part: Vec<u8>,
    cr: bool,
    binary_in: bool,
    binary_out: bool,
    /// options agreed on, ours and theirs: an answer is given once
    ours: [bool; 32],
    theirs: [bool; 32],
}

impl Telnet {
    /// Data from the other side: what is for the Mac, and what is to answer.
    fn receive(&mut self, data: &[u8], mac: &mut Vec<u8>, net: &mut Vec<u8>) {
        if !self.seen && !data.is_empty() {
            // Only the other side starts with telnet. Between two modems
            // everything goes through as it is.
            self.seen = true;
            self.on = data[0] == IAC && data.get(1).is_none_or(|b| (SB..=DONT).contains(b));
        }
        if !self.on {
            mac.extend_from_slice(data);
            return;
        }
        for &b in data {
            if self.part.is_empty() {
                if b == IAC {
                    self.part.push(b);
                } else if !(std::mem::replace(&mut self.cr, b == 13) && b == 0 && !self.binary_in) {
                    mac.push(b);                // but for the NUL after a CR
                }
                continue;
            }
            self.part.push(b);
            match self.part[..] {
                [_, IAC] => { mac.push(IAC); self.part.clear() }
                [_, SB] | [_, WILL..=DONT] => {}
                [_, _] => self.part.clear(),
                [_, SB, ..] => {
                    if self.part.ends_with(&[IAC, SE]) {
                        // "tell me your terminal"
                        if self.part[2..].starts_with(&[TERMINAL, 1]) {
                            net.extend_from_slice(&[IAC, SB, TERMINAL, 0]);
                            net.extend_from_slice(b"VT100");
                            net.extend_from_slice(&[IAC, SE]);
                        }
                        self.part.clear();
                    } else if self.part.len() > 512 {
                        self.part.clear();
                    }
                }
                [_, verb, option] => { self.option(verb, option, net); self.part.clear() }
                _ => self.part.clear(),
            }
        }
    }

    fn option(&mut self, verb: u8, option: u8, net: &mut Vec<u8>) {
        let mine = matches!(verb, DO | DONT);
        let yes = matches!(verb, DO | WILL) && if mine { matches!(option, BINARY | GO_AHEAD | TERMINAL) }
                                               else { matches!(option, BINARY | ECHO | GO_AHEAD) };
        let table = if mine { &mut self.ours } else { &mut self.theirs };
        let was = table.get(usize::from(option)).copied().unwrap_or(false);
        if let Some(o) = table.get_mut(usize::from(option)) {
            *o = yes;
        }
        if option == BINARY {
            if mine { self.binary_out = yes } else { self.binary_in = yes }
        }
        // agreeing to what is so already would go on for ever
        if yes != was || matches!(verb, DO | WILL) && !yes {
            net.extend_from_slice(&[IAC, match (mine, yes) { (true, true) => WILL, (true, false) => WONT, (false, true) => DO, (false, false) => DONT }, option]);
        }
    }

    fn send(&self, data: &[u8], net: &mut Vec<u8>) {
        for &b in data {
            net.push(b);
            match b {
                IAC if self.on => net.push(IAC),
                13 if self.on && !self.binary_out => net.push(0),
                _ => {}
            }
        }
    }
}

/* --- the modem --- */

#[derive(Clone, Copy, Debug, PartialEq)]
enum State {
    Command,
    Dialling,
    Online,
    /// connected, but taking commands (+++)
    Aside,
}

#[derive(Debug, PartialEq)]
enum Do {
    Dial(String),
    Answer,
    HangUp,
}

#[derive(Clone, Copy)]
enum Said { Ok = 0, Connect = 1, Ring = 2, NoCarrier = 3, Error = 4, Busy = 7 }

struct Modem {
    state: State,
    ringing: bool,
    rings: u32,
    speed: u32,
    echo: bool,
    quiet: bool,
    words: bool,
    /// the X command: which results there are
    level: u32,
    /// the &D command: what DTR going off does
    dtr: u32,
    s: [u8; 100],
    /// after "AT"; None: nothing of a command yet
    line: Option<Vec<u8>>,
    before: u8,
    last: Vec<u8>,
    last_dialled: String,
    book: PathBuf,
    plus: usize,
    typed: Instant,
    telnet: Telnet,
    to_mac: Vec<u8>,
    to_net: Vec<u8>,
    todo: Vec<Do>,
}

impl Modem {
    fn new(book: PathBuf) -> Modem {
        let mut m = Modem {
            state: State::Command, ringing: false, rings: 0, speed: 57600, echo: true, quiet: false, words: true, level: 4, dtr: 2,
            s: [0; 100], line: None, before: 0, last: vec![], last_dialled: String::new(), book, plus: 0, typed: Instant::now(),
            telnet: Telnet::default(), to_mac: vec![], to_net: vec![], todo: vec![],
        };
        m.defaults();
        m
    }

    fn defaults(&mut self) {
        (self.echo, self.quiet, self.words, self.level, self.dtr) = (true, false, true, 4, 2);
        self.s = [0; 100];
        for (n, v) in [(2, 43), (3, 13), (4, 10), (5, 8), (6, 2), (7, 50), (8, 2), (9, 6), (10, 14), (11, 95), (12, 50)] {
            self.s[n] = v;
        }
    }

    fn connected(&self) -> bool {
        matches!(self.state, State::Online | State::Aside)
    }

    fn guard(&self) -> Duration {
        Duration::from_millis(u64::from(self.s[12]) * 20)
    }

    fn text(&mut self, t: &str) {
        self.to_mac.extend_from_slice(&[self.s[3], self.s[4]]);
        self.to_mac.extend_from_slice(t.as_bytes());
        self.to_mac.extend_from_slice(&[self.s[3], self.s[4]]);
    }

    fn say(&mut self, r: Said) {
        if self.quiet {
            return;
        }
        // X0 to X2 know nothing of a busy line
        let r = if matches!(r, Said::Busy) && self.level < 3 { Said::NoCarrier } else { r };
        if !self.words {
            let code = r as u32;
            self.to_mac.extend_from_slice(format!("{code}").as_bytes());
            self.to_mac.push(self.s[3]);
            return;
        }
        let t = match r {
            Said::Ok => "OK".into(),
            Said::Connect if self.level == 0 => "CONNECT".into(),
            Said::Connect => format!("CONNECT {}", self.speed),
            Said::Ring => "RING".into(),
            Said::NoCarrier => "NO CARRIER".into(),
            Said::Error => "ERROR".into(),
            Said::Busy => "BUSY".into(),
        };
        self.text(&t);
    }

    fn typing(&mut self, data: &[u8], now: Instant) {
        if data.is_empty() {
            return;
        }
        match self.state {
            State::Dialling => {
                // a key stops a call that has not come about
                self.todo.push(Do::HangUp);
                self.state = State::Command;
                self.say(Said::NoCarrier);
            }
            State::Online => {
                self.telnet.send(data, &mut self.to_net);
                let all = data.iter().all(|b| b & 0x7F == self.s[2]);
                let first = self.plus == 0;
                self.plus = if all && self.s[2] < 128 && (!first || now.duration_since(self.typed) >= self.guard()) { self.plus + data.len() } else { 0 };
                if self.plus > 3 {
                    self.plus = 0;
                }
            }
            State::Command | State::Aside => for (i, &b) in data.iter().enumerate() {
                self.key(b & 0x7F);
                if !matches!(self.state, State::Command | State::Aside) {
                    // what follows the command's end goes to the other side
                    let rest: Vec<u8> = data[i + 1..].iter().copied().skip_while(|b| *b & 0x7F == self.s[4]).collect();
                    if self.state == State::Online && !rest.is_empty() {
                        self.telnet.send(&rest, &mut self.to_net);
                    }
                    break;
                }
            },
        }
        self.typed = now;
    }

    fn key(&mut self, b: u8) {
        if self.echo {
            self.to_mac.push(b);
        }
        let (cr, back) = (self.s[3], self.s[5]);
        if let Some(line) = &mut self.line {
            if b == cr {
                let line = self.line.take().unwrap_or_default();
                self.last = line.clone();
                self.run(&line);
            } else if b == back {
                line.pop();
            } else if b >= 32 {
                line.push(b);
                if line.len() > 300 {
                    self.line = None;
                    self.say(Said::Error);
                }
            }
        } else {
            match (self.before.to_ascii_uppercase(), b.to_ascii_uppercase()) {
                (b'A', b'T') => { self.line = Some(vec![]); self.before = 0; return }
                (b'A', b'/') => { let l = self.last.clone(); self.before = 0; self.run(&l); return }
                _ => {}
            }
        }
        self.before = b;
    }

    fn number(&mut self, name: &str) -> Option<String> {
        std::fs::read_to_string(&self.book).ok()?.lines()
            .find_map(|l| l.split_once('\t').filter(|(n, _)| *n == name).map(|(_, a)| a.to_string()))
    }

    /// AT&Z1=bbs.example.com: a number to keep, dialled with ATDS1.
    fn keep(&mut self, name: &str, number: &str) -> std::io::Result<()> {
        let old = std::fs::read_to_string(&self.book).unwrap_or_default();
        let mut text: String = old.lines().filter(|l| l.split('\t').next() != Some(name)).map(|l| format!("{l}\n")).collect();
        if !number.is_empty() {
            text += &format!("{name}\t{number}\n");
        }
        let new = self.book.with_extension("new");
        std::fs::write(&new, text)?;
        std::fs::rename(new, &self.book)
    }

    /// One command line, without its "AT".
    fn run(&mut self, line: &[u8]) {
        let text = String::from_utf8_lossy(line).to_string();
        let t: Vec<char> = text.chars().collect();
        let mut i = 0;
        fn digits(t: &[char], i: &mut usize) -> Option<u32> {
            let at = (*i).min(t.len());
            *i = at;
            while t.get(*i).is_some_and(char::is_ascii_digit) { *i += 1 }
            t[at..*i].iter().collect::<String>().parse().ok()
        }
        while i < t.len() {
            let c = t[i].to_ascii_uppercase();
            i += 1;
            match c {
                ' ' => {}
                'D' => return self.dial(&t[i..].iter().collect::<String>()),
                'A' => {
                    if self.ringing { self.todo.push(Do::Answer) } else { self.say(Said::NoCarrier) }
                    return;
                }
                'O' if self.state == State::Aside => {
                    self.state = State::Online;
                    return self.say(Said::Connect);
                }
                'S' => {
                    let n = digits(&t, &mut i).unwrap_or(0) as usize;
                    match (t.get(i), self.s.get(n).copied()) {
                        (_, None) => return self.say(Said::Error),
                        (Some('?'), Some(v)) => { i += 1; self.text(&format!("{v:03}")) }
                        (Some('='), _) => {
                            i += 1;
                            match digits(&t, &mut i) {
                                Some(v @ 0..=255) => self.s[n] = v as u8,
                                None => self.s[n] = 0,
                                _ => return self.say(Said::Error),
                            }
                        }
                        _ => {}
                    }
                }
                '&' => {
                    let c = t.get(i).copied().unwrap_or(' ').to_ascii_uppercase();
                    i += 1;
                    let n = digits(&t, &mut i);
                    match c {
                        'F' => self.defaults(),
                        'D' => self.dtr = n.unwrap_or(0),
                        'Z' if t.get(i) == Some(&'=') => {
                            let number: String = t[i + 1..].iter().collect();
                            let kept = self.keep(&n.unwrap_or(0).to_string(), number.trim());
                            return self.say(if kept.is_ok() { Said::Ok } else { Said::Error });
                        }
                        _ => {}
                    }
                }
                // makers' own commands: taken, and nothing to do for them
                '%' | '\\' | '-' | '*' | ')' | ':' | '#' | '"' => { i += 1; digits(&t, &mut i); }
                '+' => {
                    let rest: String = t[i..].iter().take_while(|c| **c != ';').collect();
                    i += rest.chars().count() + 1;
                    match rest.to_ascii_uppercase().as_str() {
                        "FCLASS?" | "FCLASS=?" => self.text("0"),   // data, no fax
                        r if r.starts_with("FCLASS=") && r != "FCLASS=0" => return self.say(Said::Error),
                        "GMI" | "GMI?" | "GMM" | "GMM?" => self.text(ID),
                        _ => {}
                    }
                }
                _ => {
                    let n = digits(&t, &mut i).unwrap_or(0);
                    match (c, n) {
                        ('E', 0 | 1) => self.echo = n == 1,
                        ('Q', _) => self.quiet = n == 1,
                        ('V', 0 | 1) => self.words = n == 1,
                        ('X', 0..=9) => self.level = n,
                        ('I', _) => self.text(ID),
                        ('H', 0) => self.drop_call(),
                        ('Z', _) => { self.drop_call(); self.defaults() }
                        ('E' | 'V' | 'X', _) => return self.say(Said::Error),
                        (c, _) if !c.is_ascii_alphabetic() => return self.say(Said::Error),
                        _ => {}         // loudspeaker, pulse or tone, line speeds
                    }
                }
            }
        }
        self.say(Said::Ok);
    }

    fn drop_call(&mut self) {
        if self.connected() || self.ringing {
            self.todo.push(Do::HangUp);
        }
        self.state = State::Command;
        (self.ringing, self.plus) = (false, 0);
    }

    fn dial(&mut self, how: &str) {
        if self.connected() || self.ringing {
            return self.say(Said::Error);
        }
        let how = how.trim();
        let up = how.to_ascii_uppercase();
        let kept = up.strip_prefix('S').map(|r| r.trim_start_matches('=').trim().to_string()).filter(|r| !r.is_empty() && r.bytes().all(|b| b.is_ascii_digit()));
        let number = if up == "L" {
            self.last_dialled.clone()
        } else if let Some(n) = kept {
            self.number(&n).unwrap_or_default()
        } else {
            how.strip_prefix(['T', 'P', 't', 'p']).unwrap_or(how).trim().into()
        };
        if number.is_empty() {
            return self.say(Said::NoCarrier);
        }
        self.last_dialled = number.clone();
        self.state = State::Dialling;
        self.todo.push(Do::Dial(number));
    }

    /// The line is up: the other side answered, or this one did.
    fn up(&mut self) {
        self.state = State::Online;
        (self.ringing, self.rings, self.plus) = (false, 0, 0);
        self.telnet = Telnet::default();
        self.say(Said::Connect);
    }

    /// The other side hung up, or did not answer.
    fn down(&mut self, why: Said) {
        let was = self.connected() || self.state == State::Dialling;
        self.state = State::Command;
        (self.ringing, self.rings, self.plus) = (false, 0, 0);
        self.to_net.clear();
        if was {
            self.say(why);
        }
    }

    fn ring(&mut self) {
        self.ringing = true;
        self.rings += 1;
        self.s[1] = self.rings.min(255) as u8;
        self.say(Said::Ring);
        if self.s[0] > 0 && self.rings >= u32::from(self.s[0]) {
            self.todo.push(Do::Answer);
        }
    }

    fn dtr_off(&mut self) {
        if self.dtr == 0 {
            return;
        }
        if self.state == State::Dialling || self.connected() && self.dtr != 1 {
            self.todo.push(Do::HangUp);
            self.down(Said::NoCarrier);
        } else if self.state == State::Online {
            self.state = State::Aside;
            self.say(Said::Ok);
        }
        self.line = None;
    }

    fn tick(&mut self, now: Instant) {
        if self.state == State::Online && self.plus == 3 && now.duration_since(self.typed) >= self.guard() {
            self.plus = 0;
            self.state = State::Aside;
            self.say(Said::Ok);
        }
    }
}

/* --- the port and the network --- */

struct Port {
    path: PathBuf,
    stop: Arc<AtomicBool>,
}

static PORT_NOW: Mutex<Option<Port>> = Mutex::new(None);

/// Switch the modem on; the terminal that macrt opens as the serial port.
pub fn start(state: &Path) -> Result<PathBuf, String> {
    let mut now = PORT_NOW.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(p) = &*now {
        return Ok(p.path.clone());
    }
    let (master, slave, path) = terminal().map_err(|e| e.to_string())?;
    let stop = Arc::new(AtomicBool::new(false));
    let modem = Modem::new(state.join("modem-numbers"));
    let ends = stop.clone();
    std::thread::Builder::new().name("modem".into()).spawn(move || {
        serve(modem, master, &ends, ("0.0.0.0", PORT));
        drop(slave);            // held: without anyone at it, it would be gone
    }).map_err(|e| e.to_string())?;
    *now = Some(Port { path: path.clone(), stop });
    Ok(path)
}

pub fn stop() {
    if let Some(p) = PORT_NOW.lock().unwrap_or_else(|e| e.into_inner()).take() {
        p.stop.store(true, Ordering::Relaxed);
    }
}

fn terminal() -> std::io::Result<(OwnedFd, OwnedFd, PathBuf)> {
    let (mut m, mut s) = (0, 0);
    let mut name = [0 as libc::c_char; 128];
    // SAFETY: openpty fills the two descriptors and the name (a path of
    // /dev/pts, far shorter than 128); the termios is written before it is
    // read; the descriptors are owned from here on.
    unsafe {
        if libc::openpty(&mut m, &mut s, name.as_mut_ptr(), std::ptr::null(), std::ptr::null()) < 0 {
            return Err(std::io::Error::last_os_error());
        }
        let (m, s) = (OwnedFd::from_raw_fd(m), OwnedFd::from_raw_fd(s));
        let mut t: libc::termios = std::mem::zeroed();
        libc::tcgetattr(s.as_raw_fd(), &mut t);
        libc::cfmakeraw(&mut t);
        t.c_cflag |= libc::HUPCL;               // until macrt says otherwise
        libc::cfsetspeed(&mut t, libc::B57600);
        libc::tcsetattr(s.as_raw_fd(), libc::TCSANOW, &t);
        for fd in [m.as_raw_fd(), s.as_raw_fd()] {
            libc::fcntl(fd, libc::F_SETFD, libc::FD_CLOEXEC);
        }
        libc::fcntl(m.as_raw_fd(), libc::F_SETFL, libc::O_RDWR | libc::O_NONBLOCK);
        let path = std::ffi::CStr::from_ptr(name.as_ptr()).to_string_lossy().to_string();
        Ok((m, s, path.into()))
    }
}

/// The port as macrt has set it: DTR and the speed.
fn lines(master: RawFd) -> (bool, u32) {
    // SAFETY: a zeroed termios is a valid one; tcgetattr fills it.
    let t = unsafe {
        let mut t: libc::termios = std::mem::zeroed();
        libc::tcgetattr(master, &mut t);
        t
    };
    // SAFETY: reads a field.
    let speed = match unsafe { libc::cfgetospeed(&t) } {
        libc::B300 => 300, libc::B600 => 600, libc::B1200 => 1200, libc::B2400 => 2400, libc::B4800 => 4800, libc::B9600 => 9600,
        libc::B19200 => 19200, libc::B38400 => 38400, libc::B115200 => 115200, libc::B230400 => 230400, _ => 57600,
    };
    (t.c_cflag & libc::HUPCL == 0, speed)
}

fn wait(fds: &mut [libc::pollfd], ms: i32) {
    // SAFETY: the slice's own pointer and length.
    unsafe { libc::poll(fds.as_mut_ptr(), fds.len() as libc::nfds_t, ms) };
}

/// Written as far as it goes. False: the other end is gone.
fn flush(to: &mut impl Write, from: &mut Vec<u8>) -> bool {
    while !from.is_empty() {
        match to.write(from) {
            Ok(0) => return false,
            Ok(n) => { from.drain(..n); }
            Err(e) if e.kind() == ErrorKind::Interrupted => {}
            Err(e) => return e.kind() == ErrorKind::WouldBlock,
        }
    }
    true
}

fn serve(mut m: Modem, master: OwnedFd, stop: &AtomicBool, at: (&str, u16)) {
    let mut port = std::fs::File::from(master);
    let mut net: Option<TcpStream> = None;
    let mut listener: Option<TcpListener> = None;
    let mut called: Option<Receiver<Called>> = None;
    let (mut dtr, mut rang, mut tried) = (false, Instant::now(), None::<Instant>);
    let mut buf = [0u8; 2048];
    while !stop.load(Ordering::Relaxed) {
        let (on, speed) = lines(port.as_raw_fd());
        m.speed = speed;
        if dtr && !on {
            m.dtr_off();
        }
        dtr = on;
        // the telephone rings only where a program has the port open
        if !dtr || net.is_some() || called.is_some() {
            listener = None;
        } else if listener.is_none() && tried.is_none_or(|t| t.elapsed() > Duration::from_secs(5)) {
            tried = Some(Instant::now());
            listener = TcpListener::bind(at).and_then(|l| l.set_nonblocking(true).map(|_| l)).ok();
        }
        let mut fds = vec![libc::pollfd { fd: port.as_raw_fd(), events: 0, revents: 0 }];
        if m.to_net.len() < WAITING { fds[0].events |= libc::POLLIN }
        if !m.to_mac.is_empty() { fds[0].events |= libc::POLLOUT }
        if let Some(n) = &net {
            let mut events = 0;
            if m.state == State::Online && m.to_mac.len() < WAITING { events |= libc::POLLIN }
            if !m.to_net.is_empty() { events |= libc::POLLOUT }
            // without any wish poll still tells of a line that is gone, and
            // would do so at once each time: only the clock then
            if events != 0 { fds.push(libc::pollfd { fd: n.as_raw_fd(), events, revents: 0 }) }
        }
        if let Some(l) = &listener { fds.push(libc::pollfd { fd: l.as_raw_fd(), events: libc::POLLIN, revents: 0 }) }
        wait(&mut fds, if dtr || net.is_some() || called.is_some() { 100 } else { 500 });
        let now = Instant::now();

        if fds[0].revents & libc::POLLIN != 0 && let Ok(n) = port.read(&mut buf) {
            m.typing(&buf[..n], now);
        }
        m.tick(now);
        if m.state == State::Online && m.to_mac.len() < WAITING && let Some(n) = &mut net {
            match n.read(&mut buf) {
                Ok(0) => { net = None; m.down(Said::NoCarrier) }
                Ok(k) => {
                    let (mut mac, mut answer) = (vec![], vec![]);
                    m.telnet.receive(&buf[..k], &mut mac, &mut answer);
                    m.to_mac.append(&mut mac);
                    m.to_net.append(&mut answer);
                }
                Err(e) if matches!(e.kind(), ErrorKind::WouldBlock | ErrorKind::Interrupted) => {}
                Err(_) => { net = None; m.down(Said::NoCarrier) }
            }
        }
        if let Some(l) = &listener && let Ok((n, _)) = l.accept() && n.set_nonblocking(true).is_ok() && n.set_nodelay(true).is_ok() {
            net = Some(n);
            m.rings = 0;
            m.ring();
            rang = now;
        }
        if m.ringing && now.duration_since(rang) >= Duration::from_secs(4) {
            rang = now;
            // the caller gave up, or nobody answers
            let gone = net.as_ref().is_none_or(|n| matches!(n.peek(&mut [0]), Ok(0)));
            if gone || m.rings >= 15 { net = None; m.down(Said::NoCarrier) } else { m.ring() }
        }
        match called.as_ref().map(Receiver::try_recv) {
            Some(Ok(Called::Connected(n))) => {
                called = None;
                if n.set_nonblocking(true).is_ok() && n.set_nodelay(true).is_ok() { net = Some(n); m.up() } else { m.down(Said::NoCarrier) }
            }
            Some(Ok(c)) => { called = None; m.down(if matches!(c, Called::Busy) { Said::Busy } else { Said::NoCarrier }) }
            Some(Err(std::sync::mpsc::TryRecvError::Disconnected)) => { called = None; m.down(Said::NoCarrier) }
            _ => {}
        }
        for d in std::mem::take(&mut m.todo) {
            match d {
                Do::Dial(number) => {
                    let to = addresses(&number);
                    let (tx, rx) = channel();
                    if to.is_empty() {
                        m.down(Said::NoCarrier);
                    } else if std::thread::Builder::new().spawn(move || { let _ = tx.send(call(to)); }).is_ok() {
                        called = Some(rx);
                    } else {
                        m.down(Said::NoCarrier);
                    }
                }
                Do::Answer => if net.is_some() { m.up() } else { m.say(Said::NoCarrier) },
                Do::HangUp => {
                    if let Some(n) = &mut net { flush(n, &mut m.to_net); }
                    m.to_net.clear();
                    (net, called) = (None, None);
                }
            }
        }
        if let Some(n) = &mut net && m.connected() && !flush(n, &mut m.to_net) {
            net = None;
            m.down(Said::NoCarrier);
        }
        flush(&mut port, &mut m.to_mac);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn modem() -> Modem {
        Modem::new(std::env::temp_dir().join(format!("encored-modem-{}-{:?}", std::process::id(), std::thread::current().id())))
    }

    fn said(m: &mut Modem, typed: &str) -> String {
        m.typing(typed.as_bytes(), Instant::now());
        String::from_utf8(std::mem::take(&mut m.to_mac)).unwrap()
    }

    #[test]
    fn numbers_are_addresses() {
        let a = |s: &str| addresses(s).iter().map(|(h, p)| format!("{h}:{p}")).collect::<Vec<_>>().join(" ");
        assert_eq!(a("BBS.Example.com"), "bbs.example.com:23");
        assert_eq!(a(" bbs.example.com:2323"), "bbs.example.com:2323");
        assert_eq!(a("bbs.example.com 6502"), "bbs.example.com:6502");
        assert_eq!(a("192.168.1.20"), "192.168.1.20:6400 192.168.1.20:23");
        assert_eq!(a("192168001020"), "192.168.1.20:6400 192.168.1.20:23");
        assert_eq!(a("192*168*1*20#5000"), "192.168.1.20:5000");
        for bad in ["", "555-1212", "1 (212) 555 1212", "192.168.1", "300.1.1.1", "bbs:0", "bbs:x", "a/b.com", "1.2.3.4:99999", "999999999999", "bad\u{e9}.com"] {
            assert_eq!(a(bad), "", "{bad}");
        }
    }

    #[test]
    fn commands_are_answered_as_a_modem_does() {
        let mut m = modem();
        assert_eq!(said(&mut m, "AT\r"), "AT\r\r\nOK\r\n");
        assert_eq!(said(&mut m, "ate0\r"), "ate0\r\r\nOK\r\n");
        assert_eq!(said(&mut m, "AT&F1E0Q0V1W2S95=47&C1&D2\\N3%C1+FCLASS=0;S0=2\r"), "\r\nOK\r\n");
        assert_eq!(said(&mut m, "ATS0?S12?\r"), "\r\n002\r\n\r\n050\r\n\r\nOK\r\n");
        assert_eq!(said(&mut m, "A/"), "\r\n002\r\n\r\n050\r\n\r\nOK\r\n");
        for bad in ["ATS999=1\r", "ATS1=70000\r", "ATE7\r", "AT!\r", "AT+FCLASS=1\r"] {
            assert_eq!(said(&mut m, bad), "\r\nERROR\r\n", "{bad}");
        }
        assert_eq!(said(&mut m, &format!("AT{}", "x".repeat(400))), "\r\nERROR\r\n");
        assert_eq!(said(&mut m, "\rATV0\r"), "0\r");
        assert_eq!(said(&mut m, "ATV1Q1\r"), "");
        assert_eq!(said(&mut m, "ATQ0A\r"), "\r\nNO CARRIER\r\n");
        assert_eq!(said(&mut m, "ATI\r"), format!("\r\n{ID}\r\n\r\nOK\r\n"));
        for odd in ["AT&\r", "AT%\r", "AT+\r", "ATS\r", "AT&Z\r", "ATDS\r", "ATD\r"] {
            said(&mut m, odd);                  // cut off: no panic
            m = modem();
        }
    }

    #[test]
    fn numbers_are_kept() {
        let mut m = modem();
        said(&mut m, "ATE0&Z1=bbs.example.com:23\r");
        said(&mut m, "AT&Z2=10.0.0.2\r");
        assert_eq!(said(&mut m, "ATDS1\r"), "");
        assert_eq!(std::mem::take(&mut m.todo), [Do::Dial("bbs.example.com:23".into())]);
        m.down(Said::Busy);
        assert_eq!(said(&mut m, "ATDL\r"), "\r\nBUSY\r\n");
        assert_eq!(std::mem::take(&mut m.todo), [Do::Dial("bbs.example.com:23".into())]);
        assert_eq!(said(&mut m, "x"), "\r\nNO CARRIER\r\n");            // a key stops it
        assert_eq!(std::mem::take(&mut m.todo), [Do::HangUp]);
        said(&mut m, "AT&Z1=\r");
        assert_eq!(said(&mut m, "ATDS1\r"), "\r\nNO CARRIER\r\n");
        assert_eq!(std::fs::read_to_string(&m.book).unwrap(), "2\t10.0.0.2\n");
        std::fs::remove_file(&m.book).unwrap();
    }

    #[test]
    fn plus_plus_plus_between_two_pauses() {
        let mut m = modem();
        m.up();
        let t = Instant::now();
        let s = Duration::from_secs(1);
        m.typed = t;
        m.typing(b"a+++b", t + s * 2);
        m.typing(b"+++", t + s * 2);                  // no pause before it
        m.tick(t + s * 9);
        assert_eq!(m.state, State::Online);
        m.typing(b"+", t + s * 11);
        m.typing(b"++", t + s * 11);
        m.tick(t + s * 11);
        assert_eq!(m.state, State::Online);
        m.tick(t + s * 12);
        assert_eq!(m.state, State::Aside);
        m.to_mac.clear();
        assert_eq!(said(&mut m, "ATE0O\r"), "ATE0O\r\r\nCONNECT 57600\r\n");
        assert_eq!(m.state, State::Online);
        m.dtr_off();
        assert_eq!((m.state, std::mem::take(&mut m.todo)), (State::Command, vec![Do::HangUp]));
    }

    #[test]
    fn telnet_is_taken_apart_however_it_is_cut() {
        let input = [IAC, DO, TERMINAL, IAC, WILL, ECHO, IAC, WILL, ECHO, IAC, DO, 31, IAC, SB, TERMINAL, 1, IAC, SE,
                     b'h', IAC, IAC, 13, 0, b'i', IAC, 241, IAC, DO, 200, IAC, DONT, BINARY];
        let mut want = vec![IAC, WILL, TERMINAL, IAC, DO, ECHO, IAC, WONT, 31, IAC, SB, TERMINAL, 0];
        want.extend_from_slice(b"VT100");
        want.extend_from_slice(&[IAC, SE, IAC, WONT, 200]);
        for size in 1..input.len() {
            let (mut t, mut mac, mut net) = (Telnet::default(), vec![], vec![]);
            input.chunks(size).for_each(|c| t.receive(c, &mut mac, &mut net));
            assert_eq!((mac.as_slice(), net.as_slice()), (&[b'h', IAC, 13, b'i'][..], want.as_slice()), "{size}");
            net.clear();
            t.send(&[IAC, 13, b'x'], &mut net);
            assert_eq!(net, [IAC, IAC, 13, 0, b'x']);
        }
        // two modems: nothing is changed, whatever it is
        let (mut t, mut mac, mut net) = (Telnet::default(), vec![], vec![]);
        t.receive(&[0x7E, IAC, DO, 13, 0], &mut mac, &mut net);
        t.send(&[IAC, 13], &mut net);
        assert_eq!((mac, net), (vec![0x7E, IAC, DO, 13, 0], vec![IAC, 13]));
        // a server that never ends its command
        let mut t = Telnet::default();
        t.receive(&[IAC, SB], &mut vec![], &mut vec![]);
        t.receive(&vec![b'x'; 100_000], &mut vec![], &mut vec![]);
        assert!(t.part.capacity() < 4096);
    }

    /// Two modems call each other through real terminals and the network.
    #[test]
    fn a_call_from_one_to_the_other() {
        let free = TcpListener::bind("127.0.0.1:0").unwrap().local_addr().unwrap().port();
        let stop = Arc::new(AtomicBool::new(false));
        let ends: Vec<_> = [free, 0].iter().map(|p| {
            let (master, slave, _) = terminal().unwrap();
            let (stop, p) = (stop.clone(), *p);
            let t = std::thread::spawn(move || serve(modem(), master, &stop, ("127.0.0.1", p)));
            // SAFETY: as in terminal(); a program in Mac OS opens the port.
            unsafe { libc::fcntl(slave.as_raw_fd(), libc::F_SETFL, libc::O_RDWR | libc::O_NONBLOCK) };
            dtr(&slave, true);
            (std::fs::File::from(slave), t)
        }).collect();
        fn dtr(s: &impl AsRawFd, on: bool) {
            // SAFETY: a termios filled before it is changed.
            unsafe {
                let mut t: libc::termios = std::mem::zeroed();
                libc::tcgetattr(s.as_raw_fd(), &mut t);
                if on { t.c_cflag &= !libc::HUPCL } else { t.c_cflag |= libc::HUPCL }
                libc::tcsetattr(s.as_raw_fd(), libc::TCSANOW, &t);
            }
        }
        fn until(mut f: &std::fs::File, end: &[u8]) -> Vec<u8> {
            let (mut got, t) = (vec![], Instant::now());
            while !got.ends_with(end) {
                assert!(t.elapsed() < Duration::from_secs(20), "waiting for {:?}, got {:?}", String::from_utf8_lossy(end), String::from_utf8_lossy(&got));
                let mut b = [0u8; 4096];
                match f.read(&mut b) { Ok(n) => got.extend_from_slice(&b[..n]), Err(_) => std::thread::sleep(Duration::from_millis(5)) }
            }
            got
        }
        let (mut a, mut b) = (&ends[0].0, &ends[1].0);
        a.write_all(b"ATE0S0=1\r").unwrap();
        until(a, b"OK\r\n");
        b.write_all(format!("ATE0DT127*0*0*1#{free}\r").as_bytes()).unwrap();
        until(a, b"RING\r\n\r\nCONNECT 57600\r\n");
        until(b, b"CONNECT 57600\r\n");
        // every byte, both ways at once, more than any buffer holds
        let all: Vec<u8> = (0..200_000u32).map(|i| (i * 7 + i / 256) as u8).collect();
        std::thread::scope(|s| {
            for (mut from, to) in [(a, b), (b, a)] {
                let all = &all;
                s.spawn(move || {
                    let mut at = 0;
                    while at < all.len() {
                        match from.write(&all[at..]) { Ok(n) => at += n, Err(_) => std::thread::sleep(Duration::from_millis(1)) }
                    }
                });
                s.spawn(move || {
                    let (mut got, t) = (vec![], Instant::now());
                    let mut b = [0u8; 4096];
                    let mut to = to;
                    while got.len() < all.len() && t.elapsed() < Duration::from_secs(60) {
                        match to.read(&mut b) { Ok(n) => got.extend_from_slice(&b[..n]), Err(_) => std::thread::sleep(Duration::from_millis(1)) }
                    }
                    assert!(got == *all, "{} of {} bytes", got.len(), all.len());
                });
            }
        });
        dtr(b, false);                      // the program ends
        until(a, b"NO CARRIER\r\n");
        until(b, b"NO CARRIER\r\n");
        // nobody there any more: the port is closed
        dtr(a, false);
        std::thread::sleep(Duration::from_millis(300));
        assert!(TcpStream::connect(("127.0.0.1", free)).is_err());
        stop.store(true, Ordering::Relaxed);
        for (_, t) in ends { t.join().unwrap() }
    }
}
