// SPDX-License-Identifier: GPL-2.0-or-later
//! Linux apps' own menus in the Mac menu bar (docs/design/linux-app-menus.md).
//!
//! An agent in each app's session (appmenu.py in the image's
//! usr/lib/encoreos/linux) connects here, says "app ID" and then, each time
//! they change, "menu SERIAL COUNT" with COUNT lines of menus. It is told
//! "look", "choose SERIAL NUMBER", and with "front BUS PATH [WINDOW]" which window's
//! menus are wanted: the window server knows where each window has them
//! ("menubar" in encore-ws). Linux Windows hears "menus ID" in
//! linux.poll, fetches the lines with linux.menus and chooses with
//! linux.menu_choose.

use std::collections::BTreeMap;
use std::io::{BufRead, BufReader, Read, Write};
use std::os::unix::net::{UnixListener, UnixStream};
use std::path::PathBuf;
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};

use crate::linuxroot::{linux_user, peer_uid};

/// Of menus with all their items; the agent keeps to less.
const LINES_MAX: usize = 4000;
const LINE_MAX: usize = 512;
/// Lines in one answer over the Bridge.
pub const AT_ONCE: usize = 60;
const APPS_MAX: usize = 64;

struct App {
    /// which connection's: an app started again must not lose its new menus
    /// when the old connection ends
    from: u64,
    serial: u64,
    lines: Vec<String>,
    agent: Option<UnixStream>,
    told: bool,
}

/// The windows that said where their menus are, and the one in front.
#[derive(Default)]
struct Windows {
    /// window number: the app's ID, and "BUS PATH" or "BUS PATH WINDOW"
    known: BTreeMap<u64, (String, String)>,
    front: u64,
    /// an app (by its windows) to the session it runs in, where that is
    /// another's: started from the Terminal, or by another app
    guests: BTreeMap<String, String>,
}

#[derive(Clone, Default)]
pub struct Menus {
    windows: Arc<Mutex<Windows>>,
    inner: Arc<Mutex<(u64, BTreeMap<String, App>)>>,
}

impl Menus {
    fn lock(&self) -> MutexGuard<'_, (u64, BTreeMap<String, App>)> {
        self.inner.lock().unwrap_or_else(PoisonError::into_inner)
    }

    fn windows(&self) -> MutexGuard<'_, Windows> {
        self.windows.lock().unwrap_or_else(PoisonError::into_inner)
    }

    /// An event of the window server; true if it is for us alone.
    pub fn window_event(&self, line: &str) -> bool {
        let mut f = line.splitn(3, ' ');
        let (what, Some(Ok(id)), rest) = (f.next().unwrap_or(""), f.next().map(str::parse::<u64>), f.next().unwrap_or("")) else { return false };
        match what {
            "menubar" => {
                let place = rest.split(' ').map(crate::linuxwin::decode).collect::<Vec<_>>().join(" ");
                // it becomes a line for the agent
                let plain = place.len() < 660 && !place.contains(|c: char| c.is_control());
                if plain && matches!(place.split(' ').count(), 2 | 3) {
                    self.windows().known.entry(id).or_default().1 = place;
                    self.front(id, true);
                }
                true
            }
            "gone" => {
                self.windows().known.remove(&id);
                false
            }
            _ => false,
        }
    }

    /// The app a window belongs to, by its desktop ID, and the session's.
    pub fn window_app(&self, id: u64, app: &str, session: &str) {
        {
            let mut w = self.windows();
            if session.is_empty() || session == app {
                w.guests.remove(app);
            } else if w.guests.len() < APPS_MAX || w.guests.contains_key(app) {
                w.guests.insert(app.into(), session.into());
            }
            w.known.entry(id).or_default().0 = if session.is_empty() { app.into() } else { session.into() };
        }
        self.front(id, true);
    }

    /// Whose session's menus an app's are.
    fn host(&self, app: &str) -> String {
        self.windows().guests.get(app).cloned().unwrap_or_else(|| app.into())
    }

    /// This window came to the front (`again`: if it is there, tell of it).
    pub fn front(&self, id: u64, again: bool) {
        let (app, place) = {
            let mut w = self.windows();
            if again && w.front != id {
                return;
            }
            w.front = id;
            match w.known.get(&id) {
                Some((a, p)) if !a.is_empty() && !p.is_empty() => (a.clone(), p.clone()),
                _ => return,
            }
        };
        if let Some(s) = self.lock().1.get_mut(&app).and_then(|a| a.agent.as_mut()) {
            let _ = s.write_all(format!("front {place}\n").as_bytes());
        }
    }

    /// "menus ID" for each app whose menus Mac OS has not.
    pub fn events(&self) -> Vec<String> {
        let guests = self.windows().guests.clone();
        self.lock().1.iter_mut().filter_map(|(id, a)| (!std::mem::replace(&mut a.told, true)).then_some(id))
            .flat_map(|id| std::iter::once(id).chain(guests.iter().filter(move |(_, s)| **s == *id).map(|(g, _)| g)))
            .map(|id| format!("menus {id}")).collect()
    }

    /// Mac OS starts afresh.
    pub fn tell_again(&self) {
        self.lock().1.values_mut().for_each(|a| a.told = false);
    }

    /// The serial number, how many lines there are, and those from `from`.
    /// Asking from the start has the agent look again.
    pub fn lines(&self, app: &str, from: usize) -> (u64, usize, Vec<String>) {
        let app = &self.host(app);
        let mut g = self.lock();
        let Some(a) = g.1.get_mut(app) else { return (0, 0, vec![]) };
        if from == 0 {
            if let Some(s) = a.agent.as_mut() {
                let _ = s.write_all(b"look\n");
            }
        }
        (a.serial, a.lines.len(), a.lines.iter().skip(from).take(AT_ONCE).cloned().collect())
    }

    /// False when the app or its menus are gone.
    pub fn choose(&self, app: &str, serial: u64, number: u64) -> bool {
        let app = self.host(app);
        self.lock().1.get_mut(&app).and_then(|a| a.agent.as_mut())
            .is_some_and(|s| s.write_all(format!("choose {serial} {number}\n").as_bytes()).is_ok())
    }

    fn put(&self, from: u64, app: &str, serial: u64, lines: Vec<String>, agent: Option<UnixStream>) {
        let mut g = self.lock();
        // a session that is ending must not speak for the one after it
        if g.1.get(app).is_some_and(|a| a.agent.is_some() && a.from > from) {
            return;
        }
        if g.1.len() < APPS_MAX || g.1.contains_key(app) {
            g.1.insert(app.into(), App { from, serial, lines, agent, told: false });
        }
    }

    /// The connection ended: no menus, and Mac OS is told.
    fn gone(&self, from: u64, app: &str) {
        let mut g = self.lock();
        if let Some(a) = g.1.get_mut(app).filter(|a| a.from == from) {
            (a.lines, a.agent, a.told) = (vec![], None, false);
        }
    }
}

/// An app's ID as linux-run has it: one word, and the name of a file.
fn app_id(s: &str) -> Option<&str> {
    (!s.is_empty() && s.len() <= 200 && !s.starts_with('.') && s.bytes().all(|c| c.is_ascii_alphanumeric() || b"._-".contains(&c))).then_some(s)
}

/// KIND DEPTH FLAGS KEY NUMBER LABEL, as the agent makes them.
fn sound(l: &str) -> bool {
    let f: Vec<&str> = l.split('\t').collect();
    f.len() == 6 && matches!(f[0], "menu" | "item" | "line") && f[1].parse::<u8>().is_ok_and(|d| d < 10)
        && (f[0] != "item" || f[4].parse::<u32>().is_ok())
}

fn serve(s: UnixStream, menus: &Menus) -> Option<()> {
    let from = {
        let mut g = menus.lock();
        g.0 += 1;
        g.0
    };
    let mut r = BufReader::new(s.try_clone().ok()?);
    let mut line = || {
        let mut b = String::new();
        let n = r.by_ref().take(LINE_MAX as u64).read_line(&mut b).ok()?;
        (n > 0 && b.ends_with('\n')).then(|| b.trim_end_matches('\n').to_string())
    };
    let first = line()?;
    let app = app_id(first.strip_prefix("app ")?)?;
    let mut read = || {
        let head = line()?;
        let (serial, count) = head.strip_prefix("menu ")?.split_once(' ')?;
        let count = count.parse::<usize>().ok().filter(|n| *n <= LINES_MAX)?;
        let lines: Vec<String> = (0..count).map(|_| line().filter(|l| sound(l))).collect::<Option<_>>()?;
        Some((serial.parse().ok()?, lines))
    };
    let mut told = false;
    while let Some((serial, lines)) = read() {
        menus.put(from, app, serial, lines, s.try_clone().ok());
        if !told {
            told = true;
            let id = menus.windows().front;
            menus.front(id, true);
        }
    }
    menus.gone(from, app);
    Some(())
}

/// Listens where linux-run shares it with the apps. Only the linux user may
/// connect.
pub fn start(menus: Menus) {
    let dir = std::env::var_os("ENCORED_LINUX_ROOT").map(PathBuf::from).unwrap_or_else(|| "/run/encoreos-linux-root".into());
    let Some((uid, gid)) = linux_user() else { return };
    let path = dir.join("menus");
    let _ = std::fs::create_dir_all(&dir);
    let _ = std::fs::remove_file(&path);
    let listener = match UnixListener::bind(&path) {
        Ok(l) => l,
        Err(e) => return eprintln!("encored: no menus of Linux apps: {}: {e}", path.display()),
    };
    let _ = std::os::unix::fs::chown(&path, Some(uid), Some(gid));
    let _ = std::fs::set_permissions(&path, std::os::unix::fs::PermissionsExt::from_mode(0o600));
    std::thread::spawn(move || {
        for s in listener.incoming().flatten() {
            if peer_uid(&s) == Some(uid) {
                // a menu item chosen must not wait for an app that hangs
                let _ = s.set_write_timeout(Some(std::time::Duration::from_millis(200)));
                let menus = menus.clone();
                std::thread::spawn(move || serve(s, &menus));
            }
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    fn wait(m: &Menus, want: &[&str]) {
        for _ in 0..200 {
            let e = m.events();
            if !e.is_empty() {
                assert_eq!(e, want);
                return;
            }
            std::thread::sleep(std::time::Duration::from_millis(5));
        }
        panic!("no {want:?}");
    }

    #[test]
    fn menus_come_and_choices_go() {
        let m = Menus::default();
        let (ours, mut agent) = UnixStream::pair().unwrap();
        let t = { let m = m.clone(); std::thread::spawn(move || serve(ours, &m)) };
        agent.write_all(b"app geany\nmenu 1 3\nmenu\t0\t\t\t\tFile\nitem\t1\td\tc:s\t0\tSave\nline\t1\t\t\t\t\n").unwrap();
        wait(&m, &["menus geany"]);
        assert!(m.events().is_empty());
        let (serial, n, l) = m.lines("geany", 0);
        assert_eq!((serial, n, l[1].as_str()), (1, 3, "item\t1\td\tc:s\t0\tSave"));
        assert_eq!(m.lines("geany", 2).2.len(), 1);
        assert_eq!(m.lines("other", 0), (0, 0, vec![]));
        assert!(m.choose("geany", 1, 0) && !m.choose("other", 1, 0));
        let mut r = BufReader::new(agent.try_clone().unwrap());
        let mut got = String::new();
        r.read_line(&mut got).unwrap();
        r.read_line(&mut got).unwrap();
        assert_eq!(got, "look\nchoose 1 0\n");
        m.tell_again();
        assert_eq!(m.events(), ["menus geany"]);
        // which window: said before it is in front, and while it is
        assert!(m.window_event("menubar 7 :1.4 /org/a%2Db") && !m.window_event("title 7 x") && !m.window_event("gone 9"));
        m.window_app(7, "geany", "");
        m.front(8, false);
        m.front(7, false);
        assert!(m.window_event("menubar 7 :1.4 /org/c") && m.window_event("menubar 7 bad%0Aline /x"));
        m.front(3, false);
        m.window_event("gone 7");
        m.front(7, false);
        assert!(m.choose("geany", 1, 5));
        got.clear();
        for _ in 0..3 {
            r.read_line(&mut got).unwrap();
        }
        assert_eq!(got, "front :1.4 /org/a-b\nfront :1.4 /org/c\nchoose 1 5\n");
        // started from the Terminal: its menus are in that session's
        m.window_event("menubar 21 :1.9 /org/g");
        m.window_app(21, "mousepad", "encoreos-terminal");
        m.put(99, "encoreos-terminal", 4, vec!["menu\t0\t\t\t\tFile".into()], None);
        assert_eq!(m.events(), ["menus encoreos-terminal", "menus mousepad"]);
        assert_eq!((m.lines("mousepad", 0).0, m.lines("mousepad", 0).1), (4, 1));
        m.window_app(22, "mousepad", "mousepad");         // and from the Finder
        assert_eq!(m.lines("mousepad", 0).0, 0);
        // the same app again, and then the first one ends
        let (ours2, mut agent2) = UnixStream::pair().unwrap();
        let t2 = { let m = m.clone(); std::thread::spawn(move || serve(ours2, &m)) };
        agent2.write_all(b"app geany\nmenu 1 1\nmenu\t0\t\t\t\tEdit\n").unwrap();
        wait(&m, &["menus geany"]);
        drop((agent, r));
        t.join().unwrap();
        assert!(m.events().is_empty());
        assert_eq!(m.lines("geany", 0).1, 1);
        // nonsense ends it, and the menus are gone
        agent2.write_all(b"menu 2 1\nitem\t1\t\t\tx\tBad\n").unwrap();
        t2.join().unwrap();
        wait(&m, &["menus geany"]);
        assert_eq!(m.lines("geany", 0).1, 0);
        assert!(!m.choose("geany", 1, 0));
    }

    #[test]
    fn only_an_app_id() {
        assert_eq!(app_id("org.gnome.Evince"), Some("org.gnome.Evince"));
        for bad in ["", ".x", "a b", "a/b", "ä"] {
            assert_eq!(app_id(bad), None);
        }
    }
}
