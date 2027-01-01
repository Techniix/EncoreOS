// SPDX-License-Identifier: GPL-2.0-or-later
//! Open and Save in Linux apps, with Mac OS's own dialogs.
//!
//! An app asks the file-chooser portal; EncoreOS's backend for it
//! (usr/lib/encoreos/linux/filechooser.py, in the app's session) passes the
//! question to this socket. Linux Windows hears of it in linux.poll
//! ("choose ID"), fetches it (linux.choice), shows Navigation Services and
//! gives the answer (linux.chosen). Files go by the names Mac OS has for
//! them, on the volumes the PC serves (documents.rs); the app gets the paths
//! it sees them under.
//!
//! On the socket, from the client: lines "NAME VALUE", ended by an empty one,
//! values percent-encoded: kind (open, save, folder, folder-for: a folder to
//! save several files in), app, title, button, name (to save as), folder
//! (where to start), multiple (1), filter (a kind of documents the app offers:
//! its name and, after tabs, its file name extensions; none: every file),
//! first (the number of the one to begin with), choice (a question of the
//! app's own in the dialog: its text, the number of its answer now and the
//! answers, with tabs; without answers a check box, 0 or 1). Back: "file PATH"
//! lines, "filter NUMBER", "choice NUMBER" for each question and "done", or
//! "cancelled", or "failed TEXT". A client that hangs up asks no more.

use std::io::{BufRead, BufReader, Read, Write};
use std::os::unix::net::{UnixListener, UnixStream};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, mpsc};
use std::time::Duration;

use crate::linuxroot::{hung_up, linux_user, peer_uid};
use crate::linuxwin::{decode, encode};
use crate::pcdisks::{MOUNT_ROOT, Volume};

const REQUEST_MAX: u64 = 512 * 1024;
/// Of kinds of documents (LibreOffice has over 100), and of questions.
const FILTERS_MAX: usize = 200;
const CHOICES_MAX: usize = 8;
/// More at once are turned down: nobody answers that many dialogs.
const WAITING_MAX: usize = 8;

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Question {
    pub kind: String,
    pub app: String,
    pub title: String,
    pub button: String,
    pub name: String,
    pub folder: String,
    pub multiple: bool,
    pub filters: Vec<Filter>,
    pub first: usize,
    /// "TEXT TAB NUMBER TAB ANSWER..."
    pub choices: Vec<String>,
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Filter {
    pub name: String,
    /// none: every file
    pub types: Vec<String>,
}

/// What the person chose: paths as the app sees them, which filter was on,
/// and the answers to the app's questions.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Answer {
    pub files: Vec<String>,
    pub filter: Option<u64>,
    pub choices: Vec<u64>,
}

struct Waiting {
    id: u64,
    q: Question,
    shown: bool,
    answer: mpsc::Sender<Option<Answer>>,
}

#[derive(Default)]
struct Inner {
    last: u64,
    waiting: Vec<Waiting>,
}

/// The questions waiting for Mac OS.
#[derive(Clone, Default)]
pub struct Choices {
    inner: Arc<Mutex<Inner>>,
}

impl Choices {
    /// "choose ID" for each question Mac OS has not heard of.
    pub fn events(&self) -> Vec<String> {
        self.inner.lock().unwrap().waiting.iter_mut()
            .filter_map(|w| (!std::mem::replace(&mut w.shown, true)).then(|| format!("choose {}", w.id))).collect()
    }

    /// Mac OS starts afresh: what it was told is to be told again.
    pub fn tell_again(&self) {
        self.inner.lock().unwrap().waiting.iter_mut().for_each(|w| w.shown = false);
    }

    pub fn question(&self, id: u64) -> Option<Question> {
        self.inner.lock().unwrap().waiting.iter().find(|w| w.id == id).map(|w| w.q.clone())
    }

    /// The person's answer, None: Cancel. False: nobody waits for it.
    pub fn answer(&self, id: u64, answer: Option<Answer>) -> bool {
        let mut g = self.inner.lock().unwrap();
        let Some(at) = g.waiting.iter().position(|w| w.id == id) else { return false };
        g.waiting.remove(at).answer.send(answer).is_ok()
    }

    fn ask(&self, q: Question) -> Option<(u64, mpsc::Receiver<Option<Answer>>)> {
        let mut g = self.inner.lock().unwrap();
        if g.waiting.len() >= WAITING_MAX {
            return None;
        }
        g.last += 1;
        let (id, (tx, rx)) = (g.last, mpsc::channel());
        g.waiting.push(Waiting { id, q, shown: false, answer: tx });
        Some((id, rx))
    }
}

/// join(), without the slash it adds for an empty rest.
fn under(top: &Path, rest: &Path) -> PathBuf {
    top.components().chain(rest.components()).collect()
}

/// A folder as the app sees it (its home, the PC's disks under /media), on
/// the PC; and back.
pub fn outside(home: &Path, inside: &str) -> Option<PathBuf> {
    let p = Path::new(inside);
    if p.components().any(|c| c == std::path::Component::ParentDir) {
        return None;
    }
    p.strip_prefix("/home/linux").map(|r| under(home, r))
        .or_else(|_| p.strip_prefix("/media").map(|r| under(Path::new(MOUNT_ROOT), r))).ok()
}

pub fn inside(home: &Path, outside: &Path) -> Option<String> {
    let p = outside.strip_prefix(home).map(|r| under(Path::new("/home/linux"), r))
        .or_else(|_| outside.strip_prefix(MOUNT_ROOT).map(|r| under(Path::new("/media"), r))).ok()?;
    Some(p.to_str()?.to_string())
}

/// Where the dialog starts, in Mac OS's words: the folder the app named if
/// Mac OS has it, else Documents in the Linux user's home, else that home.
pub fn start_folder(vols: &[Volume], home: &Path, q: &Question) -> String {
    let named = outside(home, &q.folder).filter(|p| p.is_dir());
    let places = [named, Some(home.join("Documents")), Some(home.to_path_buf())];
    places.into_iter().flatten().filter(|p| p.is_dir()).find_map(|p| crate::documents::mac_path(vols, &p)).unwrap_or_default()
}

/// What the person chose, as the app sees it. A file to save need not be
/// there; its folder must. `name` is what the app suggested: Mac OS cannot
/// show more than 31 characters, and a name left as it was shown is the whole.
pub fn result(vols: &[Volume], home: &Path, q: &Question, mac: &str, shown: &str) -> Result<String, &'static str> {
    let on_pc = if q.kind == "save" {
        let (folder, name) = mac.rsplit_once(':').ok_or("bad-args")?;
        if name.is_empty() || name == "." || name == ".." || name.contains('\0') {
            return Err("bad-args");
        }
        match crate::documents::find(vols, mac) {
            Ok(there) => there,         // it is replaced
            Err("not-found") => {
                let folder = crate::documents::find_folder(vols, folder)?;
                let whole = if !shown.is_empty() && name == shown { q.name.as_str() } else { name };
                folder.join(if name == shown && !shown.is_empty() { whole.replace('/', "_") } else { whole.replace('/', ":") })
            }
            Err(e) => return Err(e),
        }
    } else if q.kind == "open" {
        crate::documents::find(vols, mac)?
    } else {
        crate::documents::find_folder(vols, mac.trim_end_matches(':'))?
    };
    inside(home, &on_pc).ok_or("not-on-pc")
}

/// The question a client sent.
fn read(s: &UnixStream) -> Option<Question> {
    let mut q = Question::default();
    for l in BufReader::new(s.take(REQUEST_MAX)).lines() {
        let l = l.ok()?;
        if l.is_empty() {
            return matches!(q.kind.as_str(), "open" | "save" | "folder" | "folder-for").then_some(q);
        }
        let (name, value) = l.split_once(' ').unwrap_or((&l, ""));
        let value = decode(value);
        match name {
            "kind" => q.kind = value,
            "app" => q.app = value,
            "title" => q.title = value,
            "button" => q.button = value,
            "name" => q.name = value,
            "folder" => q.folder = value,
            "multiple" => q.multiple = value == "1",
            "filter" if q.filters.len() < FILTERS_MAX => {
                let mut f = value.split('\t');
                q.filters.push(Filter { name: f.next().unwrap_or("").into(), types: f.map(str::to_lowercase).collect() });
            }
            "first" => q.first = value.parse().unwrap_or(0),
            "choice" if q.choices.len() < CHOICES_MAX => q.choices.push(value),
            _ => {}
        }
    }
    None
}

fn serve(mut s: UnixStream, choices: &Choices) -> std::io::Result<()> {
    s.set_read_timeout(Some(Duration::from_secs(5)))?;
    let Some(q) = read(&s) else { return s.write_all(b"failed bad question\n") };
    let Some((id, answer)) = choices.ask(q) else { return s.write_all(b"failed too many questions\n") };
    loop {
        match answer.recv_timeout(Duration::from_millis(300)) {
            Ok(None) => return s.write_all(b"cancelled\n"),
            Ok(Some(a)) => {
                let lines: String = a.files.iter().map(|f| format!("file {}\n", encode(f)))
                    .chain(a.filter.iter().map(|n| format!("filter {n}\n")))
                    .chain(a.choices.iter().map(|n| format!("choice {n}\n"))).collect();
                return s.write_all(format!("{lines}done\n").as_bytes());
            }
            Err(mpsc::RecvTimeoutError::Timeout) if hung_up(&s) => {
                choices.answer(id, None);               // the app is gone, or asks no more
                return Ok(());
            }
            Err(mpsc::RecvTimeoutError::Timeout) => {}
            Err(_) => return s.write_all(b"cancelled\n"),
        }
    }
}

/// Listens where linux-run shares it with the apps. Only the linux user may
/// connect.
pub fn start(choices: Choices) {
    let dir = std::env::var_os("ENCORED_LINUX_ROOT").map(PathBuf::from).unwrap_or_else(|| "/run/encoreos-linux-root".into());
    let Some((uid, gid)) = linux_user() else { return };
    let path = dir.join("files");
    let _ = std::fs::create_dir_all(&dir);
    let _ = std::fs::remove_file(&path);
    let listener = match UnixListener::bind(&path) {
        Ok(l) => l,
        Err(e) => return eprintln!("encored: no Mac file dialogs for Linux apps: {}: {e}", path.display()),
    };
    let _ = std::os::unix::fs::chown(&path, Some(uid), Some(gid));
    let _ = std::fs::set_permissions(&path, std::os::unix::fs::PermissionsExt::from_mode(0o600));
    std::thread::spawn(move || {
        for s in listener.incoming().flatten() {
            if peer_uid(&s) != Some(uid) {
                continue;
            }
            let choices = choices.clone();
            std::thread::spawn(move || {
                if let Err(e) = serve(s, &choices) {
                    eprintln!("encored: a file dialog for a Linux app: {e}");
                }
            });
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    fn home(n: &str) -> (PathBuf, Vec<Volume>) {
        let d = std::env::temp_dir().join(format!("encored-choose-{n}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(d.join("Documents/Letters")).unwrap();
        std::fs::write(d.join("Documents/a.txt"), "a").unwrap();
        let v = Volume { name: "Linux Home".into(), dev: String::new(), fs: "ext4".into(), mountpoint: d.clone(), readonly: false, removable: false };
        (d, vec![v])
    }

    #[test]
    fn a_question_and_its_answer() {
        let c = Choices::default();
        let (mut app, here) = UnixStream::pair().unwrap();
        let c2 = c.clone();
        let t = std::thread::spawn(move || serve(here, &c2).unwrap());
        app.write_all(b"kind open\napp org.test.App\ntitle Open%20a%20File\nmultiple 1\nfilter Text%09TXT%09md\nfilter All\nfirst 1\nchoice Lock%090\nnew thing\n\n").unwrap();
        let mut e = vec![];
        while e.is_empty() {
            e = c.events();
        }
        assert_eq!(e, ["choose 1"]);
        assert!(c.events().is_empty());
        c.tell_again();
        assert_eq!(c.events(), ["choose 1"]);
        let q = c.question(1).unwrap();
        assert_eq!((q.title.as_str(), q.multiple, q.first, &q.choices[..]), ("Open a File", true, 1, &["Lock\t0".to_string()][..]));
        assert_eq!(q.filters, [Filter { name: "Text".into(), types: vec!["txt".into(), "md".into()] }, Filter { name: "All".into(), types: vec![] }]);
        assert!(c.answer(1, Some(Answer { files: vec!["/home/linux/a b".into()], filter: Some(0), choices: vec![1] })));
        assert!(!c.answer(1, None));
        let mut got = String::new();
        app.read_to_string(&mut got).unwrap();
        assert_eq!(got, "file /home/linux/a%20b\nfilter 0\nchoice 1\ndone\n");
        t.join().unwrap();
    }

    #[test]
    fn who_hangs_up_asks_no_more() {
        let c = Choices::default();
        let (mut app, here) = UnixStream::pair().unwrap();
        let c2 = c.clone();
        let t = std::thread::spawn(move || serve(here, &c2));
        app.write_all(b"kind save\n\n").unwrap();
        while c.question(1).is_none() {}
        drop(app);
        let _ = t.join().unwrap();
        assert!(c.question(1).is_none());
        for bad in ["kind burn\n\n", "\n", "app x\n\n"] {
            let (mut app, here) = UnixStream::pair().unwrap();
            app.write_all(bad.as_bytes()).unwrap();
            serve(here, &c).unwrap();
            let mut got = String::new();
            app.read_to_string(&mut got).unwrap();
            assert!(got.starts_with("failed"), "{bad}");
        }
    }

    #[test]
    fn names_go_both_ways() {
        let (d, v) = home("names");
        let q = |kind: &str, folder: &str, name: &str| Question { kind: kind.into(), folder: folder.into(), name: name.into(), ..Default::default() };
        assert_eq!(start_folder(&v, &d, &q("open", "/home/linux/Documents/Letters", "")), "Linux Home:Documents:Letters");
        for other in ["/etc", "", "/home/linux/gone", "/home/linux/../../etc"] {
            assert_eq!(start_folder(&v, &d, &q("open", other, "")), "Linux Home:Documents", "{other}");
        }
        let r = |q: &Question, mac: &str, shown: &str| result(&v, &d, q, mac, shown);
        let open = q("open", "", "");
        assert_eq!(r(&open, "Linux Home:Documents:a.txt", "").as_deref(), Ok("/home/linux/Documents/a.txt"));
        assert_eq!(r(&open, "Linux Home:Documents:b.txt", ""), Err("not-found"));
        assert_eq!(r(&open, "Macintosh HD:b.txt", ""), Err("not-on-pc"));
        let save = q("save", "", "A name that is too long for Mac OS.txt");
        assert_eq!(r(&save, "Linux Home:new.txt", "x").as_deref(), Ok("/home/linux/new.txt"));
        assert_eq!(r(&save, "Linux Home:1/2.txt", "x").as_deref(), Ok("/home/linux/1:2.txt"));
        assert_eq!(r(&save, "Linux Home:Documents:A name that is too.txt", "A name that is too.txt").as_deref(),
                   Ok("/home/linux/Documents/A name that is too long for Mac OS.txt"));
        assert_eq!(r(&save, "Linux Home:Documents:A.txt", "").as_deref(), Ok("/home/linux/Documents/a.txt"));    // replaced
        assert_eq!(r(&save, "Linux Home:gone:a.txt", ""), Err("not-found"));
        assert_eq!(r(&save, "Macintosh HD:a.txt", ""), Err("not-on-pc"));
        for bad in ["Linux Home:..", "Linux Home:", "x", "Linux Home:..:a"] {
            assert!(r(&save, bad, "").is_err(), "{bad}");
        }
        assert_eq!(r(&q("folder", "", ""), "Linux Home:Documents:", "").as_deref(), Ok("/home/linux/Documents"));
        assert_eq!(r(&q("folder", "", ""), "Linux Home:", "").as_deref(), Ok("/home/linux"));
        assert_eq!(inside(&d, Path::new("/run/encoreos-pc/sdb1/x")).as_deref(), Some("/media/sdb1/x"));
        assert_eq!(inside(&d, Path::new("/etc/passwd")), None);
        std::fs::remove_dir_all(d).unwrap();
    }
}
