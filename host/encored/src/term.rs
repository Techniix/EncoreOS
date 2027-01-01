// SPDX-License-Identifier: GPL-2.0-or-later
//! The terminal behind Prompter, EncoreOS's terminal for Mac OS 9
//! (docs/design/system-apps.md). A shell runs in a pseudo-terminal as the
//! linux user, never as root, and the vt100 crate keeps the screen it
//! draws. Mac OS asks what is new and gets the rows that changed, as text
//! with colours: a program that writes a hundred thousand lines costs the
//! Bridge no more than one that writes a few.
//!
//! A row: two hexadecimal digits for its number and two for the column it
//! starts at (the Mac's side takes strings of at most 1023 bytes, so a row
//! of many colours comes in several), then runs, each FS (0x1C),
//! foreground, background (0 to f, the 16 colours; "-" the window's own),
//! flags (1 bold, 2 underlined, 4 inverse, 8 dim) and the text.

use std::collections::BTreeMap;
use std::fs::File;
use std::io::{Read, Write};
use std::num::NonZeroU16;
use std::os::fd::{AsRawFd, FromRawFd, OwnedFd};
use std::os::unix::process::CommandExt;
use std::process::{Child, Command, Stdio};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};
use std::time::{Duration, Instant};

/// Windows at most; lines kept above the screen; one answer's size.
const MOST: usize = 16;
const HISTORY: usize = 2000;
const ANSWER: usize = 12000;
/// One string at most.
const PIECE: usize = 900;
/// A window Mac OS has not asked about for so long is gone (it crashed).
const FORGOTTEN: Duration = Duration::from_secs(600);

const SHELL: &str = "/usr/libexec/encoreos/linux-shell";

/// What the library leaves to the terminal.
#[derive(Default)]
struct Asides {
    title: String,
    bell: bool,
    /// answers to questions programs ask the terminal
    answers: Vec<u8>,
}

impl vt100::Callbacks for Asides {
    fn audible_bell(&mut self, _: &mut vt100::Screen) {
        self.bell = true;
    }
    fn set_window_title(&mut self, _: &mut vt100::Screen, title: &[u8]) {
        self.title = String::from_utf8_lossy(title).chars().filter(|c| !c.is_control()).take(80).collect();
    }
    fn unhandled_csi(&mut self, screen: &mut vt100::Screen, i1: Option<u8>, _: Option<u8>, params: &[&[u16]], c: char) {
        let first = params.first().and_then(|p| p.first()).copied().unwrap_or(0);
        match (i1, c, first) {
            (None, 'n', 5) => self.answers.extend(b"\x1b[0n"),
            (None, 'n', 6) => {
                let (row, col) = screen.cursor_position();
                self.answers.extend(format!("\x1b[{};{}R", row + 1, col + 1).bytes());
            }
            (None, 'c', 0) => self.answers.extend(b"\x1b[?62;22c"), // a VT220 with colours
            _ => {}
        }
    }
}

struct Shared {
    parser: Mutex<vt100::Parser<Asides>>,
    changes: AtomicU64,
    ended: AtomicU64,
}

struct Session {
    master: File,
    child: Child,
    shared: Arc<Shared>,
    /// the rows as Mac OS has them
    sent: Vec<Vec<String>>,
    asked: Instant,
}

#[derive(Default)]
struct Sessions {
    next: u64,
    all: BTreeMap<u64, Session>,
}

static SESSIONS: Mutex<Sessions> = Mutex::new(Sessions { next: 1, all: BTreeMap::new() });

fn lock<T>(m: &Mutex<T>) -> MutexGuard<'_, T> {
    m.lock().unwrap_or_else(PoisonError::into_inner)
}

impl Drop for Session {
    fn drop(&mut self) {
        // the whole group: what runs in the shell goes with its window, as
        // when a real terminal hangs up
        // SAFETY: a signal to the process group the child made for itself
        unsafe { libc::kill(-(self.child.id() as i32), libc::SIGHUP) };
        let pid = self.child.id() as i32;
        for _ in 0..20 {
            if matches!(self.child.try_wait(), Ok(Some(_))) {
                return;
            }
            std::thread::sleep(Duration::from_millis(5));
        }
        // SAFETY: as above
        unsafe { libc::kill(-pid, libc::SIGKILL) };
        let _ = self.child.wait();
    }
}

fn pty(rows: u16, cols: u16) -> std::io::Result<(OwnedFd, OwnedFd)> {
    let size = libc::winsize { ws_row: rows, ws_col: cols, ws_xpixel: 0, ws_ypixel: 0 };
    let (mut m, mut s) = (-1, -1);
    // SAFETY: openpty fills the two descriptors; size is valid for the call
    let r = unsafe { libc::openpty(&mut m, &mut s, std::ptr::null_mut(), std::ptr::null_mut(), (&raw const size).cast_mut()) };
    if r != 0 {
        return Err(std::io::Error::last_os_error());
    }
    // SAFETY: both are new descriptors that nobody else owns
    unsafe {
        libc::fcntl(m, libc::F_SETFD, libc::FD_CLOEXEC);
        libc::fcntl(s, libc::F_SETFD, libc::FD_CLOEXEC);
        Ok((OwnedFd::from_raw_fd(m), OwnedFd::from_raw_fd(s)))
    }
}

/// The library's kind of size.
fn some(n: u16) -> NonZeroU16 {
    NonZeroU16::new(n).unwrap_or(NonZeroU16::MIN)
}

fn sizes(rows: u64, cols: u64) -> (u16, u16) {
    (rows.clamp(2, 200) as u16, cols.clamp(10, 250) as u16)
}

/// The shell with the environment Linux apps have, and the user it is to
/// run as (None: encored's own, on a build machine).
fn shell() -> Result<(Command, Option<(u32, u32)>), String> {
    let mut cmd = Command::new(std::env::var_os("ENCORED_SHELL").unwrap_or(SHELL.into()));
    // the environment Linux apps get from the session (the Mac's language)
    if let Ok(env) = std::fs::read_to_string("/run/encoreos/linux-apps.env") {
        cmd.envs(env.lines().filter_map(|l| l.split_once('=')));
    }
    cmd.env("TERM", "xterm-256color").env("COLORTERM", "").env("HOME", "/var/lib/encoreos/linux-home")
        .env("XDG_RUNTIME_DIR", "/run/encoreos-linux").env("USER", "linux").env("LOGNAME", "linux")
        .env_remove("LINES").env_remove("COLUMNS").env_remove("NOTIFY_SOCKET");
    let home = std::path::Path::new("/var/lib/encoreos/linux-home");
    cmd.current_dir(if home.is_dir() { home } else { std::path::Path::new("/") });
    // SAFETY: geteuid has no conditions
    let root = unsafe { libc::geteuid() } == 0;
    let ids = crate::pcdisks::linux_ids();
    if root && ids.0 == 0 {
        return Err("There is no user for Linux programs".into());
    }
    Ok((cmd, root.then_some(ids)))
}

/// Opens a shell; its number.
pub fn open(rows: u64, cols: u64) -> Result<u64, String> {
    let (cmd, user) = shell()?;
    let (rows, cols) = sizes(rows, cols);
    start(cmd, rows, cols, user).map_err(|e| format!("The shell did not start: {e}"))
}

/// The child as a process group (with its terminal: a session) of its own,
/// as this user.
fn on_its_own(cmd: &mut Command, tty: bool, user: Option<(u32, u32)>) {
    // SAFETY: only async-signal-safe calls between fork and exec, but for
    // initgroups, which reads /etc/group: encored holds no lock of the C
    // library's there that another thread could have
    unsafe {
        cmd.pre_exec(move || {
            // whatever encored was started with: Control-C must reach what
            // runs in the shell
            for sig in [libc::SIGINT, libc::SIGQUIT, libc::SIGHUP, libc::SIGTERM, libc::SIGPIPE, libc::SIGTSTP, libc::SIGCHLD] {
                libc::signal(sig, libc::SIG_DFL);
            }
            let mut none: libc::sigset_t = std::mem::zeroed();
            libc::sigemptyset(&raw mut none);
            libc::sigprocmask(libc::SIG_SETMASK, &raw const none, std::ptr::null_mut());
            if libc::setsid() < 0 || (tty && libc::ioctl(0, libc::TIOCSCTTY as _, 0) < 0) {
                return Err(std::io::Error::last_os_error());
            }
            if let Some((uid, gid)) = user
                && (libc::initgroups(c"linux".as_ptr(), gid) < 0 || libc::setgid(gid) < 0 || libc::setuid(uid) < 0)
            {
                return Err(std::io::Error::last_os_error());
            }
            Ok(())
        });
    }
}

fn start(mut cmd: Command, rows: u16, cols: u16, user: Option<(u32, u32)>) -> std::io::Result<u64> {
    let mut sessions = lock(&SESSIONS);
    sessions.all.retain(|_, s| s.asked.elapsed() < FORGOTTEN);
    if sessions.all.len() >= MOST {
        return Err(std::io::Error::other("too many windows are open"));
    }
    let (master, slave) = pty(rows, cols)?;
    if let Some((uid, gid)) = user {
        // SAFETY: slave is an open descriptor
        unsafe { libc::fchown(slave.as_raw_fd(), uid, gid) };
    }
    cmd.stdin(Stdio::from(slave.try_clone()?)).stdout(Stdio::from(slave.try_clone()?)).stderr(Stdio::from(slave));
    on_its_own(&mut cmd, true, user);
    let child = cmd.spawn()?;
    drop(cmd); // its copies of the slave side: the end is seen when the shell's are closed
    let master = File::from(master);
    let shared = Arc::new(Shared {
        parser: Mutex::new(vt100::Parser::new_with_callbacks(some(rows), some(cols), HISTORY, Asides::default())),
        changes: AtomicU64::new(2),
        ended: AtomicU64::new(0),
    });
    let (mut from, mut to, s) = (master.try_clone()?, master.try_clone()?, shared.clone());
    std::thread::spawn(move || {
        let mut buf = [0u8; 16384];
        while let Ok(n @ 1..) = from.read(&mut buf) {
            let answers = {
                let mut p = lock(&s.parser);
                p.process(&buf[..n]);
                std::mem::take(&mut p.callbacks_mut().answers)
            };
            s.changes.fetch_add(1, Ordering::SeqCst);
            let _ = to.write_all(&answers);
        }
        s.ended.store(1, Ordering::SeqCst);
        s.changes.fetch_add(1, Ordering::SeqCst);
    });
    let id = sessions.next;
    sessions.next += 1;
    sessions.all.insert(id, Session { master, child, shared, sent: Vec::new(), asked: Instant::now() });
    Ok(id)
}

/// The nearest of the 16 colours: Mac OS draws those.
fn sixteen(c: vt100::Color) -> char {
    const BASE: [(i32, i32, i32); 16] = [
        (0, 0, 0), (187, 0, 0), (0, 150, 0), (170, 120, 0), (0, 0, 187), (170, 0, 170), (0, 150, 150), (187, 187, 187),
        (100, 100, 100), (255, 60, 60), (60, 220, 60), (255, 255, 60), (80, 80, 255), (255, 60, 255), (60, 255, 255), (255, 255, 255),
    ];
    let near = |r: i32, g: i32, b: i32| {
        let far = |c: &(i32, i32, i32)| (c.0 - r).pow(2) + (c.1 - g).pow(2) + (c.2 - b).pow(2);
        (0..16).min_by_key(|i| far(&BASE[*i])).unwrap_or(0)
    };
    let n = match c {
        vt100::Color::Default => return '-',
        vt100::Color::Idx(i @ 0..16) => i as usize,
        vt100::Color::Idx(i @ 16..232) => {
            let step = |n: u8| if n == 0 { 0 } else { 55 + 40 * i32::from(n) };
            let i = i - 16;
            near(step(i / 36), step(i / 6 % 6), step(i % 6))
        }
        vt100::Color::Idx(i) => { let v = 8 + 10 * i32::from(i - 232); near(v, v, v) }
        vt100::Color::Rgb(r, g, b) => near(r.into(), g.into(), b.into()),
    };
    char::from_digit(n as u32, 16).unwrap_or('-')
}

/// What Mac Roman has no character for but terminals draw with: lines,
/// blocks and marks, as the characters that come closest.
fn plain(c: char) -> char {
    match c {
        '─' | '━' | '┄' | '┅' | '╌' | '═' | '╴' | '╶' | '⎯' => '-',
        '│' | '┃' | '┆' | '┇' | '┊' | '┋' | '║' | '╎' | '╏' | '╵' | '╷' => '|',
        '\u{250C}'..='\u{254B}' | '\u{2552}'..='\u{2570}' => '+',
        '█' | '▓' | '▉' | '▊' | '▋' | '■' => '#',
        '▒' | '░' | '▌' | '▐' | '▍' | '▎' | '▏' => ':',
        '▀' | '▔' => '\'',
        '▁'..='▄' => '_',
        '●' | '•' | '◉' | '▪' | '◦' | '○' => '•',
        '✓' | '✔' => '√',
        '✗' | '✘' | '✕' | '✖' => 'x',
        '→' | '▶' | '►' | '❯' | '➜' | '➤' | '▸' => '>',
        '←' | '◀' | '◄' | '❮' => '<',
        '↑' | '▲' => '^',
        '↓' | '▼' => 'v',
        '‑' => '-',
        c => c,
    }
}

fn row(screen: &vt100::Screen, r: u16) -> Vec<String> {
    let cols = screen.size().1.get();
    let mut runs: Vec<(String, String)> = Vec::new();
    for c in 0..cols {
        let Some(cell) = screen.cell(r, c) else { break };
        let flags = u32::from(cell.bold()) | u32::from(cell.underline()) << 1 | u32::from(cell.inverse()) << 2 | u32::from(cell.dim()) << 3;
        let style = format!("{}{}{flags:x}", sixteen(cell.fgcolor()), sixteen(cell.bgcolor()));
        // one Mac character for each place, whatever is in it: one that
        // takes two places is followed by an empty one, marks that belong
        // to the letter before are left out
        let text = plain(cell.contents().chars().next().filter(|c| !c.is_control()).unwrap_or(' '));
        match runs.last_mut() {
            Some((s, t)) if *s == style => t.push(text),
            _ => runs.push((style, text.into())),
        }
    }
    if let Some((s, t)) = runs.last_mut()
        && *s == "--0"
    {
        t.truncate(t.trim_end_matches(' ').len());
    }
    // pieces: a run is cut where it does not fit any more
    let mut out = vec![format!("{r:02x}00")];
    let mut col = 0;
    for (style, text) in &runs {
        let mut open = false;
        for c in text.chars() {
            if out[out.len() - 1].len() + 8 > PIECE {
                out.push(format!("{r:02x}{col:02x}"));
                open = false;
            }
            let last = out.len() - 1;
            if !open {
                out[last] += &format!("\u{1c}{style}");
                open = true;
            }
            out[last].push(c);
            col += 1;
        }
    }
    out
}

/// What Mac OS draws.
#[derive(Debug, Default, PartialEq)]
pub struct News {
    /// give this back as `seen` with the next question
    pub changes: u64,
    pub rows: Vec<String>,
    /// there are more rows than fit: ask again
    pub more: bool,
    /// the cursor, when it is to be drawn
    pub cursor: Option<(u16, u16)>,
    /// lines above the screen, and how many of them back this is
    pub history: usize,
    pub back: usize,
    pub title: String,
    pub bell: bool,
    pub ended: bool,
}

fn with<T>(id: u64, f: impl FnOnce(&mut Session) -> Result<T, String>) -> Result<T, String> {
    let mut sessions = lock(&SESSIONS);
    let s = sessions.all.get_mut(&id).ok_or("This terminal is not open any more")?;
    s.asked = Instant::now();
    f(s)
}

/// The rows that changed since Mac OS asked last; `seen` 0 for all, `back`
/// lines up in what has gone by.
pub fn read(id: u64, seen: u64, back: u64) -> Result<News, String> {
    with(id, |s| {
        let changes = s.shared.changes.load(Ordering::SeqCst);
        let mut p = lock(&s.shared.parser);
        let history = p.screen().scrollback_len();
        let back = (back as usize).min(history);
        if p.screen().scrollback() != back {
            p.screen_mut().set_scrollback(back);
        } else if seen == changes {
            return Ok(News { changes, ended: s.shared.ended.load(Ordering::SeqCst) != 0, history, back, ..News::default() });
        }
        let n = p.screen().size().0.get();
        if seen == 0 || s.sent.len() != usize::from(n) {
            s.sent = vec![Vec::new(); usize::from(n)];
        }
        let (mut rows, mut size, mut more) = (Vec::new(), 0, false);
        for r in 0..n {
            let text = row(p.screen(), r);
            if text == s.sent[r as usize] {
                continue;
            }
            let long: usize = text.iter().map(String::len).sum();
            if size + long > ANSWER && !rows.is_empty() {
                more = true;
                break;
            }
            size += long;
            s.sent[r as usize].clone_from(&text);
            rows.extend(text);
        }
        // with rows left over, the next question must not look answered
        let changes = changes - u64::from(more);
        let screen = p.screen();
        let (r, c) = screen.cursor_position();
        let cursor = (!screen.hide_cursor() && r as usize + back < n.into()).then_some((r + back as u16, c));
        let bell = std::mem::take(&mut p.callbacks_mut().bell);
        Ok(News { changes, rows, more, cursor, history, back, title: p.callbacks().title.clone(), bell,
                  ended: s.shared.ended.load(Ordering::SeqCst) != 0 })
    })
}

/// Typed or pasted text. Pasted text is marked as such for programs that
/// want to know, so that a shell does not run it line by line.
pub fn write(id: u64, text: &str, pasted: bool) -> Result<(), String> {
    let text = if pasted { text.replace("\r\n", "\r").replace('\n', "\r").replace('\x1b', "") } else { text.to_string() };
    with(id, |s| {
        let mark = pasted && lock(&s.shared.parser).screen().bracketed_paste();
        let bytes = if mark { format!("\x1b[200~{text}\x1b[201~") } else { text };
        send(s, bytes.as_bytes())
    })
}

/// The mouse button, for a program that asked for the mouse (xterm's
/// protocol); whether there is one.
pub fn mouse(id: u64, what: &str, row: u64, col: u64, control: bool) -> Result<bool, String> {
    use vt100::MouseProtocolMode as M;
    with(id, |s| {
        let (mode, encoding) = {
            let p = lock(&s.shared.parser);
            (p.screen().mouse_protocol_mode(), p.screen().mouse_protocol_encoding())
        };
        if mode == M::None {
            return Ok(false);
        }
        let wanted = match what {
            "down" => true,
            "up" => mode != M::Press,
            _ => matches!(mode, M::ButtonMotion | M::AnyMotion),
        };
        if wanted {
            send(s, &mouse_report(encoding, what, row, col, control))?;
        }
        Ok(true)
    })
}

fn mouse_report(encoding: vt100::MouseProtocolEncoding, what: &str, row: u64, col: u64, control: bool) -> Vec<u8> {
    use vt100::MouseProtocolEncoding as E;
    let up = what == "up";
    let button = if what == "drag" { 32 } else { 0 } + if control { 16 } else { 0 };
    let (x, y) = (col.min(999) + 1, row.min(999) + 1);
    if encoding == E::Sgr {
        return format!("\x1b[<{button};{x};{y}{}", if up { 'm' } else { 'M' }).into_bytes();
    }
    let mut v = b"\x1b[M".to_vec();
    // the old form does not say which button came up
    for n in [button + if up { 3 } else { 0 }, x, y] {
        match encoding {
            E::Utf8 => v.extend(char::from_u32(n as u32 + 32).unwrap_or(' ').to_string().bytes()),
            _ => v.push((n + 32).min(255) as u8),
        }
    }
    v
}

/// A path as a shell takes it: as it is when it is plain, else between
/// apostrophes.
pub fn quoted(path: &str) -> String {
    if !path.is_empty() && path.chars().all(|c| c.is_ascii_alphanumeric() || "/._-+,:@%".contains(c)) {
        return path.to_string();
    }
    format!("'{}'", path.replace('\'', "'\\''"))
}

/// To the shell, without waiting for one that does not read.
fn send(s: &mut Session, mut bytes: &[u8]) -> Result<(), String> {
    while !bytes.is_empty() {
        let mut fd = libc::pollfd { fd: s.master.as_raw_fd(), events: libc::POLLOUT, revents: 0 };
        // SAFETY: one valid pollfd
        if unsafe { libc::poll(&raw mut fd, 1, 200) } != 1 || fd.revents & libc::POLLOUT == 0 {
            return Err("The program in this window is not reading what you type".into());
        }
        // small pieces: a terminal's queue is 4 KB, and a write that does
        // not fit would wait
        let n = s.master.write(&bytes[..bytes.len().min(512)]).map_err(|e| e.to_string())?;
        bytes = &bytes[n..];
    }
    Ok(())
}

/// A key that is no character, by name, as xterm sends it.
pub fn key(id: u64, name: &str) -> Result<(), String> {
    with(id, |s| {
        let app = lock(&s.shared.parser).screen().application_cursor();
        let arrow = |c: char| if app { format!("\x1bO{c}") } else { format!("\x1b[{c}") };
        let bytes = match name {
            "up" => arrow('A'),
            "down" => arrow('B'),
            "right" => arrow('C'),
            "left" => arrow('D'),
            "home" => arrow('H'),
            "end" => arrow('F'),
            "insert" => "\x1b[2~".into(),
            "delete" => "\x1b[3~".into(),
            "pageup" => "\x1b[5~".into(),
            "pagedown" => "\x1b[6~".into(),
            "word-left" => "\x1bb".into(),
            "word-right" => "\x1bf".into(),
            "backtab" => "\x1b[Z".into(),
            f => {
                const F: [&str; 12] = ["\x1bOP", "\x1bOQ", "\x1bOR", "\x1bOS", "\x1b[15~", "\x1b[17~", "\x1b[18~", "\x1b[19~",
                    "\x1b[20~", "\x1b[21~", "\x1b[23~", "\x1b[24~"];
                let n: usize = f.strip_prefix('f').and_then(|n| n.parse().ok()).unwrap_or(0);
                F.get(n.wrapping_sub(1)).ok_or("There is no such key")?.to_string()
            }
        };
        send(s, bytes.as_bytes())
    })
}

pub fn resize(id: u64, rows: u64, cols: u64) -> Result<(), String> {
    let (rows, cols) = sizes(rows, cols);
    with(id, |s| {
        lock(&s.shared.parser).screen_mut().set_size(some(rows), some(cols));
        s.sent.clear();
        s.shared.changes.fetch_add(1, Ordering::SeqCst);
        let size = libc::winsize { ws_row: rows, ws_col: cols, ws_xpixel: 0, ws_ypixel: 0 };
        // SAFETY: the kernel reads one winsize
        unsafe { libc::ioctl(s.master.as_raw_fd(), libc::TIOCSWINSZ as _, &raw const size) };
        Ok(())
    })
}

pub fn close(id: u64) -> Result<(), String> {
    let s = lock(&SESSIONS).all.remove(&id); // ended outside the lock
    s.map(drop).ok_or("This terminal is not open any more".into())
}

/// Everything that was open, when "Allow Prompter" is turned off.
pub fn close_all() {
    let all = std::mem::take(&mut lock(&SESSIONS).all);
    drop(all);
    lock(&JOBS).clear();
}

// ---- commands without a window ----

/// Output kept at most (AppleScript's text would not take more kindly).
const LONGEST: usize = 512 * 1024;

#[derive(Default)]
struct Said {
    out: Vec<u8>,
    err: Vec<u8>,
    status: Option<u64>,
}

struct Job {
    group: i32,
    said: Arc<Mutex<Said>>,
    asked: Instant,
}

impl Drop for Job {
    fn drop(&mut self) {
        if lock(&self.said).status.is_none() {
            // SAFETY: a signal to the process group the child made for itself,
            // whose number is not used again before it is waited for
            unsafe { libc::kill(-self.group, libc::SIGKILL) };
        }
    }
}

static JOBS: Mutex<BTreeMap<u64, Job>> = Mutex::new(BTreeMap::new());

pub fn run(command: &str) -> Result<u64, String> {
    let (mut cmd, user) = shell()?;
    cmd.arg("-c").arg(command).env("TERM", "dumb");
    launch(cmd, user).map_err(|e| format!("The command did not start: {e}"))
}

fn launch(mut cmd: Command, user: Option<(u32, u32)>) -> std::io::Result<u64> {
    static NEXT: AtomicU64 = AtomicU64::new(1);
    let mut jobs = lock(&JOBS);
    jobs.retain(|_, j| j.asked.elapsed() < FORGOTTEN);
    if jobs.len() >= MOST {
        return Err(std::io::Error::other("too many commands are running"));
    }
    cmd.stdin(Stdio::null()).stdout(Stdio::piped()).stderr(Stdio::piped());
    on_its_own(&mut cmd, false, user);
    let mut child = cmd.spawn()?;
    let said = Arc::new(Mutex::new(Said::default()));
    let job = Job { group: child.id() as i32, said: said.clone(), asked: Instant::now() };
    let gather = |from: Option<Box<dyn Read + Send>>, into: fn(&mut Said) -> &mut Vec<u8>| {
        let said = said.clone();
        std::thread::spawn(move || {
            let mut buf = [0u8; 16384];
            let Some(mut from) = from else { return };
            while let Ok(n @ 1..) = from.read(&mut buf) {
                let mut s = lock(&said);
                let to = into(&mut s);
                let n = n.min(LONGEST - to.len());
                to.extend(&buf[..n]);
            }
        })
    };
    let out = gather(child.stdout.take().map(|o| Box::new(o) as _), |s| &mut s.out);
    let err = gather(child.stderr.take().map(|o| Box::new(o) as _), |s| &mut s.err);
    std::thread::spawn(move || {
        use std::os::unix::process::ExitStatusExt;
        // what it said is all there when both have closed; a daemon it left
        // behind may hold them open and is not waited for
        let status = child.wait();
        let since = Instant::now();
        while !(out.is_finished() && err.is_finished()) && since.elapsed() < Duration::from_millis(500) {
            std::thread::sleep(Duration::from_millis(5));
        }
        let code = status.map_or(255, |s| s.code().map_or(128 + s.signal().unwrap_or(0) as u64, |c| c as u64));
        lock(&said).status = Some(code);
    });
    let id = NEXT.fetch_add(1, Ordering::SeqCst);
    jobs.insert(id, job);
    Ok(id)
}

#[derive(Debug, Default)]
pub struct Output {
    pub done: bool,
    pub status: u64,
    /// where the rest starts, 0 for none
    pub next: usize,
    pub pieces: Vec<String>,
}

/// Text cut to pieces of at most this many bytes, between characters.
fn pieces(mut s: &str, most: usize) -> Vec<String> {
    let mut v = Vec::new();
    while !s.is_empty() {
        let (a, b) = s.split_at(s.floor_char_boundary(most));
        v.push(a.to_string());
        s = b;
    }
    v
}

pub fn output(id: u64, from: usize) -> Result<Output, String> {
    let mut jobs = lock(&JOBS);
    let j = jobs.get_mut(&id).ok_or("no such command")?;
    j.asked = Instant::now();
    let said = lock(&j.said);
    let Some(status) = said.status else { return Ok(Output::default()) };
    let mut all = String::from_utf8_lossy(&said.out).into_owned();
    if status != 0 && !said.err.is_empty() {
        all = String::from_utf8_lossy(&said.err).into_owned();
    }
    let all = all.replace("\r\n", "\r").replace('\n', "\r");
    let all = all.strip_suffix('\r').unwrap_or(&all);
    let rest = all.get(from..).ok_or("there is no such place in the output")?;
    let part = &rest[..rest.floor_char_boundary(ANSWER)];
    let next = if part.len() < rest.len() { from + part.len() } else { 0 };
    let o = Output { done: true, status, next, pieces: pieces(part, PIECE) };
    drop(said);
    if next == 0 {
        jobs.remove(&id);
    }
    Ok(o)
}

pub fn stop(id: u64) -> Result<(), String> {
    lock(&JOBS).remove(&id).map(|_| ()).ok_or_else(|| "no such command".into())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sh(script: &str, rows: u16, cols: u16) -> u64 {
        let mut c = Command::new("/bin/sh");
        c.arg("-c").arg(script).env("TERM", "xterm-256color");
        start(c, rows, cols, None).unwrap()
    }

    /// Reads as Mac OS does until `ok`; everything it has on its screen.
    fn until(id: u64, screen: &mut Vec<String>, ok: impl Fn(&[String], &News) -> bool) -> News {
        let mut seen = 0;
        for _ in 0..400 {
            let n = read(id, seen, 0).unwrap();
            for r in &n.rows {
                let i = usize::from_str_radix(&r[..2], 16).unwrap();
                if screen.len() <= i {
                    screen.resize(i + 1, String::new());
                }
                if &r[2..4] == "00" {
                    screen[i].clear();
                }
                assert!(r.len() <= PIECE);
                screen[i] += &r[4..];
            }
            seen = n.changes;
            if ok(screen, &n) {
                return n;
            }
            if !n.more {
                std::thread::sleep(Duration::from_millis(10));
            }
        }
        panic!("it never came: {:.300}", format!("{screen:?}"));
    }

    #[test]
    fn a_shell_with_colours_a_title_and_its_end() {
        let id = sh("printf '\\033]0;Hi\\007\\033[1;31mred\\033[0m \\303\\251 \\342\\224\\200\\344\\270\\255.\\007\\n'; read x; echo got $x", 5, 20);
        let mut s = Vec::new();
        let n = until(id, &mut s, |s, _| s.first().is_some_and(|r| r.contains('.')));
        assert_eq!(s[0], "\u{1c}1-1red\u{1c}--0 é -中 .");
        assert_eq!((n.title.as_str(), n.cursor), ("Hi", Some((1, 0))));
        write(id, "yes\r", false).unwrap();
        until(id, &mut s, |s, n| s.len() > 2 && s[2].contains("got yes") && n.ended);
        // nothing new: nothing sent
        let n = read(id, 0, 0).unwrap();
        assert!(read(id, n.changes, 0).unwrap().rows.is_empty());
        close(id).unwrap();
        assert!(read(id, 0, 0).is_err());
    }

    #[test]
    fn questions_are_answered_and_the_size_is_known() {
        let id = sh("stty raw -echo; printf 'ab\\033[6n'; dd bs=1 count=6 2>/dev/null | od -An -c | tr -d ' \\n'; stty size; \
                     read x; stty size; stty sane; sleep 9", 24, 80);
        let mut s = Vec::new();
        until(id, &mut s, |s, _| s.iter().any(|r| r.contains("033[1;3R")) && s.iter().any(|r| r.contains("24 80")));
        resize(id, 30, 100).unwrap();
        write(id, "\n", false).unwrap();
        until(id, &mut s, |s, _| s.iter().any(|r| r.contains("30 100")));
        close(id).unwrap();
    }

    #[test]
    fn a_lot_of_output_costs_little_and_can_be_looked_back_at() {
        let id = sh("i=0; while [ $i -lt 3000 ]; do echo line $i; i=$((i+1)); done; sleep 9", 10, 40);
        let mut s = Vec::new();
        until(id, &mut s, |s, _| s.iter().any(|r| r.contains("line 2999")));
        let n = read(id, 0, 0).unwrap();
        assert_eq!(n.history, HISTORY);
        let n = read(id, 0, 100).unwrap();
        assert_eq!(n.back, 100);
        assert!(n.rows[0].contains("line 2891"), "{:?}", n.rows);
        assert_eq!(n.cursor, None);
        assert_eq!(read(id, 0, 1 << 40).unwrap().back, HISTORY);
        close(id).unwrap();
    }

    #[test]
    fn a_wide_coloured_screen_comes_in_pieces() {
        let id = sh("i=0; while [ $i -lt 6000 ]; do printf '\\033[4%dmx' $((i%8)); i=$((i+1)); done; printf '\\033[0mZ'; sleep 9", 50, 200);
        let mut s = Vec::new();
        until(id, &mut s, |s, n| s.iter().any(|r| r.contains('Z')) && !n.more);
        let n = read(id, 0, 0).unwrap();
        assert!(n.rows[1].starts_with("00") && !n.rows[1].starts_with("0000"));
        assert!(n.more && n.rows.iter().map(String::len).sum::<usize>() <= ANSWER);
        close(id).unwrap();
    }

    #[test]
    fn control_c_ends_a_program_even_if_encored_ignores_it() {
        // SAFETY: nothing in the tests handles or sends this signal
        let before = unsafe { libc::signal(libc::SIGINT, libc::SIG_IGN) };
        let id = sh("echo ready; sleep 60; echo went on", 5, 20);
        // SAFETY: as above
        unsafe { libc::signal(libc::SIGINT, before) };
        let mut s = Vec::new();
        until(id, &mut s, |s, _| s.first().is_some_and(|r| r.contains("ready")));
        write(id, "\x03", false).unwrap();
        until(id, &mut s, |_, n| n.ended);
        close(id).unwrap();
    }

    #[test]
    fn closing_the_window_ends_what_runs_in_it() {
        let id = sh("trap '' HUP; echo ready; while :; do sleep 1; done", 5, 20);
        let mut s = Vec::new();
        until(id, &mut s, |s, _| s.first().is_some_and(|r| r.contains("ready")));
        let pid = lock(&SESSIONS).all[&id].child.id();
        close(id).unwrap();
        assert!(!std::path::Path::new(&format!("/proc/{pid}")).exists());
    }

    #[test]
    fn a_program_that_does_not_read_is_not_waited_for() {
        let id = sh("stty raw -echo; echo ready; sleep 9", 5, 20);
        let mut s = Vec::new();
        until(id, &mut s, |s, _| s.first().is_some_and(|r| r.contains("ready")));
        let t = Instant::now();
        let r = write(id, &"x".repeat(100_000), true);
        assert!(r.is_err() && t.elapsed() < Duration::from_secs(3), "{r:?} {:?}", t.elapsed());
        close(id).unwrap();
    }

    fn said(script: &str) -> (u64, String) {
        let mut c = Command::new("/bin/sh");
        c.arg("-c").arg(script);
        let id = launch(c, None).unwrap();
        let (mut text, mut status) = (String::new(), 0);
        for _ in 0..600 {
            let o = output(id, text.len()).unwrap();
            status = o.status;
            text += &o.pieces.concat();
            assert!(o.pieces.iter().all(|p| p.len() <= PIECE));
            assert!(o.next == 0 || o.next == text.len());
            if o.done && o.next == 0 {
                assert!(output(id, 0).is_err());
                break;
            }
            std::thread::sleep(Duration::from_millis(if o.done { 0 } else { 10 }));
        }
        (status, text)
    }

    #[test]
    fn a_command_without_a_window_gives_its_output() {
        assert_eq!(said("echo one; echo two; echo no >&2"), (0, "one\rtwo".into()));
        assert_eq!(said("true"), (0, String::new()));
        assert_eq!(said("echo out; echo wrong >&2; exit 3"), (3, "wrong".into()));
        assert_eq!(said("kill -9 $$").0, 137);
        let (s, t) = said("i=0; while [ $i -lt 3000 ]; do echo \"$i äöü\"; i=$((i+1)); done");
        assert!(s == 0 && t.starts_with("0 äöü\r1 äöü") && t.ends_with("\r2999 äöü"));
        let t = Instant::now();
        assert_eq!(said("sleep 30 & echo left"), (0, "left".into()));
        assert!(t.elapsed() < Duration::from_secs(5));
    }

    #[test]
    fn a_command_can_be_stopped() {
        let mut c = Command::new("/bin/sh");
        c.arg("-c").arg("sleep 30; echo x");
        let id = launch(c, None).unwrap();
        assert!(!output(id, 0).unwrap().done);
        let group = lock(&JOBS)[&id].group;
        stop(id).unwrap();
        // it is gone once it has been waited for, soon but not at once
        // SAFETY: only asks whether the group is there
        let there = || unsafe { libc::kill(-group, 0) } == 0;
        for _ in 0..100 {
            if !there() {
                break;
            }
            std::thread::sleep(Duration::from_millis(50));
        }
        assert!(!there());
        assert!(output(id, 0).is_err());
    }

    #[test]
    fn paths_are_quoted_for_the_shell() {
        assert_eq!(quoted("/home/a-b_1.txt"), "/home/a-b_1.txt");
        assert_eq!(quoted("/a b"), "'/a b'");
        assert_eq!(quoted("/it's; $(x)"), "'/it'\\''s; $(x)'");
        assert_eq!(quoted("/é"), "'/é'");
    }

    #[test]
    fn programs_that_ask_get_the_mouse() {
        use vt100::MouseProtocolEncoding as E;
        assert_eq!(mouse_report(E::Sgr, "down", 2, 4, false), b"\x1b[<0;5;3M");
        assert_eq!(mouse_report(E::Sgr, "drag", 2, 4, true), b"\x1b[<48;5;3M");
        assert_eq!(mouse_report(E::Sgr, "up", 2, 4, false), b"\x1b[<0;5;3m");
        assert_eq!(mouse_report(E::Default, "up", 0, 0, false), b"\x1b[M#!!");
        assert_eq!(mouse_report(E::Default, "down", 0, 300, false), b"\x1b[M \xff!");
        assert_eq!(mouse_report(E::Utf8, "down", 0, 200, false), "\x1b[M \u{e9}!".as_bytes());

        let id = sh("echo plain; read x; stty raw -echo; printf '\\033[?1000h\\033[?1006hasks'; head -c 9 | cat -v; sleep 9", 5, 20);
        let mut s = Vec::new();
        until(id, &mut s, |s, _| s.first().is_some_and(|r| r.contains("plain")));
        assert_eq!(mouse(id, "down", 1, 1, false), Ok(false));
        write(id, "\r", false).unwrap();
        until(id, &mut s, |s, _| s.iter().any(|r| r.contains("asks")));
        assert_eq!(mouse(id, "down", 1, 1, false), Ok(true));
        assert_eq!(mouse(id, "drag", 1, 2, false), Ok(true));   // not asked for: not sent
        until(id, &mut s, |s, _| s.iter().any(|r| r.contains("^[[<0;2;2M")));
        close(id).unwrap();
    }

    #[test]
    fn colours_come_down_to_sixteen() {
        use vt100::Color::{Default, Idx, Rgb};
        for (c, want) in [(Default, '-'), (Idx(12), 'c'), (Idx(196), '1'), (Idx(16), '0'), (Idx(255), 'f'), (Rgb(0, 140, 10), '2')] {
            assert_eq!(sixteen(c), want, "{c:?}");
        }
    }
}
