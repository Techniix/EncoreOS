// SPDX-License-Identifier: GPL-2.0-or-later
//! `sudo` in the Linux system, so that `sudo apt install gimp` works in the
//! Terminal.
//!
//! Linux programs run as the `linux` user in a sandbox where nothing can
//! gain rights. EncoreOS's sudo there (rootfs usr/lib/encoreos/linux/sudo.py)
//! sends its command here; the person is asked in Mac OS (Linux Windows
//! shows the question from a linux.poll event and answers with linux.allow),
//! and the command runs as root *of the Linux system only*: its own /dev and
//! processes, /proc/sys and the like read-only, and just the rights apt and
//! dpkg use, so it cannot reach EncoreOS, the PC's disks or Mac OS.
//!
//! A yes counts for 15 minutes in the terminal it was given for, as sudo's
//! own does. No answer within two minutes is a no.
//!
//! Protocol on the socket: a 4-byte big-endian length, sent with the
//! client's files 0, 1 and 2 (SCM_RIGHTS); that many bytes of NUL-separated
//! fields: "tty" or "files", rows, columns, TERM, LANG, working directory,
//! how many NAME=VALUE follow, those, the command. Answers are lines:
//! "asking" (the question is on the Mac's screen), then "denied TEXT",
//! "failed TEXT", or "started" (with the command's new
//! terminal attached for "tty") and then "exit N". When the client hangs up
//! the command is ended.

use std::io::{Read, Write};
use std::os::fd::{AsRawFd, FromRawFd, OwnedFd, RawFd};
use std::os::unix::net::{UnixListener, UnixStream};
use std::os::unix::process::{CommandExt, ExitStatusExt};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::{Arc, Mutex, mpsc};
use std::time::{Duration, Instant};

const ANSWER_WITHIN: Duration = Duration::from_secs(120);
const YES_LASTS: Duration = Duration::from_secs(15 * 60);
const REQUEST_MAX: usize = 1 << 20;

/// What apt, dpkg and packages' install scripts use, and nothing that
/// reaches outside the Linux system's own files and processes.
const RIGHTS: &[&str] = &["CAP_CHOWN", "CAP_DAC_OVERRIDE", "CAP_FOWNER", "CAP_FSETID", "CAP_KILL", "CAP_SETGID",
                          "CAP_SETUID", "CAP_SETPCAP", "CAP_SETFCAP", "CAP_SYS_CHROOT", "CAP_AUDIT_WRITE"];

struct Waiting {
    id: u64,
    text: String,
    shown: bool,
    answer: mpsc::Sender<bool>,
}

#[derive(Default)]
struct Inner {
    last: u64,
    waiting: Vec<Waiting>,
    /// terminals a yes was given for, and until when
    allowed: Vec<(u64, Instant)>,
    /// a command has ended: apps may have come or gone
    ended: bool,
}

/// The questions waiting for Mac OS.
#[derive(Clone, Default)]
pub struct Asks {
    inner: Arc<Mutex<Inner>>,
}

impl Asks {
    /// Questions Mac OS has not been shown yet, as events for linux.poll:
    /// "ask ID COMMAND" (percent-encoded like the window server's text).
    /// And "apps" once a command has ended, for Mac OS to list them again.
    pub fn events(&self) -> Vec<String> {
        let mut g = self.inner.lock().unwrap();
        let apps = std::mem::take(&mut g.ended).then(|| "apps".to_string());
        g.waiting.iter_mut().filter(|w| !w.shown).map(|w| {
            w.shown = true;
            format!("ask {} {}", w.id, crate::linuxwin::encode(&w.text))
        }).chain(apps).collect()
    }

    /// Has Mac OS list the apps again: how their icons look was changed.
    pub fn look_again(&self) {
        self.inner.lock().unwrap().ended = true;
    }

    /// The person's answer. False when the question is no longer open.
    pub fn answer(&self, id: u64, yes: bool) -> bool {
        let mut g = self.inner.lock().unwrap();
        match g.waiting.iter().position(|w| w.id == id) {
            Some(i) => g.waiting.remove(i).answer.send(yes).is_ok(),
            None => false,
        }
    }

    /// Asks, unless this terminal (its device number) has a yes that still
    /// counts, and waits; `gone` tells when nobody waits for it any more.
    fn ask(&self, text: &str, terminal: Option<u64>, asking: impl FnOnce(), gone: impl Fn() -> bool) -> bool {
        let (tx, rx) = mpsc::channel();
        let id = {
            let mut g = self.inner.lock().unwrap();
            g.allowed.retain(|a| a.1 > Instant::now());
            if terminal.is_some_and(|t| g.allowed.iter().any(|a| a.0 == t)) {
                return true;
            }
            g.last += 1;
            let id = g.last;
            g.waiting.push(Waiting { id, text: text.into(), shown: false, answer: tx });
            id
        };
        asking();
        let start = Instant::now();
        let mut yes = false;
        while start.elapsed() < ANSWER_WITHIN && !gone() {
            if let Ok(a) = rx.recv_timeout(Duration::from_millis(200)) {
                yes = a;
                break;
            }
        }
        let mut g = self.inner.lock().unwrap();
        g.waiting.retain(|w| w.id != id);
        if let (true, Some(t)) = (yes, terminal) {
            g.allowed.push((t, Instant::now() + YES_LASTS));
        }
        yes
    }
}

struct Request {
    terminal: bool,
    rows: u16,
    cols: u16,
    term: String,
    lang: String,
    cwd: String,
    env: Vec<(String, String)>,
    command: Vec<String>,
}

fn parse(data: &[u8]) -> Option<Request> {
    let f: Vec<String> = data.split(|&b| b == 0).map(|p| String::from_utf8(p.to_vec()).ok()).collect::<Option<_>>()?;
    let n: usize = f.get(6)?.parse().ok()?;
    let command = f.get(7usize.checked_add(n)?..)?.to_vec();
    if command.first().is_none_or(|c| c.is_empty()) {
        return None;
    }
    let env = f[7..7 + n].iter().map(|e| e.split_once('=').map(|(k, v)| (k.to_string(), v.to_string()))).collect::<Option<_>>()?;
    Some(Request { terminal: f[0] == "tty", rows: f[1].parse().ok()?, cols: f[2].parse().ok()?, term: f[3].clone(),
                   lang: f[4].clone(), cwd: f[5].clone(), env, command })
}

/// The command as the person would have typed it, for the question.
/// Control characters cannot disguise it.
fn shown(command: &[String]) -> String {
    let words: Vec<String> = command.iter().map(|w| {
        let w: String = w.chars().map(|c| if c.is_control() { '?' } else { c }).collect();
        if w.is_empty() || w.contains([' ', '\'', '"', ';', '&', '|', '$', '`']) { format!("'{w}'") } else { w }
    }).collect();
    let all = words.join(" ");
    if all.chars().count() > 150 { all.chars().take(147).collect::<String>() + "..." } else { all }
}

/// The command line that runs it as the Linux system's root.
fn sandbox(root: &Path, home: &Path, r: &Request) -> Command {
    let mut c = Command::new("bwrap");
    c.arg("--bind").arg(root).args(["/", "--dev", "/dev", "--proc", "/proc"]);
    // root's own files under /proc that reach the whole PC
    for p in ["/proc/sys", "/proc/irq", "/proc/bus", "/proc/fs", "/proc/sysrq-trigger"] {
        c.args(["--ro-bind-try", p, p]);
    }
    c.args(["--ro-bind", "/sys", "/sys", "--tmpfs", "/tmp", "--tmpfs", "/run", "--dir", "/run/lock"]);
    c.args(["--ro-bind-try", "/etc/resolv.conf", "/etc/resolv.conf"]);
    c.arg("--bind").arg(home).arg("/home/linux");
    c.args(["--unshare-pid", "--unshare-ipc", "--unshare-uts", "--die-with-parent", "--cap-drop", "ALL"]);
    for cap in RIGHTS {
        c.args(["--cap-add", cap]);
    }
    // a folder only the client's sandbox has (/tmp, /run) is not there
    let there = r.cwd.starts_with('/') && match r.cwd.strip_prefix("/home/linux") {
        Some(rest) => home.join(rest.trim_start_matches('/')).is_dir(),
        None => root.join(r.cwd.trim_start_matches('/')).is_dir(),
    };
    c.args(["--chdir", if there { &r.cwd } else { "/" }, "--clearenv"]);
    for (k, v) in [("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"), ("HOME", "/root"),
                   ("USER", "root"), ("LOGNAME", "root"), ("SHELL", "/bin/bash"), ("SUDO_USER", "linux"),
                   ("TERM", &r.term), ("LANG", &r.lang)] {
        c.args(["--setenv", k, v]);
    }
    for (k, v) in &r.env {
        c.args(["--setenv", k, v]);
    }
    c.arg("--").args(&r.command);
    c
}

/// Reads once, taking files sent along (at most three).
fn read_with_files(s: &UnixStream, buf: &mut [u8]) -> std::io::Result<(usize, Vec<OwnedFd>)> {
    let mut space = [0u64; 8];          // aligned, room for three files
    let mut iov = libc::iovec { iov_base: buf.as_mut_ptr().cast(), iov_len: buf.len() };
    // SAFETY: the pointers are to live buffers of the lengths given; the
    // files received are new and owned by nobody else.
    unsafe {
        let mut m: libc::msghdr = std::mem::zeroed();
        m.msg_iov = &mut iov;
        m.msg_iovlen = 1;
        m.msg_control = space.as_mut_ptr().cast();
        m.msg_controllen = libc::CMSG_SPACE(12) as _;
        let n = libc::recvmsg(s.as_raw_fd(), &mut m, libc::MSG_CMSG_CLOEXEC);
        if n < 0 {
            return Err(std::io::Error::last_os_error());
        }
        let mut files = Vec::new();
        let mut c = libc::CMSG_FIRSTHDR(&m);
        while !c.is_null() {
            if (*c).cmsg_level == libc::SOL_SOCKET && (*c).cmsg_type == libc::SCM_RIGHTS {
                let count = ((*c).cmsg_len as usize - libc::CMSG_LEN(0) as usize) / 4;
                for i in 0..count {
                    files.push(OwnedFd::from_raw_fd(libc::CMSG_DATA(c).cast::<RawFd>().add(i).read_unaligned()));
                }
            }
            c = libc::CMSG_NXTHDR(&m, c);
        }
        Ok((n as usize, files))
    }
}

fn write_with_file(s: &UnixStream, data: &[u8], file: &OwnedFd) -> std::io::Result<()> {
    let mut space = [0u64; 4];
    let mut iov = libc::iovec { iov_base: data.as_ptr().cast_mut().cast(), iov_len: data.len() };
    // SAFETY: as above; sendmsg only reads the data.
    let n = unsafe {
        let mut m: libc::msghdr = std::mem::zeroed();
        m.msg_iov = &mut iov;
        m.msg_iovlen = 1;
        m.msg_control = space.as_mut_ptr().cast();
        m.msg_controllen = libc::CMSG_SPACE(4) as _;
        let c = libc::CMSG_FIRSTHDR(&m);
        (*c).cmsg_level = libc::SOL_SOCKET;
        (*c).cmsg_type = libc::SCM_RIGHTS;
        (*c).cmsg_len = libc::CMSG_LEN(4) as _;
        libc::CMSG_DATA(c).cast::<RawFd>().write_unaligned(file.as_raw_fd());
        libc::sendmsg(s.as_raw_fd(), &m, libc::MSG_NOSIGNAL)
    };
    if n == data.len() as isize { Ok(()) } else { Err(std::io::Error::last_os_error()) }
}

/// The user at the other end.
pub fn peer_uid(s: &UnixStream) -> Option<u32> {
    let mut c = libc::ucred { pid: 0, uid: u32::MAX, gid: 0 };
    let mut len = size_of::<libc::ucred>() as libc::socklen_t;
    // SAFETY: c is as long as len says.
    let e = unsafe { libc::getsockopt(s.as_raw_fd(), libc::SOL_SOCKET, libc::SO_PEERCRED, (&raw mut c).cast(), &mut len) };
    (e == 0).then_some(c.uid)
}

/// The device number of a file that is a terminal.
fn terminal_of(f: &OwnedFd) -> Option<u64> {
    // SAFETY: fstat fills st; isatty only looks.
    unsafe {
        let mut st: libc::stat = std::mem::zeroed();
        (libc::isatty(f.as_raw_fd()) == 1 && libc::fstat(f.as_raw_fd(), &mut st) == 0).then_some(st.st_rdev as u64)
    }
}

/// Whether the client has hung up.
pub fn hung_up(s: &UnixStream) -> bool {
    let mut b = 0u8;
    // SAFETY: one byte is read into b at most, and not taken.
    let n = unsafe { libc::recv(s.as_raw_fd(), (&raw mut b).cast(), 1, libc::MSG_PEEK | libc::MSG_DONTWAIT) };
    n == 0 || (n < 0 && std::io::Error::last_os_error().raw_os_error() == Some(libc::ECONNRESET))
}

struct Place {
    root: PathBuf,
    home: PathBuf,
}

fn serve(mut s: UnixStream, asks: &Asks, place: &Place) -> std::io::Result<()> {
    s.set_read_timeout(Some(Duration::from_secs(10)))?;
    let mut head = [0u8; 4];
    let (n, files) = read_with_files(&s, &mut head)?;
    s.read_exact(&mut head[n..])?;
    let len = u32::from_be_bytes(head) as usize;
    if len > REQUEST_MAX || files.len() != 3 || n == 0 {
        return s.write_all(b"failed the request was not understood\n");
    }
    let mut data = vec![0; len];
    s.read_exact(&mut data)?;
    let Some(r) = parse(&data) else { return s.write_all(b"failed the request was not understood\n") };
    if !place.root.join("etc/encoreos-linux-system").exists() {
        return s.write_all(b"failed the Linux system is not set up\n");
    }
    // in a pipe one of the three usually still is the terminal it was typed in
    let terminal = files.iter().find_map(terminal_of);
    if !asks.ask(&shown(&r.command), terminal, || drop((&s).write_all(b"asking\n")), || hung_up(&s)) {
        return s.write_all(b"denied this was not allowed in Mac OS\n");
    }
    let mut c = sandbox(&place.root, &place.home, &r);
    let mut master = None;
    if r.terminal {
        let (mut m, mut t) = (0, 0);
        let size = libc::winsize { ws_row: r.rows, ws_col: r.cols, ws_xpixel: 0, ws_ypixel: 0 };
        // SAFETY: openpty fills both numbers with new files.
        let (m, t) = unsafe {
            if libc::openpty(&mut m, &mut t, std::ptr::null_mut(), std::ptr::null(), &size) != 0 {
                return s.write_all(b"failed there is no terminal left\n");
            }
            libc::fcntl(m, libc::F_SETFD, libc::FD_CLOEXEC);
            libc::fcntl(t, libc::F_SETFD, libc::FD_CLOEXEC);
            (OwnedFd::from_raw_fd(m), OwnedFd::from_raw_fd(t))
        };
        c.stdin(Stdio::from(t.try_clone()?)).stdout(Stdio::from(t.try_clone()?)).stderr(Stdio::from(t));
        master = Some(m);
    } else {
        let [i, o, e]: [OwnedFd; 3] = files.try_into().expect("three files");
        c.stdin(Stdio::from(i)).stdout(Stdio::from(o)).stderr(Stdio::from(e));
    }
    let own_terminal = r.terminal;
    // SAFETY: only async-signal-safe calls between fork and exec.
    unsafe {
        c.pre_exec(move || {
            // whatever encored ignores, Control-C must reach the command
            for sig in [libc::SIGINT, libc::SIGQUIT, libc::SIGHUP, libc::SIGPIPE, libc::SIGTSTP] {
                libc::signal(sig, libc::SIG_DFL);
            }
            libc::setsid();
            if own_terminal && libc::ioctl(0, libc::TIOCSCTTY, 0) != 0 {
                return Err(std::io::Error::last_os_error());
            }
            Ok(())
        });
    }
    let mut child = match c.spawn() {
        Ok(p) => p,
        Err(e) => return s.write_all(format!("failed {e}\n").as_bytes()),
    };
    drop(c);                                // and with it our copies of the files
    let told = match master.take() {
        Some(m) => write_with_file(&s, b"started\n", &m),
        None => s.write_all(b"started\n"),
    };
    let status = loop {
        if let Some(st) = child.try_wait()? {
            break st;
        }
        if told.is_err() || hung_up(&s) {
            // everything in its process namespace goes with it
            let _ = child.kill();
            break child.wait()?;
        }
        std::thread::sleep(Duration::from_millis(50));
    };
    asks.inner.lock().unwrap().ended = true;
    let code = status.code().unwrap_or_else(|| 128 + status.signal().unwrap_or(0));
    s.write_all(format!("exit {code}\n").as_bytes())
}

/// Listens where linux-run looks for it. Only the linux user may connect.
pub fn start(asks: Asks) {
    let dir = std::env::var_os("ENCORED_LINUX_ROOT").map(PathBuf::from)
        .unwrap_or_else(|| "/run/encoreos-linux-root".into());
    let Some((uid, gid)) = linux_user() else { return };    // no Linux user: no Linux apps either
    let place = Arc::new(Place {
        root: crate::linuxwin::system_root(),
        home: std::env::var_os("ENCORED_LINUX_HOME").map(PathBuf::from)
            .unwrap_or_else(|| "/var/lib/encoreos/linux-home".into()),
    });
    let path = dir.join("sock");
    let _ = std::fs::create_dir_all(&dir);
    let _ = std::fs::remove_file(&path);
    let listener = match UnixListener::bind(&path) {
        Ok(l) => l,
        Err(e) => return eprintln!("encored: no sudo for Linux apps: {}: {e}", path.display()),
    };
    let _ = std::os::unix::fs::chown(&path, Some(uid), Some(gid));
    let _ = std::fs::set_permissions(&path, std::os::unix::fs::PermissionsExt::from_mode(0o600));
    std::thread::spawn(move || {
        for s in listener.incoming().flatten() {
            if peer_uid(&s) != Some(uid) {
                continue;
            }
            let (asks, place) = (asks.clone(), Arc::clone(&place));
            std::thread::spawn(move || {
                if let Err(e) = serve(s, &asks, &place) {
                    eprintln!("encored: sudo for a Linux app: {e}");
                }
            });
        }
    });
}

pub fn linux_user() -> Option<(u32, u32)> {
    let users = std::fs::read_to_string("/etc/passwd").ok()?;
    let f: Vec<&str> = users.lines().find(|l| l.starts_with("linux:"))?.split(':').collect();
    Some((f.get(2)?.parse().ok()?, f.get(3)?.parse().ok()?))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn requests_are_taken_apart() {
        let r = parse(b"tty\x0024\x0080\0xterm\0C.UTF-8\0/home/linux\x001\0A=b=c\0apt\0install\0gimp").unwrap();
        assert!(r.terminal);
        assert_eq!((r.rows, r.cols), (24, 80));
        assert_eq!(r.env, [("A".to_string(), "b=c".to_string())]);
        assert_eq!(r.command, ["apt", "install", "gimp"]);
        assert!(parse(b"tty\x0024\x0080\0x\0C\0/\x005\0apt").is_none());   // says five, has none
        assert!(parse(b"tty\x0024\x0080\0x\0C\0/\x000\0").is_none());      // no command
        assert!(parse(b"tty\x0024\x0080\0x\0C\0/\x0018446744073709551615\0a").is_none());
        assert!(parse(b"").is_none());
    }

    #[test]
    fn the_question_shows_the_command_plainly() {
        let v = |w: &[&str]| w.iter().map(|s| s.to_string()).collect::<Vec<_>>();
        assert_eq!(shown(&v(&["apt", "install", "gimp"])), "apt install gimp");
        assert_eq!(shown(&v(&["sh", "-c", "rm x; ls"])), "sh -c 'rm x; ls'");
        assert_eq!(shown(&v(&["echo", "a\r\x1b[2Kb"])), "echo a??[2Kb");
        assert_eq!(shown(&v(&["x".repeat(400).as_str()])).len(), 150);
    }

    #[test]
    fn mac_os_is_asked_once_and_its_yes_lasts_for_that_terminal() {
        let asks = Asks::default();
        let a = asks.clone();
        let t = std::thread::spawn(move || a.ask("apt update", Some(7), || (), || false));
        let mut ev = Vec::new();
        while ev.is_empty() { ev = asks.events(); }
        assert_eq!(ev, ["ask 1 apt%20update"]);
        assert!(asks.events().is_empty());
        assert!(!asks.answer(9, true));
        assert!(asks.answer(1, true));
        assert!(t.join().unwrap());
        assert!(asks.ask("apt upgrade", Some(7), || (), || false));       // not asked again
        assert!(!asks.ask("apt upgrade", Some(8), || (), || true));       // another terminal; gone meanwhile
        assert!(!asks.ask("apt upgrade", None, || (), || true));
        assert!(!asks.answer(2, true));                             // too late
    }
}
