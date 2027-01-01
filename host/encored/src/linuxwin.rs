// SPDX-License-Identifier: GPL-2.0-or-later
//! The linux service: Mac OS's side of encore-ws, the window server for
//! Linux apps (host/windowserver). encored keeps one connection to the
//! window server's control socket; Mac OS polls it for events (new
//! windows, titles, sizes, cursors, closes) and sends it placement, focus
//! and input. Frames never pass through here: macrt reads them directly.
//!
//! The protocol is encore-ws's own line protocol (documented in
//! host/windowserver/encore-ws.c); lines pass through unchanged except
//! that outgoing ones must be single printable lines. "hello" from the
//! server means a fresh start (a new or restarted window server): the
//! Mac side forgets every window and rebuilds from what follows.

use crate::within::Within;
use std::collections::VecDeque;
use std::io::{BufRead, BufReader, Write};
use std::os::unix::net::UnixStream;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

/// Events kept for a Mac side that is slow to poll; past this the oldest
/// go (a "hello" replay rebuilds the picture when that matters).
const QUEUE_MAX: usize = 4096;
/// Lines handed over per poll, so one Bridge reply stays small.
const POLL_MAX: usize = 64;
const RETRY: Duration = Duration::from_secs(2);
/// The most clipboard text that crosses, in bytes (WS_CLIP_MAX in
/// host/windowserver/wsproto.h).
pub const CLIP_MAX: usize = 65536;

/// The Linux user's home folder on the PC; apps see it as /home/linux.
pub fn home_dir() -> PathBuf {
    std::env::var_os("ENCORED_LINUX_HOME").map(PathBuf::from).unwrap_or_else(|| "/var/lib/encoreos/linux-home".into())
}

/// encore-ws's text encoding (ws_encode): '%', spaces, control
/// characters and DEL as %XX.
pub fn encode(text: &str) -> String {
    let mut bytes = Vec::with_capacity(text.len());
    for b in text.bytes() {
        if b == b'%' || b <= b' ' || b == 0x7f {
            bytes.extend_from_slice(format!("%{b:02X}").as_bytes());
        } else {
            bytes.push(b); // other UTF-8 bytes pass through whole
        }
    }
    String::from_utf8(bytes).expect("only ASCII bytes were replaced")
}

/// Reverses encode (ws_decode); bytes that do not form UTF-8 are
/// replaced.
pub fn decode(enc: &str) -> String {
    let b = enc.as_bytes();
    let mut out = Vec::with_capacity(b.len());
    let hex = |c: u8| (c as char).to_digit(16);
    let mut i = 0;
    while i < b.len() {
        if b[i] == b'%' && i + 2 < b.len() {
            if let (Some(h), Some(l)) = (hex(b[i + 1]), hex(b[i + 2])) {
                out.push((h * 16 + l) as u8);
                i += 3;
                continue;
            }
        }
        out.push(b[i]);
        i += 1;
    }
    String::from_utf8_lossy(&out).into_owned()
}

struct Inner {
    events: VecDeque<String>,
    /// The latest text a Linux app copied (decoded), with a count Mac OS
    /// uses to tell a new copy from one it already took.
    clip: String,
    clip_serial: u64,
    /// What a Linux app drags at the moment: a count, files, or text
    drag: (u64, Vec<PathBuf>, String),
    /// How the latest text is styled, when it is (style.rs), and how the
    /// next text from Mac OS will be
    style: Option<crate::style::Styled>,
    next_style: Option<crate::style::Styled>,
    /// The latest picture a Linux app copied, and as last made for Mac OS
    /// (its scale and PICT); one being received from Mac OS.
    picture: Option<crate::picture::Picture>,
    pict: Option<(u64, usize, Arc<Vec<u8>>)>,
    incoming: Option<crate::picture::Picture>,
    writer: Option<UnixStream>,
    last_try: Option<Instant>,
}

pub struct LinuxWin {
    path: PathBuf,
    inner: Arc<Mutex<Inner>>,
    /// Linux commands that want to run as root and wait for the person
    pub asks: crate::linuxroot::Asks,
    pub choices: crate::filedialog::Choices,
    pub trash: Mutex<crate::trash::Trash>,
    /// When the files below were last looked at: Linux Windows asks up to
    /// 60 times a second, and they are a matter of whole moments.
    looked: Mutex<Option<std::time::Instant>>,
    pub changes: crate::changes::Changes,
    pub menus: crate::appmenu::Menus,
}

/// The HTML the window server left beside a copied text.
fn read_html(path: &Path) -> Option<String> {
    use std::io::Read;
    use std::os::unix::fs::OpenOptionsExt;
    let f = std::fs::OpenOptions::new().read(true).custom_flags(libc::O_NOFOLLOW | libc::O_NONBLOCK).open(path).ok()?;
    let m = f.metadata().ok()?;
    if !m.is_file() || m.len() > crate::style::HTML_MAX {
        return None;
    }
    let mut b = Vec::new();
    f.take(crate::style::HTML_MAX).read_to_end(&mut b).ok()?;
    if let Some(u) = b.strip_prefix(b"\xff\xfe") {        // some programs write UTF-16
        let u: Vec<u16> = u.chunks_exact(2).map(|c| u16::from_le_bytes([c[0], c[1]])).collect();
        return Some(String::from_utf16_lossy(&u));
    }
    Some(String::from_utf8_lossy(&b).into_owned())
}

fn write_html(path: &Path, html: &str) -> Result<(), String> {
    if html.len() as u64 > crate::style::HTML_MAX {
        return Err("too long".into());
    }
    crate::picture::write_whole(path, |w| w.write_all(html.as_bytes()).map_err(|e| e.to_string()))
}

impl LinuxWin {
    pub fn new() -> LinuxWin {
        let path = std::env::var_os("ENCORED_WS")
            .map(PathBuf::from)
            .unwrap_or_else(|| PathBuf::from("/run/encoreos/encore-ws.sock"));
        LinuxWin { path, asks: Default::default(), choices: Default::default(), trash: Default::default(), looked: Default::default(), menus: Default::default(), changes: Default::default(), inner: Arc::new(Mutex::new(Inner { events: VecDeque::new(), clip: String::new(), clip_serial: 0, drag: (0, Vec::new(), String::new()), style: None, next_style: None, picture: None, pict: None, incoming: None, writer: None, last_try: None })) }
    }

    /// Connects when not connected (at most every 2 s); a reader thread
    /// queues the server's events until it hangs up.
    fn ensure(&self) -> bool {
        let mut g = self.inner.lock().unwrap();
        if g.writer.is_some() {
            return true;
        }
        if g.last_try.is_some_and(|t| t.elapsed() < RETRY) {
            return false;
        }
        g.last_try = Some(Instant::now());
        let Ok(stream) = UnixStream::connect(&self.path) else { return false };
        let Ok(reader) = stream.try_clone() else { return false };
        g.writer = Some(stream);
        let inner = Arc::clone(&self.inner);
        let dir = self.picture_dir();
        let menus = self.menus.clone();
        std::thread::spawn(move || {
            for line in BufReader::new(reader).lines() {
                let Ok(line) = line else { break };
                if menus.window_event(&line) {
                    continue;
                }
                // A picture is read before the lock is taken: a large one
                // takes a while. Mac OS hears "picture N".
                let picture = if line == "picture" {
                    match crate::picture::read_file(&dir.join("picture-linux.png")) {
                        Ok(p) => Some(p),
                        Err(e) => { eprintln!("encored: a copied picture was not understood: {e}"); continue }
                    }
                } else {
                    None
                };
                // "styled TEXT": the application offered HTML, too, which is
                // in a file beside the pictures
                let (line, style) = match line.strip_prefix("styled ") {
                    Some(t) => {
                        let html = read_html(&dir.join("clip-linux.html"));
                        let style = html.and_then(|h| crate::style::from_html(&h, &decode(t)));
                        (format!("clip {t}"), style)
                    }
                    None => (line, None),
                };
                let mut g = inner.lock().unwrap();
                // So is what an app drags: "dragging N", linux.drag_get
                let line = match line.strip_prefix("dragging ") {
                    Some(what) => {
                        g.drag.0 += 1;
                        g.drag.1 = what.strip_prefix("files ").map(|f| f.split(' ').map(|p| PathBuf::from(decode(p))).collect()).unwrap_or_default();
                        g.drag.2 = what.strip_prefix("text ").map(decode).unwrap_or_default();
                        format!("dragging {}", g.drag.0)
                    }
                    None => line,
                };
                // The clipboard is kept here rather than queued: it can be
                // 190 KB encoded, and only the newest copy matters. Mac OS
                // hears "clip N" and fetches it with linux.clip_get.
                let line = match line.strip_prefix("clip") {
                    Some(rest) if rest.is_empty() || rest.starts_with(' ') => {
                        g.clip = decode(rest.trim_start());
                        g.style = style;
                        g.clip_serial += 1;
                        format!("clip {}", g.clip_serial)
                    }
                    _ => line,
                };
                let line = match picture {
                    Some(p) => {
                        g.picture = Some(p);
                        g.pict = None;
                        g.clip_serial += 1;
                        format!("picture {}", g.clip_serial)
                    }
                    None => line,
                };
                // only the newest pointer matters; an animated one changes
                // faster than Mac OS asks
                if line.starts_with("cursor ") {
                    g.events.retain(|e| !e.starts_with("cursor "));
                }
                if g.events.len() >= QUEUE_MAX {
                    g.events.pop_front();
                }
                g.events.push_back(line);
            }
            let mut g = inner.lock().unwrap();
            g.writer = None;
            g.events.push_back("down".into());
        });
        true
    }

    /// Up to POLL_MAX queued events, oldest first; "down" when there is no
    /// window server (Linux apps are not running or not installed).
    /// `volumes` is asked for Mac OS's disks when a document is to be opened.
    pub fn poll(&self, volumes: impl Fn() -> Vec<crate::pcdisks::Volume>) -> Vec<String> {
        let up = self.ensure();
        let mut g = self.inner.lock().unwrap();
        let n = g.events.len().min(POLL_MAX);
        let mut out: Vec<String> = g.events.drain(..n).collect();
        drop(g);                    // reading desktop files needs no lock
        for l in out.iter_mut().filter(|l| l.starts_with("app ")) {
            let (line, session) = with_desktop_id(std::mem::take(l), &app_dirs());
            *l = line;
            if let Some((id, app)) = l[4..].split_once(' ') {
                self.menus.window_app(id.parse().unwrap_or(0), &decode(app), &session);
            }
        }
        for l in notifications(&notify_spool()) {
            match l.strip_prefix("link ") {
                Some(url) => out.push(self.link(url)),
                None => match l.strip_prefix("document ") {
                    Some(file) => out.push(self.document(file, &volumes())),
                    None => out.push(l),
                },
            }
        }
        out.extend(crate::inuse::event());
        out.extend(self.asks.events());
        out.extend(self.choices.events());
        out.extend(self.menus.events());
        let now = std::time::Instant::now();
        let mut looked = self.looked.lock().unwrap_or_else(std::sync::PoisonError::into_inner);
        let due = looked.is_none_or(|t| now.duration_since(t).as_millis() >= 300);
        if due {
            *looked = Some(now);
        }
        drop(looked);
        if due && crate::pcdisks::mac_is_connected() {
            out.extend(self.changes.events(&volumes, std::time::Instant::now()));
            let mut trash = self.trash.lock().unwrap_or_else(std::sync::PoisonError::into_inner);
            out.extend(trash.look(&home_dir(), &volumes, crate::pcdisks::linux_ids(), std::time::Instant::now()).iter().map(|p| format!("trash {}", encode(p))));
        }
        if out.is_empty() && !up {
            out.push("down".into());
        }
        out
    }

    /// A link clicked in a Linux app: opened in a browser (or mail program)
    /// of the Linux system when there is one, as today's pages need today's
    /// browser, and the event "opened ID" brings its windows forward;
    /// otherwise "link ADDRESS", for the Mac's.
    fn link(&self, url: &str) -> String {
        if let Some(app) = link_app(url, &entries(&app_dirs())) {
            if self.write(&[format!("launch {app} {}", encode(url))]).is_ok() {
                return format!("opened {app}");
            }
        }
        if url.len() > LINK_MAX {
            "notify Linux\tA link could not be opened\tIts address is too long for Mac OS.".into()
        } else {
            format!("link {url}")
        }
    }

    /// A document a Linux app wants opened (its path as the app sees it):
    /// opened with a Linux application, or "document TYPE PATH" for the
    /// Finder, both encoded (kinds.rs decides).
    fn document(&self, inside: &str, vols: &[crate::pcdisks::Volume]) -> String {
        use crate::kinds::Opener;
        let home = home_dir();
        let name: String = inside.rsplit('/').next().unwrap_or("").chars().filter(|c| !c.is_control()).collect();
        let why = match crate::filedialog::outside(&home, inside).filter(|f| f.is_file()) {
            None => "It is in a place that only the application can see.",
            Some(f) => match crate::kinds::opener(&f, &entries(&app_dirs()), &home, &system_root()) {
                Opener::Linux(app) => {
                    let line = crate::documents::command(&app, std::slice::from_ref(&f));
                    if line.is_some_and(|l| self.write(&[l]).is_ok()) {
                        return format!("opened {app}");
                    }
                    "Linux applications are not running."
                }
                Opener::Mac(t) => match crate::documents::mac_path(vols, &f) {
                    Some(p) => return format!("document {} {}", encode(t), encode(&p)),
                    None => "Mac OS does not have the disk that it is on.",
                },
                Opener::Nothing => "No application that opens this kind of document is installed.",
            },
        };
        format!("notify Linux\t{name} could not be opened\t{why}")
    }

    /// The latest text copied in a Linux app, and its serial number.
    pub fn clip(&self) -> (String, u64) {
        let g = self.inner.lock().unwrap();
        (g.clip.clone(), g.clip_serial)
    }

    /// What is being dragged under this number; nothing when it is over.
    pub fn dragged(&self, serial: u64) -> (Vec<PathBuf>, String) {
        let g = self.inner.lock().unwrap();
        if g.drag.0 == serial { (g.drag.1.clone(), g.drag.2.clone()) } else { Default::default() }
    }

    /// How that text is styled (nothing: plain text), and its serial number.
    pub fn clip_style(&self) -> (crate::style::Styled, u64) {
        let g = self.inner.lock().unwrap();
        (g.style.clone().unwrap_or_default(), g.clip_serial)
    }

    /// The styling of the text that the next set_clip brings.
    pub fn set_clip_style(&self, runs: &[u8], fonts: &str) {
        let s = crate::style::Styled { runs: runs.to_vec(), fonts: fonts.to_string() };
        self.inner.lock().unwrap().next_style = (!runs.is_empty()).then_some(s);
    }

    /// Where the window server and encored leave pictures for each other:
    /// the server's runtime directory.
    fn picture_dir(&self) -> PathBuf {
        std::env::var_os("ENCORED_WS_RUN").map(PathBuf::from).unwrap_or_else(|| PathBuf::from("/run/encoreos-linux"))
    }

    /// The picture last copied in a Linux app as a PICT: a piece of it from
    /// `offset`, and its whole size. `scale` 2 and more: smaller, for a Mac
    /// that has no memory for it.
    pub fn picture(&self, scale: usize, offset: usize, piece: usize) -> Option<(Vec<u8>, usize)> {
        let mut g = self.inner.lock().unwrap();
        let serial = g.clip_serial;
        let pict = match &g.pict {
            Some((s, n, p)) if *s == serial && *n == scale => p.clone(),
            _ => {
                let p = Arc::new(g.picture.as_ref()?.for_mac(scale).pict());
                g.pict = Some((serial, scale, p.clone()));
                p
            }
        };
        let from = offset.min(pict.len());
        Some((pict[from..(from + piece).min(pict.len())].to_vec(), pict.len()))
    }

    /// A piece of a picture copied in Mac OS (rows of red, green, blue).
    /// The last one makes it the Linux apps' clipboard; returns whether it
    /// was the last.
    pub fn set_picture(&self, w: usize, h: usize, offset: usize, data: &[u8]) -> Result<bool, (String, String)> {
        let bad = |m: &str| Err(("bad-args".to_string(), m.to_string()));
        if w == 0 || h == 0 || w > 8192 || h > 8192 || w * h > 16 << 20 {
            return bad("that picture is too large");
        }
        let mut g = self.inner.lock().unwrap();
        if offset == 0 {
            g.incoming = Some(crate::picture::Picture { w, h, rgb: Vec::new() });
        }
        let Some(p) = g.incoming.as_mut().filter(|p| p.w == w && p.h == h && p.rgb.len() == offset) else {
            return bad("the pieces of a picture come one after the other");
        };
        if offset + data.len() > w * h * 3 {
            return bad("more than the picture holds");
        }
        p.rgb.extend(data);
        if p.rgb.len() < w * h * 3 {
            return Ok(false);
        }
        let p = g.incoming.take().unwrap();
        drop(g);
        crate::picture::write_file(&p, &self.picture_dir().join("picture-mac.png")).map_err(|e| ("io".to_string(), e))?;
        self.send(&["picture".to_string()]).map(|_| true)
    }

    /// Makes text copied in Mac OS the Linux apps' clipboard.
    pub fn set_clip(&self, text: &str) -> Result<(), (String, String)> {
        let style = self.inner.lock().unwrap().next_style.take();
        if text.len() > CLIP_MAX {
            return Err(("too-big".into(), "The clipboard holds too much text for Linux applications.".into()));
        }
        if !self.ensure() {
            return Err(("down".into(), "Linux applications are not running.".into()));
        }
        let mut g = self.inner.lock().unwrap();
        let Some(w) = g.writer.as_mut() else {
            return Err(("down".into(), "Linux applications are not running.".into()));
        };
        let html = style.and_then(|s| crate::style::to_html(text, &s.runs, &s.fonts));
        let styled = html.is_some_and(|h| write_html(&self.picture_dir().join("clip-mac.html"), &h).is_ok());
        let line = format!("{} {}\n", if styled { "styled" } else { "clip" }, encode(text));
        if w.write_all(line.as_bytes()).is_err() {
            g.writer = None;
            return Err(("down".into(), "Linux applications stopped.".into()));
        }
        Ok(())
    }

    /// Sends command lines; returns how many were sent.
    pub fn send(&self, lines: &[String]) -> Result<u64, (String, String)> {
        if lines.iter().any(|l| l.is_empty() || l.len() > 1000 || l.chars().any(|c| c.is_control())) {
            return Err(("bad-args".into(), "each command must be one line of text".into()));
        }
        for l in lines {
            if let Some(id) = l.strip_prefix("focus ").and_then(|n| n.parse().ok()).filter(|n| *n > 0) {
                self.menus.front(id, false);
            }
        }
        self.write(lines)
    }

    /// Command lines made here, which may be longer.
    pub fn write(&self, lines: &[String]) -> Result<u64, (String, String)> {
        if !self.ensure() {
            return Err(("down".into(), "Linux applications are not running.".into()));
        }
        let mut g = self.inner.lock().unwrap();
        let Some(w) = g.writer.as_mut() else {
            return Err(("down".into(), "Linux applications are not running.".into()));
        };
        let mut buf = String::new();
        for l in lines {
            buf.push_str(l);
            buf.push('\n');
        }
        if w.write_all(buf.as_bytes()).is_err() {
            g.writer = None;
            return Err(("down".into(), "Linux applications stopped.".into()));
        }
        Ok(lines.len() as u64)
    }
}

/// An installed app that is meant to be shown, from its desktop entry.
pub struct Entry {
    pub id: String,
    pub name: String,
    /// StartupWMClass: what the app calls its windows, when that is not the ID
    pub wm_class: String,
    /// the program it runs (last path component; Flatpak's --command)
    pub program: String,
    /// the address schemes it opens ("http", "mailto")
    pub schemes: Vec<String>,
    /// all the MIME types it opens
    pub mimes: Vec<String>,
}

/// The program a desktop entry's Exec line runs, for matching windows.
/// Wrappers that say nothing about the app are left out.
fn exec_program(exec: &str) -> String {
    if let Some(c) = exec.split_whitespace().find_map(|w| w.strip_prefix("--command=")) {
        return c.rsplit('/').next().unwrap_or("").to_string();
    }
    let word = exec.split_whitespace()
        .find(|w| !w.contains('=') && w.trim_matches('"').rsplit('/').next() != Some("env"))
        .unwrap_or("").trim_matches('"');
    match word.rsplit('/').next().unwrap_or("") {
        "flatpak" | "sh" | "bash" | "python3" | "python" => String::new(),
        p => p.to_string(),
    }
}

/// Desktop entries of Type=Application that are meant to be shown. The
/// first file found for an ID wins, as in XDG.
pub fn entries(dirs: &[PathBuf]) -> Vec<Entry> {
    let mut seen = std::collections::BTreeSet::new();
    let mut out = Vec::new();
    for d in dirs {
        let Ok(rd) = std::fs::read_dir(d.join("applications")) else { continue };
        let mut files: Vec<_> = rd.flatten().map(|e| e.path()).collect();
        files.sort();
        for f in files {
            let Some(id) = f.file_name().and_then(|n| n.to_str()).and_then(|n| n.strip_suffix(".desktop")) else {
                continue;
            };
            if !seen.insert(id.to_string()) {
                continue;
            }
            let Ok(text) = std::fs::read_to_string(&f) else { continue };
            let (mut entry, mut ok, mut app) = (false, true, false);
            let (mut name, mut wm_class, mut program) = (String::new(), String::new(), String::new());
            let mut mimes: Vec<String> = Vec::new();
            for line in text.lines() {
                if line.starts_with('[') {
                    entry = line == "[Desktop Entry]";
                    continue;
                }
                if !entry {
                    continue;
                }
                match line.split_once('=') {
                    Some(("Name", v)) if name.is_empty() => name = v.trim().to_string(),
                    Some(("Type", v)) => app = v.trim() == "Application",
                    Some(("StartupWMClass", v)) => wm_class = v.trim().to_string(),
                    Some(("Exec", v)) => program = exec_program(v),
                    Some(("MimeType", v)) => mimes = v.split(';').map(|t| t.trim().to_string()).filter(|t| !t.is_empty()).collect(),
                    Some(("NoDisplay" | "Hidden" | "Terminal", v)) if v.trim() == "true" => ok = false,
                    _ => {}
                }
            }
            let valid_id = !id.is_empty() && !id.starts_with('.')
                && id.chars().all(|c| c.is_ascii_alphanumeric() || matches!(c, '.' | '_' | '-'));
            if ok && app && !name.is_empty() && valid_id && !name.contains('\t') {
                let schemes = mimes.iter().filter_map(|t| t.strip_prefix("x-scheme-handler/")).map(String::from).collect();
                out.push(Entry { id: id.to_string(), name, wm_class, program, schemes, mimes });
            }
        }
    }
    out
}

/// Installed Linux apps that can be started from Mac OS: "ID TAB Name",
/// sorted by name.
pub fn apps(dirs: &[PathBuf]) -> Vec<String> {
    let mut out = entries(dirs);
    out.sort_by_key(|e| e.name.to_lowercase());
    out.into_iter().map(|e| format!("{}\t{}", e.id, e.name)).collect()
}

/// What the Applications menu calls the app with this desktop ID.
pub fn app_name(id: &str) -> Option<String> {
    entries(&app_dirs()).into_iter().find(|e| e.id == id).map(|e| e.name)
}

/// The longest address given to Mac OS (an event is at most 1023 bytes).
const LINK_MAX: usize = 1000;

/// An address a Linux app wants opened, if it is one of the web or mail;
/// what is not printable ASCII, and spaces, percent-encoded.
fn clean_link(url: &str) -> Option<String> {
    let url = url.trim();
    if !["http://", "https://", "ftp://", "mailto:"].iter().any(|s| url.starts_with(s) && url.len() > s.len()) {
        return None;
    }
    Some(url.bytes().map(|b| if b.is_ascii_graphic() { (b as char).to_string() } else { format!("%{b:02X}") }).collect())
}

/// The installed app that opens such an address, the first by name.
fn link_app(url: &str, entries: &[Entry]) -> Option<String> {
    let scheme = url.split(':').next()?;
    entries.iter().filter(|e| e.schemes.iter().any(|s| s == scheme))
        .min_by_key(|e| e.name.to_lowercase()).map(|e| e.id.clone())
}

/// The desktop ID of the installed app a window belongs to, from what the
/// window calls its app (Wayland app_id, X11 class). Mac OS matches windows
/// to the Finder icons by that ID, but Debian's names and many X11 classes
/// differ ("Navigator", "Gimp-2.10", "libreoffice-writer"). In order: the
/// ID, StartupWMClass, the ID's last part ("org.gnome.TextEditor" and
/// "TextEditor"), the program run; case ignored. None when nothing fits.
fn desktop_id(app: &str, entries: &[Entry]) -> Option<String> {
    let same = |s: &str| !s.is_empty() && s.eq_ignore_ascii_case(app);
    entries.iter().find(|e| same(&e.id))
        .or_else(|| entries.iter().find(|e| same(&e.wm_class)))
        .or_else(|| entries.iter().find(|e| e.id.contains('.') && same(e.id.rsplit('.').next().unwrap_or(""))))
        .or_else(|| entries.iter().find(|e| same(&e.program)))
        .map(|e| e.id.clone())
}

/// "app N NAME [SESSION]" from the window server as "app N ID", with the
/// desktop ID, and the session's app. A name that is no installed app's is
/// the session's: GTK 3 calls a Python program's windows "python3".
fn with_desktop_id(line: String, dirs: &[PathBuf]) -> (String, String) {
    let mut w = line.split(' ');
    let (Some("app"), Some(win), Some(name), session) = (w.next(), w.next(), w.next(), w.next().map(decode).unwrap_or_default()) else { return (line, String::new()) };
    let entries = entries(dirs);
    let id = desktop_id(&decode(name), &entries)
        .or_else(|| entries.iter().find(|e| !session.is_empty() && e.id == session).map(|e| e.id.clone()))
        .unwrap_or_else(|| decode(name));
    (format!("app {win} {}", encode(&id)), session)
}

/// Where apps are installed: the Linux user's own, then the system's and
/// Flatpak's.
pub fn app_dirs() -> Vec<PathBuf> {
    let home = std::env::var_os("ENCORED_LINUX_HOME")
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from("/var/lib/encoreos/linux-home"));
    let mut v = vec![home.join(".local/share")];
    let xdg = std::env::var("ENCORED_XDG_DATA_DIRS").unwrap_or_else(|_| "/usr/local/share:/usr/share".into());
    v.extend(xdg.split(':').filter(|s| !s.is_empty()).map(PathBuf::from));
    v.push(PathBuf::from("/var/lib/flatpak/exports/share"));
    // apps installed in the Linux system (Debian with Flatpak)
    let sys = system_root();
    v.push(sys.join("var/lib/flatpak/exports/share"));
    v.push(sys.join("usr/local/share"));
    v.push(sys.join("usr/share"));          // sudo apt install
    v
}

pub fn system_root() -> PathBuf {
    std::env::var_os("ENCOREOS_LINUX_SYSTEM")
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from("/var/lib/encoreos/linux-system"))
}

/// Getting Linux apps: tools/encoreos/linuxsystem.py does the work (Debian
/// set up on first use, Flatpak and Flathub inside it); one job at a time
/// runs in the background and reports through its status file.
pub struct Jobs {
    child: Mutex<Option<std::process::Child>>,
}

fn tool(args: &[&str]) -> std::process::Command {
    pytool("encoreos.linuxsystem", args)
}

/// Where Linux apps' notifications wait (notifyd.py in each app's D-Bus
/// session writes one file each; linux-run shares the directory).
pub fn notify_spool() -> PathBuf {
    std::env::var_os("ENCORED_NOTIFY_SPOOL").map(PathBuf::from).unwrap_or_else(|| "/run/encoreos-linux/notify".into())
}

/// The waiting notifications as "notify APP<TAB>SUMMARY<TAB>BODY" events,
/// oldest first, and removed. At most three at a time; a flood (more than
/// ten waiting) keeps only the newest ten, as nobody reads a stack of
/// alerts. A clicked link (links/open-link) waits in the same place, as
/// "link" and the address on the next line, and becomes "link ADDRESS"; a
/// document likewise, "document" and its path or file: address.
pub fn notifications(dir: &std::path::Path) -> Vec<String> {
    let Ok(rd) = std::fs::read_dir(dir) else { return Vec::new() };
    let mut names: Vec<String> = rd.filter_map(|e| e.ok())
        .map(|e| e.file_name().to_string_lossy().to_string())
        .filter(|n| !n.starts_with('.'))
        .collect();
    if names.is_empty() {
        return Vec::new();
    }
    // "NANOSECONDS-PID": numeric order is time order
    names.sort_by_key(|n| n.split('-').next().and_then(|t| t.parse::<u128>().ok()).unwrap_or(0));
    let drop = names.len().saturating_sub(10);
    for n in &names[..drop] {
        let _ = std::fs::remove_file(dir.join(n));
    }
    let mut out = Vec::new();
    for n in names[drop..].iter().take(3) {
        let p = dir.join(n);
        let text = std::fs::read(&p).map(|b| String::from_utf8_lossy(&b[..b.len().min(8192)]).to_string()).unwrap_or_default();
        let _ = std::fs::remove_file(&p);
        if let Some(url) = text.strip_prefix("link\n") {
            out.extend(url.lines().next().and_then(clean_link).map(|u| format!("link {u}")));
            continue;
        }
        if let Some(file) = text.strip_prefix("document\n") {
            out.extend(file.lines().next().map(|f| match f.strip_prefix("file://") {
                Some(u) => decode(&u[u.find('/').unwrap_or(0)..]),
                None => f.to_string(),
            }).filter(|f| f.starts_with('/')).map(|f| format!("document {f}")));
            continue;
        }
        let line: String = text.lines().next().unwrap_or("").chars().filter(|c| *c == '\t' || !c.is_control()).collect();
        // with buttons: the question's tag and up to two texts
        let f: Vec<&str> = line.split('\t').collect();
        if f.len() == 3 || ((5..=6).contains(&f.len()) && is_tag(f[3])) {
            out.push(format!("notify {line}"));
        }
    }
    out
}

/// "HEX-NUMBER", which names a question of notifyd.py's.
fn is_tag(t: &str) -> bool {
    t.len() <= 40 && t.split_once('-').is_some_and(|(a, n)| !a.is_empty() && !n.is_empty()
        && a.bytes().all(|b| b.is_ascii_hexdigit()) && n.bytes().all(|b| b.is_ascii_digit()))
}

/// Which button of a notification was clicked (0: none), for notifyd.py, and
/// what the person wrote when the button is for a reply.
/// The directory belongs to the Linux apps: no link in it is followed, and
/// nothing that exists is written to.
pub fn notified(dir: &std::path::Path, tag: &str, choice: u64, reply: &str) -> std::io::Result<()> {
    use std::io::Write;
    use std::os::unix::fs::OpenOptionsExt;
    if !is_tag(tag) {
        return Err(std::io::ErrorKind::InvalidInput.into());
    }
    let d = std::fs::OpenOptions::new().read(true).custom_flags(libc::O_DIRECTORY | libc::O_NOFOLLOW).open(dir)?;
    let base = std::path::PathBuf::from(format!("/proc/self/fd/{}", std::os::fd::AsRawFd::as_raw_fd(&d)));
    // answers to programs that had ended are never picked up
    for e in std::fs::read_dir(&base)?.flatten().filter(|e| e.file_name().to_string_lossy().starts_with(".a")) {
        if e.metadata().and_then(|m| m.modified()).is_ok_and(|t| t.elapsed().is_ok_and(|a| a.as_secs() > 60)) {
            let _ = std::fs::remove_file(e.path());
        }
    }
    let tmp = base.join(format!(".a{tag}"));
    let mut f = std::fs::OpenOptions::new().write(true).create_new(true).mode(0o644).open(&tmp)?;
    write!(f, "{choice}")?;
    if !reply.is_empty() {
        write!(f, "\n{reply}")?;
    }
    let (uid, gid) = crate::pcdisks::linux_ids();
    let _ = std::os::unix::fs::fchown(&f, Some(uid), Some(gid));
    std::fs::rename(&tmp, base.join(format!(".answer-{tag}")))
}

/// One of EncoreOS's Python tools (tools/encoreos), as `python3 -m MODULE ARGS`.
pub fn pytool(module: &str, args: &[&str]) -> std::process::Command {
    let mut c = std::process::Command::new(std::env::var("ENCORED_PYTHON").unwrap_or_else(|_| "python3".into()));
    c.env("PYTHONPATH", std::env::var("ENCORED_PYTHONPATH").unwrap_or_else(|_| "/usr/lib/encoreos/python".into()));
    c.arg("-m").arg(module).args(args);
    c
}

impl Jobs {
    pub fn new() -> Jobs {
        Jobs { child: Mutex::new(None) }
    }

    fn busy(&self) -> bool {
        let mut g = self.child.lock().unwrap();
        match g.as_mut() {
            Some(c) => match c.try_wait() {
                Ok(Some(_)) | Err(_) => {
                    *g = None;
                    false
                }
                Ok(None) => true,
            },
            None => false,
        }
    }

    /// Install or remove a Flathub app (by its app ID) in the background.
    pub fn start(&self, what: &str, app: &str) -> Result<(), (String, String)> {
        let valid = app.split('.').count() >= 3
            && !app.starts_with('-')
            && app.chars().all(|c| c.is_ascii_alphanumeric() || matches!(c, '.' | '_' | '-'));
        if !valid || !matches!(what, "install" | "remove") {
            return Err(("bad-args".into(), "That is not a Flathub application.".into()));
        }
        self.spawn(&[what, app])
    }

    /// Removes the whole Linux system (Debian and every app) in the
    /// background; the Linux user's home stays.
    pub fn remove_system(&self) -> Result<(), (String, String)> {
        self.spawn(&["remove-system"])
    }

    /// Updates Debian and every Flathub app in the background.
    pub fn update(&self) -> Result<(), (String, String)> {
        self.spawn(&["update"])
    }

    fn spawn(&self, args: &[&str]) -> Result<(), (String, String)> {
        if self.busy() {
            return Err(("busy".into(), "Linux applications are already being installed, removed or updated. Wait until that is done.".into()));
        }
        let child = tool(args)
            .stdin(std::process::Stdio::null())
            .stdout(std::process::Stdio::null())
            .stderr(std::process::Stdio::null())
            .spawn()
            .map_err(|e| ("failed".to_string(), e.to_string()))?;
        *self.child.lock().unwrap() = Some(child);
        Ok(())
    }
}

/// Whether the Linux system is set up, and the bytes it takes on disk.
pub fn storage() -> Result<(bool, u64), (String, String)> {
    let out = tool(&["size"]).output_within(60).map_err(|e| ("failed".to_string(), e.to_string()))?;
    let text = String::from_utf8_lossy(&out.stdout);
    let mut it = text.split_whitespace();
    match (it.next(), it.next().and_then(|b| b.parse::<u64>().ok())) {
        (Some(s), Some(bytes)) if out.status.success() => Ok((s == "1", bytes)),
        _ => Err(("failed".into(), "The Linux system's size could not be measured.".into())),
    }
}

/// The Flathub apps that are installed: "ID TAB name".
pub fn installed() -> Result<Vec<String>, (String, String)> {
    let out = tool(&["installed"]).output_within(30).map_err(|e| ("failed".to_string(), e.to_string()))?;
    Ok(String::from_utf8_lossy(&out.stdout).lines().filter(|l| !l.is_empty()).map(String::from).collect())
}

/// Flathub apps for some words: "ID TAB name TAB summary".
pub fn search(words: &str) -> Result<Vec<String>, (String, String)> {
    if words.trim().is_empty() || words.len() > 100 {
        return Err(("bad-args".into(), "Type a few words to search for.".into()));
    }
    let out = tool(&["search", words])
        .output_within(60)
        .map_err(|e| ("failed".to_string(), e.to_string()))?;
    if !out.status.success() {
        return Err(("offline".into(),
            "Flathub could not be reached. Check that the computer is connected to the Internet.".into()));
    }
    Ok(String::from_utf8_lossy(&out.stdout).lines().filter(|l| !l.is_empty()).map(String::from).collect())
}

/// The last job's progress (linuxsystem.py's status file).
pub fn job_status() -> (String, u64, String, String) {
    let path = std::env::var_os("ENCOREOS_LINUX_STATE")
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from("/var/lib/encoreos/linux-system.status.json"));
    let text = std::fs::read_to_string(path).unwrap_or_default();
    if text.is_empty() {
        return ("none".into(), 0, String::new(), String::new());
    }
    let field = |k: &str| -> String {
        let key = format!("\"{k}\": ");
        text.find(&key)
            .map(|i| {
                let rest = &text[i + key.len()..];
                match rest.strip_prefix('"') {
                    Some(r) => r.split('"').next().unwrap_or("").to_string(),
                    None => rest.split([',', '}']).next().unwrap_or("").trim().to_string(),
                }
            })
            .unwrap_or_default()
    };
    (field("state"), field("percent").parse().unwrap_or(0), field("message"), field("app"))
}

#[cfg(test)]
mod notify_tests {
    #[test]
    fn a_browser_of_the_linux_system_takes_links() {
        let d = std::env::temp_dir().join(format!("encored-links-{}", std::process::id()));
        std::fs::create_dir_all(d.join("applications")).unwrap();
        let app = |id: &str, name: &str, rest: &str| std::fs::write(d.join(format!("applications/{id}.desktop")),
            format!("[Desktop Entry]\nType=Application\nName={name}\nExec=x %u\n{rest}\n")).unwrap();
        let dirs = vec![d.clone()];
        let who = |url: &str| super::link_app(url, &super::entries(&dirs));
        app("encoreos-link", "Internet", "NoDisplay=true\nMimeType=x-scheme-handler/https;x-scheme-handler/mailto;");
        app("org.editor", "Editor", "MimeType=text/plain;");
        assert_eq!(who("https://example.com/"), None);         // the Mac's browser
        app("org.mozilla.firefox", "Firefox", "MimeType=text/html;x-scheme-handler/http;x-scheme-handler/https;");
        app("org.web", "Web", "MimeType=x-scheme-handler/https;");
        assert_eq!(who("https://example.com/").as_deref(), Some("org.mozilla.firefox"));
        assert_eq!(who("mailto:a@example.com"), None);
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn spooled_notifications_become_events() {
        let d = std::env::temp_dir().join(format!("encored-notify-{}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        for i in 0..14u32 {
            std::fs::write(d.join(format!("{}-1", 1000 + i)), format!("App\tTitle {i}\tBody\n")).unwrap();
        }
        std::fs::write(d.join(".2000-1"), "App\tunfinished\t\n").unwrap();
        std::fs::write(d.join("1999-1"), "not three fields\n").unwrap();
        // buttons: a question with its tag, and one with a wrong tag
        let q = d.join(".q");
        std::fs::create_dir_all(&q).unwrap();
        std::fs::write(q.join("1-1"), "Chat\tAnn\tHello\tab12-7\tOpen Chat\tMark as Read\n").unwrap();
        std::fs::write(q.join("2-1"), "Chat\tAnn\tHello\t../x-7\tOpen\n").unwrap();
        assert_eq!(super::notifications(&q), ["notify Chat\tAnn\tHello\tab12-7\tOpen Chat\tMark as Read"]);
        super::notified(&q, "ab12-7", 2, "").unwrap();
        assert_eq!(std::fs::read_to_string(q.join(".answer-ab12-7")).unwrap(), "2");
        super::notified(&q, "ab12-8", 1, "Until then").unwrap();
        assert_eq!(std::fs::read_to_string(q.join(".answer-ab12-8")).unwrap(), "1\nUntil then");
        assert!(super::notified(&q, "../x-7", 1, "").is_err());
        std::os::unix::fs::symlink("/tmp/elsewhere", q.join(".aab-1")).unwrap();
        assert!(super::notified(&q, "ab-1", 1, "").is_err());
        std::os::unix::fs::symlink(&q, d.join(".link")).unwrap();
        assert!(super::notified(&d.join(".link"), "ab-2", 1, "").is_err());
        // 15 finished: the 5 oldest dropped, then three at a time
        let a = super::notifications(&d);
        assert_eq!(a, vec!["notify App\tTitle 5\tBody", "notify App\tTitle 6\tBody", "notify App\tTitle 7\tBody"]);
        let mut all = a;
        loop {
            let b = super::notifications(&d);
            if b.is_empty() { break; }
            all.extend(b);
        }
        assert_eq!(all.len(), 9);    // Title 5..13; the malformed one dropped
        assert!(d.join(".2000-1").exists());
        for (i, l) in ["https://example.com/a?b=c%20d", "mailto:a@example.com", "file:///etc/passwd", "http://", "http://a/b ü"].iter().enumerate() {
            std::fs::write(d.join(format!("{}-1", 3000 + i)), format!("link\n{l}\n")).unwrap();
        }
        let mut links = super::notifications(&d);
        links.extend(super::notifications(&d));
        assert_eq!(links, vec!["link https://example.com/a?b=c%20d", "link mailto:a@example.com", "link http://a/b%20%C3%BC"]);
        std::fs::remove_dir_all(&d).unwrap();
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Read;
    use std::os::unix::net::UnixListener;

    #[test]
    fn relays_both_ways() {
        let dir = std::env::temp_dir().join(format!("encored-lw-{}", std::process::id()));
        let _ = std::fs::create_dir_all(&dir);
        let sock = dir.join("ws.sock");
        let _ = std::fs::remove_file(&sock);
        let listener = UnixListener::bind(&sock).unwrap();
        let server = std::thread::spawn(move || {
            let (mut s, _) = listener.accept().unwrap();
            s.write_all(b"hello 1\ncursor 1 text\nnew 1 toplevel\ncursor 1 wait\ntitle 1 Untitled%201\ndragging files /a%20b /c\nclip H%C3%A9llo%0Aw%25rld\n").unwrap();
            let mut got = Vec::new();
            let mut buf = [0u8; 256];
            while !String::from_utf8_lossy(&got).contains("focus 1\n") {
                let n = s.read(&mut buf).unwrap();
                got.extend_from_slice(&buf[..n]);
            }
            String::from_utf8_lossy(&got).to_string()
        });
        let lw = LinuxWin { path: sock.clone(), asks: Default::default(), choices: Default::default(), trash: Default::default(), looked: Default::default(), menus: Default::default(), changes: Default::default(), inner: Arc::new(Mutex::new(Inner {
            events: VecDeque::new(), clip: String::new(), clip_serial: 0, drag: (0, Vec::new(), String::new()), style: None, next_style: None, picture: None, pict: None, incoming: None, writer: None, last_try: None })) };
        let mut events = Vec::new();
        for _ in 0..50 {
            events.extend(lw.poll(Vec::new));
            if events.len() >= 4 { break; }
            std::thread::sleep(Duration::from_millis(20));
        }
        assert_eq!(events, ["hello 1", "new 1 toplevel", "cursor 1 wait", "title 1 Untitled%201", "dragging 1", "clip 1"]);
        assert_eq!(lw.dragged(1), (vec!["/a b".into(), "/c".into()], String::new()));
        assert_eq!(lw.dragged(2), (vec![], String::new()));
        assert_eq!(lw.clip(), ("Héllo\nw%rld".to_string(), 1));
        assert!(lw.send(&["focus 1\nclose 1".into()]).is_err());
        lw.set_clip("Mac text\r50%").unwrap();
        assert!(lw.set_clip(&"x".repeat(CLIP_MAX + 1)).is_err());
        assert_eq!(lw.send(&["place 1 40 60".into(), "focus 1".into()]).unwrap(), 2);
        assert_eq!(server.join().unwrap(), "clip Mac%20text%0D50%25\nplace 1 40 60\nfocus 1\n");
        // the server hung up
        let mut tail = Vec::new();
        for _ in 0..50 {
            tail.extend(lw.poll(Vec::new));
            if tail.contains(&"down".to_string()) { break; }
            std::thread::sleep(Duration::from_millis(20));
        }
        assert!(tail.contains(&"down".to_string()));
    }

    #[test]
    fn clipboard_encoding_matches_encore_ws() {
        assert_eq!(encode("a b\tc%ü"), "a%20b%09c%25ü");
        assert_eq!(decode("a%20b%09c%25ü"), "a b\tc%ü");
        assert_eq!(decode("50%"), "50%");
        assert_eq!(decode("%zz%4"), "%zz%4");
        assert_eq!(decode(""), "");
    }

    #[test]
    fn lists_installed_apps() {
        let root = std::env::temp_dir().join(format!("encored-apps-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let (user, sys) = (root.join("user"), root.join("sys"));
        std::fs::create_dir_all(user.join("applications")).unwrap();
        std::fs::create_dir_all(sys.join("applications")).unwrap();
        let w = |d: &PathBuf, f: &str, t: &str| std::fs::write(d.join("applications").join(f), t).unwrap();
        w(&sys, "foot.desktop", "[Desktop Entry]\nType=Application\nName=Foot\nName[de]=Fuss\nExec=foot\n");
        w(&sys, "footclient.desktop", "[Desktop Entry]\nType=Application\nName=Foot Client\nNoDisplay=true\n");
        w(&sys, "htop.desktop", "[Desktop Entry]\nType=Application\nName=htop\nTerminal=true\n");
        w(&sys, "gimp.desktop", "[Desktop Entry]\nType=Application\nName=GIMP\n[Desktop Action new]\nName=New\n");
        w(&sys, "link.desktop", "[Desktop Entry]\nType=Link\nName=Web\n");
        // the user's copy of an ID hides the system's
        w(&user, "gimp.desktop", "[Desktop Entry]\nType=Application\nName=GIMP (mine)\n");
        assert_eq!(apps(&[user.clone(), sys.clone()]), ["foot\tFoot", "gimp\tGIMP (mine)"]);

        // windows find their app by ID, StartupWMClass, last part or program
        w(&sys, "firefox-esr.desktop", "[Desktop Entry]\nType=Application\nName=Firefox\nStartupWMClass=Navigator\nExec=/usr/lib/firefox-esr/firefox-esr %u\n");
        w(&sys, "org.gnome.TextEditor.desktop", "[Desktop Entry]\nType=Application\nName=Text Editor\nExec=/usr/bin/flatpak run --branch=stable --command=gnome-text-editor org.gnome.TextEditor\n");
        w(&sys, "debian-xterm.desktop", "[Desktop Entry]\nType=Application\nName=XTerm\nExec=env LANG=C /usr/bin/xterm\n");
        let dirs = [user, sys];
        let app = |a: &str| with_desktop_id(format!("app 7 {}", encode(a)), &dirs).0;
        assert_eq!(app("navigator"), "app 7 firefox-esr");
        assert_eq!(app("TextEditor"), "app 7 org.gnome.TextEditor");
        assert_eq!(app("gnome-text-editor"), "app 7 org.gnome.TextEditor");
        assert_eq!(app("XTerm"), "app 7 debian-xterm");
        assert_eq!(app("GIMP"), "app 7 gimp");
        assert_eq!(app("flatpak"), "app 7 flatpak", "a wrapper is not an app");
        assert_eq!(app("My App"), "app 7 My%20App", "unknown names pass unchanged");
        let of = |l: &str| with_desktop_id(l.into(), &dirs);
        assert_eq!(of("app 7 python3 foot"), ("app 7 foot".into(), "foot".into()), "the session's app, for want of a name");
        assert_eq!(of("app 7 GIMP foot"), ("app 7 gimp".into(), "foot".into()), "an app of its own in another's session");
        assert_eq!(of("app 7 python3 gone"), ("app 7 python3".into(), "gone".into()));
        assert_eq!(with_desktop_id("title 7 GIMP".into(), &dirs).0, "title 7 GIMP");
    }

    #[test]
    fn no_server_is_down() {
        let lw = LinuxWin { path: PathBuf::from("/nonexistent/ws.sock"), asks: Default::default(), choices: Default::default(), trash: Default::default(), looked: Default::default(), menus: Default::default(), changes: Default::default(), inner: Arc::new(Mutex::new(Inner {
            events: VecDeque::new(), clip: String::new(), clip_serial: 0, drag: (0, Vec::new(), String::new()), style: None, next_style: None, picture: None, pict: None, incoming: None, writer: None, last_try: None })) };
        assert_eq!(lw.poll(Vec::new), ["down"]);
        assert_eq!(lw.send(&["focus 0".into()]).unwrap_err().0, "down");
    }
}
