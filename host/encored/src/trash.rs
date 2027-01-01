// SPDX-License-Identifier: GPL-2.0-or-later
//! One Trash: what Linux applications throw away goes into Mac OS's, and
//! what is in Mac OS's Trash survives a restart.
//!
//! Linux applications (GIO, KIO, the trash portal) move a file to the Linux
//! trash, ~/.local/share/Trash for Linux Home and .Trash-UID at the top of
//! another disk, and note where it was (freedesktop.org Trash
//! specification). From there encored puts it back where it was and has the
//! Finder throw it away ("trash PATH" in linux.poll). So it is in the Trash
//! on the desktop, with all the Finder does for it: Put Away brings it back,
//! Empty Trash deletes it. What Mac OS cannot have (files it does not show,
//! a folder that is gone, another file in the old place) stays in the Linux
//! trash, and so does what the Finder did not take within a while.
//!
//! The PC's disks and Linux Home are file servers to Mac OS, and the Finder
//! deletes what is in the Trash from a file server when Mac OS restarts or
//! shuts down. Linux Windows is told of that before and names those files
//! (disks.keep_trash); they go to the Linux trash, and from there back to
//! the Finder's after the start. What a crash or a reset left in the Trash
//! is kept the same way before Mac OS connects again, as the Finder empties
//! the folder it takes then.
//!
//! The folders belong to Linux programs, which may put links there; encored
//! is root. Every move is made between folders opened below the disk's top
//! without following a link, and never replaces a file.

use std::collections::{BTreeMap, BTreeSet};
use std::ffi::{CStr, CString};
use std::io::Write;
use std::os::fd::{AsRawFd, FromRawFd, OwnedFd};
use std::os::unix::ffi::OsStrExt;
use std::path::{Component, Path, PathBuf};
use std::time::{Duration, Instant, SystemTime};

use crate::pcdisks::Volume;

/// As long as this the Finder has to take a file.
const WAIT: Duration = Duration::from_secs(20);
/// Not taken, perhaps because Linux Home was not on the desktop yet: tried
/// so often, after this time.
const TRIES: u32 = 3;
const AGAIN: Duration = Duration::from_secs(120);
/// Files handed over at a time (linux-windows.c, kTrash).
const AT_ONCE: usize = 8;
/// How often disks other than Linux Home are looked at.
const DISKS: Duration = Duration::from_secs(20);
/// After files were kept for a restart, nothing is handed to a Finder that
/// is about to end.
const PAUSE: Duration = Duration::from_secs(60);
/// What Mac OS calls the Trash on a file server.
const NETWORK_TRASH: &str = "Network Trash Folder";

/// A disk with a Linux trash.
#[derive(Clone, Debug, PartialEq, Eq, PartialOrd, Ord)]
struct Place {
    top: PathBuf,
    /// below top
    trash: PathBuf,
    home: bool,
}

impl Place {
    fn home(top: &Path) -> Place {
        Place { top: top.into(), trash: ".local/share/Trash".into(), home: true }
    }

    fn of(v: &Volume, uid: u32) -> Option<Place> {
        match v.kind() {
            _ if v.readonly => None,
            'h' if v.name.starts_with("Linux Home") => Some(Place::home(&v.mountpoint)),
            'p' | 'u' => Some(Place { top: v.mountpoint.clone(), trash: format!(".Trash-{uid}").into(), home: false }),
            _ => None,
        }
    }

    fn files(&self) -> PathBuf {
        self.trash.join("files")
    }

    fn info(&self) -> PathBuf {
        self.trash.join("info")
    }

    fn note(&self, name: &str) -> PathBuf {
        self.top.join(self.info()).join(format!("{name}.trashinfo"))
    }

    /// Where a file was, below top, from its .trashinfo. None for another
    /// place and for what the Finder does not show.
    fn was_at(&self, text: &str) -> Option<PathBuf> {
        let p = crate::linuxwin::decode(text.lines().find_map(|l| l.strip_prefix("Path="))?.trim());
        let rel = if self.home { Path::new(&p).strip_prefix("/home/linux").ok()? } else { Path::new(&p) };
        let seen = |c: Component| matches!(c, Component::Normal(n) if !n.as_bytes().starts_with(b"."));
        (rel.components().count() > 0 && rel.components().all(seen)).then(|| rel.to_path_buf())
    }

    fn key(&self, name: &str) -> Key {
        (self.top.clone(), name.into(), self.note(name).symlink_metadata().and_then(|m| m.modified()).ok())
    }

    fn forget(&self, name: &str) {
        let (Some(d), Ok(n)) = (open_below(&self.top, &self.info()), CString::new(format!("{name}.trashinfo"))) else { return };
        // SAFETY: the name ends in NUL, the descriptor is open
        unsafe { libc::unlinkat(d.as_raw_fd(), n.as_ptr(), 0) };
    }
}

/// A note, by its disk, name and date: another file may come under the name.
type Key = (PathBuf, String, Option<SystemTime>);

#[derive(Default)]
pub struct Trash {
    /// back in their places for the Finder: which disk, where, the name in
    /// the Linux trash, since when
    waiting: Vec<(Place, PathBuf, String, Instant)>,
    /// in the Linux trash: how often the Finder did not take it, and when
    left: BTreeMap<Key, (u32, Instant)>,
    /// the other disks, and when they were asked for
    disks: Option<(Vec<Place>, Instant)>,
    paused: Option<Instant>,
}

/// A folder below another, no links followed.
fn open_below(top: &Path, rest: &Path) -> Option<OwnedFd> {
    let top = std::fs::File::open(top).ok()?;
    let rest = if rest.as_os_str().is_empty() { Path::new(".") } else { rest };
    let c = CString::new(rest.as_os_str().as_bytes()).ok()?;
    // SAFETY: open_how is plain numbers, valid as zeros
    let mut how: libc::open_how = unsafe { std::mem::zeroed() };
    how.flags = (libc::O_PATH | libc::O_DIRECTORY | libc::O_CLOEXEC) as u64;
    how.resolve = libc::RESOLVE_BENEATH | libc::RESOLVE_NO_SYMLINKS;
    // SAFETY: the path ends in NUL and both outlive the call
    let fd = unsafe { libc::syscall(libc::SYS_openat2, top.as_raw_fd(), c.as_ptr(), &how, size_of::<libc::open_how>()) };
    // SAFETY: a new descriptor that is ours
    (fd >= 0).then(|| unsafe { OwnedFd::from_raw_fd(fd as i32) })
}

/// The same, made where it is missing, for its owner alone.
fn make_below(top: &Path, rest: &Path, ids: (u32, u32)) -> Option<OwnedFd> {
    let mut at = PathBuf::new();
    for c in rest.components() {
        let (d, n) = (open_below(top, &at)?, CString::new(c.as_os_str().as_bytes()).ok()?);
        // SAFETY: the name ends in NUL, the descriptor is open
        unsafe {
            if libc::mkdirat(d.as_raw_fd(), n.as_ptr(), 0o700) == 0 {
                libc::fchownat(d.as_raw_fd(), n.as_ptr(), ids.0, ids.1, libc::AT_SYMLINK_NOFOLLOW);
            }
        }
        at.push(c);
    }
    open_below(top, rest)
}

fn parts(rel: &Path) -> Option<(&Path, CString)> {
    Some((rel.parent()?, CString::new(rel.file_name()?.as_bytes()).ok()?))
}

fn there(d: &OwnedFd, name: &CStr) -> bool {
    // SAFETY: stat is plain numbers; the name ends in NUL
    unsafe {
        let mut st: libc::stat = std::mem::zeroed();
        libc::fstatat(d.as_raw_fd(), name.as_ptr(), &mut st, libc::AT_SYMLINK_NOFOLLOW) == 0
    }
}

/// Moves a file or folder within a disk; false if something is in its place
/// already or the way there has a link.
fn move_within(top: &Path, from: &Path, to: &Path) -> bool {
    let (Some((fd, f)), Some((td, t))) = (parts(from), parts(to)) else { return false };
    let (Some(a), Some(b)) = (open_below(top, fd), open_below(top, td)) else { return false };
    // SAFETY: names end in NUL, descriptors are open
    unsafe {
        libc::syscall(libc::SYS_renameat2, a.as_raw_fd(), f.as_ptr(), b.as_raw_fd(), t.as_ptr(), libc::RENAME_NOREPLACE) == 0
            // a file system that does not know that
            || *libc::__errno_location() == libc::EINVAL && !there(&b, &t)
                && libc::renameat(a.as_raw_fd(), f.as_ptr(), b.as_raw_fd(), t.as_ptr()) == 0
    }
}

/// The same, and with it what Mac OS keeps beside the file on disks without
/// extended attributes (pcdisks.rs, afp_conf).
fn move_with_mac_part(top: &Path, from: &Path, to: &Path, ids: (u32, u32)) -> bool {
    if !move_within(top, from, to) {
        return false;
    }
    let beside = |p: &Path| Some(p.parent()?.join(".AppleDouble").join(p.file_name()?));
    if let (Some(a), Some(b)) = (beside(from), beside(to)) {
        if top.join(&a).symlink_metadata().is_ok_and(|m| m.is_file()) {
            make_below(top, b.parent().unwrap_or(Path::new("")), ids);
            move_within(top, &a, &b);
        }
    }
    true
}

/// As in a URL (the Trash specification).
fn escaped(name: &[u8]) -> String {
    name.iter().map(|b| if b.is_ascii_alphanumeric() || b"-._~".contains(b) { char::from(*b).to_string() } else { format!("%{b:02X}") }).collect()
}

fn local_time() -> String {
    // SAFETY: tm is plain numbers and pointers that are not read
    let t = unsafe {
        let (now, mut t) = (libc::time(std::ptr::null_mut()), std::mem::zeroed::<libc::tm>());
        libc::localtime_r(&now, &mut t);
        t
    };
    format!("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec)
}

/// Where a file was when a Linux application threw it away, left with it
/// for the case that the Finder cannot tell any more.
const WAS: &CStr = c"user.encoreos.was";

fn leave_origin(top: &Path, at: &Path) {
    let (Some(folder), Ok(f)) = (at.parent(), CString::new(top.join(at).as_os_str().as_bytes())) else { return };
    let v = folder.as_os_str().as_bytes();
    // SAFETY: path and name end in NUL, the value has its length
    unsafe { libc::lsetxattr(f.as_ptr(), WAS.as_ptr(), v.as_ptr().cast(), v.len(), 0) };
}

/// The folder below top, if it is still there.
fn origin(top: &Path, item: &Path) -> Option<PathBuf> {
    let f = CString::new(item.as_os_str().as_bytes()).ok()?;
    let mut v = [0u8; 4096];
    // SAFETY: path and name end in NUL, the buffer has its length
    let n = unsafe { libc::lgetxattr(f.as_ptr(), WAS.as_ptr(), v.as_mut_ptr().cast(), v.len()) };
    let rel = Path::new(std::ffi::OsStr::from_bytes(v.get(..usize::try_from(n).ok()?)?));
    (rel.components().all(|c| matches!(c, Component::Normal(_))) && open_below(top, rel).is_some()).then(|| top.join(rel))
}

/// A file in the Finder's Trash on this disk goes to the Linux trash.
/// `folder` is where the Finder would put it away to, if that is known.
fn keep_one(vol: &Volume, item: &Path, folder: Option<&Path>, ids: (u32, u32)) -> bool {
    let Some(place) = Place::of(vol, ids.0) else { return false };
    let Ok(rel) = item.strip_prefix(&place.top) else { return false };
    let name = match rel.components().collect::<Vec<_>>()[..] {
        [Component::Normal(t), Component::Normal(_), Component::Normal(n)] if t == NETWORK_TRASH => n.to_string_lossy().into_owned(),
        _ => return false,
    };
    let noted = origin(&place.top, item);
    let folder = folder.or(noted.as_deref()).and_then(|f| f.strip_prefix(&place.top).ok()).map(Path::to_path_buf)
        .filter(|f| !f.starts_with(NETWORK_TRASH))
        .unwrap_or_else(|| if place.home { "Documents".into() } else { PathBuf::new() });
    let was: Vec<String> = folder.join(&name).components().map(|c| escaped(c.as_os_str().as_bytes())).collect();
    let text = format!("[Trash Info]\nPath={}{}\nDeletionDate={}\n", if place.home { "/home/linux/" } else { "" }, was.join("/"), local_time());
    let (Some(info), Some(_)) = (make_below(&place.top, &place.info(), ids), make_below(&place.top, &place.files(), ids)) else { return false };
    for i in 1..1000 {
        let n = if i == 1 { name.clone() } else { format!("{name}.{i}") };
        if place.top.join(place.files()).join(&n).symlink_metadata().is_ok() {
            continue;
        }
        let Ok(c) = CString::new(format!("{n}.trashinfo")) else { return false };
        // SAFETY: the name ends in NUL; the new descriptor is ours
        let fd = unsafe { libc::openat(info.as_raw_fd(), c.as_ptr(), libc::O_WRONLY | libc::O_CREAT | libc::O_EXCL | libc::O_NOFOLLOW | libc::O_CLOEXEC, 0o600) };
        if fd < 0 {
            // SAFETY: errno of the call just made
            if unsafe { *libc::__errno_location() } == libc::EEXIST {
                continue;
            }
            return false;
        }
        // SAFETY: as above
        let mut f = unsafe { std::fs::File::from_raw_fd(fd) };
        let _ = std::os::unix::fs::fchown(&f, Some(ids.0), Some(ids.1));
        if f.write_all(text.as_bytes()).is_ok() && move_with_mac_part(&place.top, rel, &place.files().join(&n), ids) {
            return true;
        }
        place.forget(&n);
        return false;
    }
    false
}

impl Trash {
    /// disks.keep_trash: Mac OS is about to restart or shut down.
    pub fn keep(&mut self, vols: &[Volume], item: &Path, folder: Option<&Path>, ids: (u32, u32), now: Instant) -> bool {
        self.paused = Some(now + PAUSE);
        vols.iter().filter(|v| item.starts_with(&v.mountpoint)).max_by_key(|v| v.mountpoint.as_os_str().len())
            .is_some_and(|v| keep_one(v, item, folder, ids))
    }

    /// While Mac OS has no disks of ours: what is still in its Trash there.
    pub fn rescue(&mut self, vols: &[Volume], ids: (u32, u32)) {
        for v in vols.iter().filter(|v| Place::of(v, ids.0).is_some()) {
            let inside = |p: &Path| std::fs::read_dir(p).into_iter().flatten().flatten()
                .filter(|e| !e.file_name().as_bytes().starts_with(b".")).map(|e| e.path()).collect::<Vec<_>>();
            for can in inside(&v.mountpoint.join(NETWORK_TRASH)) {
                if can.symlink_metadata().is_ok_and(|m| m.is_dir()) {
                    for item in inside(&can) {
                        keep_one(v, &item, None, ids);
                    }
                }
            }
        }
    }

    /// Files for the Finder to throw away, as Mac OS's paths.
    pub fn look(&mut self, home: &Path, volumes: impl Fn() -> Vec<Volume>, ids: (u32, u32), now: Instant) -> Vec<String> {
        for (place, at, name, since) in std::mem::take(&mut self.waiting) {
            if place.top.join(&at).symlink_metadata().is_err() {
                place.forget(&name);                    // the Finder has it
            } else if now.duration_since(since) < WAIT {
                self.waiting.push((place, at, name, since));
            } else {
                move_with_mac_part(&place.top, &at, &place.files().join(&name), ids);
                let k = place.key(&name);
                let n = self.left.get(&k).map_or(0, |l| l.0) + 1;
                self.left.insert(k, (n, now));
            }
        }
        if !self.waiting.is_empty() || self.paused.is_some_and(|p| now < p) {
            return vec![];
        }
        let mut vols = None;
        if self.disks.as_ref().is_none_or(|d| now.duration_since(d.1) >= DISKS) {
            let v = vols.get_or_insert_with(&volumes);
            self.disks = Some((v.iter().filter_map(|v| Place::of(v, ids.0)).filter(|p| !p.home).collect(), now));
        }
        let places = std::iter::once(Place::home(home)).chain(self.disks.iter().flat_map(|d| d.0.clone()));
        let (mut out, mut noted) = (vec![], BTreeSet::new());
        for place in places {
            let Ok(rd) = std::fs::read_dir(place.top.join(place.info())) else { continue };
            let names: BTreeSet<String> = rd.flatten().filter_map(|e| e.file_name().to_str()?.strip_suffix(".trashinfo").map(String::from)).collect();
            for n in names {
                let k = place.key(&n);
                noted.insert(k.clone());
                if out.len() == AT_ONCE || self.left.get(&k).is_some_and(|l| l.0 >= TRIES || now.duration_since(l.1) < AGAIN) {
                    continue;
                }
                let file = place.files().join(&n);
                if !place.top.join(&file).symlink_metadata().is_ok_and(|m| m.is_file() || m.is_dir()) {
                    continue;                           // noted first, moved after
                }
                let i = place.note(&n);
                let text = i.symlink_metadata().is_ok_and(|m| m.is_file() && m.len() < 16384)
                    .then(|| std::fs::read(&i).ok()).flatten().unwrap_or_default();
                let mac = place.was_at(&String::from_utf8_lossy(&text)).and_then(|at| {
                    let p = crate::documents::mac_path(vols.get_or_insert_with(&volumes), &place.top.join(&at))?;
                    move_with_mac_part(&place.top, &file, &at, ids).then_some((at, p))
                });
                match mac {
                    Some((at, p)) => {
                        leave_origin(&place.top, &at);
                        self.waiting.push((place.clone(), at, n, now));
                        out.push(p);
                    }
                    None => {
                        self.left.insert(k, (TRIES, now));
                    }
                }
            }
        }
        self.left.retain(|k, _| noted.contains(k));
        out
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;
    use std::os::unix::fs::MetadataExt;

    #[test]
    fn what_linux_throws_away_goes_to_the_finder() {
        let h = std::env::temp_dir().join(format!("encored-trash-{}", std::process::id()));
        let _ = fs::remove_dir_all(&h);
        let t = h.join(".local/share/Trash");
        fs::create_dir_all(t.join("files")).unwrap();
        fs::create_dir_all(t.join("info")).unwrap();
        fs::create_dir_all(h.join("Documents/Ä")).unwrap();
        std::os::unix::fs::symlink("/tmp", h.join("link")).unwrap();
        let put = |name: &str, path: &str| {
            fs::write(t.join("files").join(name), name).unwrap();
            fs::write(t.join("info").join(format!("{name}.trashinfo")), format!("[Trash Info]\nPath={path}\nDeletionDate=2026-12-31T20:00:00\n")).unwrap();
        };
        put("a.txt", "/home/linux/Documents/%C3%84/a%20b.txt");
        put("hidden", "/home/linux/.config/hidden");
        put("out", "/home/linux/../../etc/out");
        put("linked", "/home/linux/link/linked");
        put("gone", "/home/linux/Gone/gone");
        put("other", "/media/sdb1/other");
        put("taken", "/home/linux/Documents/taken");
        fs::write(h.join("Documents/taken"), "new").unwrap();
        fs::write(t.join("info/late.trashinfo"), "[Trash Info]\nPath=/home/linux/late\n").unwrap();
        let vols = || vec![Volume { name: "Linux Home".into(), dev: String::new(), fs: "ext4".into(), mountpoint: h.clone(), readonly: false, removable: false }];
        let me = fs::metadata(&h).map(|m| (m.uid(), m.gid())).unwrap();
        let (mut x, t0) = (Trash::default(), Instant::now());
        assert_eq!(x.look(&h, vols, me, t0), ["Linux Home:Documents:Ä:a b.txt"]);
        assert_eq!(fs::read_to_string(h.join("Documents/Ä/a b.txt")).unwrap(), "a.txt");
        assert!(x.look(&h, vols, me, t0).is_empty());               // not twice
        fs::remove_file(h.join("Documents/Ä/a b.txt")).unwrap();    // the Finder takes it
        fs::write(t.join("files/late"), "x").unwrap();
        assert_eq!(x.look(&h, vols, me, t0), ["Linux Home:late"]);
        assert!(!t.join("info/a.txt.trashinfo").exists());
        // it does not take this one: back into the Linux trash, for good
        assert!(x.look(&h, vols, me, t0 + WAIT).is_empty());
        assert!(!h.join("late").exists() && t.join("files/late").exists() && t.join("info/late.trashinfo").exists());
        assert!(x.look(&h, vols, me, t0 + WAIT).is_empty());
        for i in 1..5 {
            let t = t0 + (WAIT + AGAIN) * i;
            assert_eq!(x.look(&h, vols, me, t).len(), usize::from(i < 3));  // three times in all
            assert!(x.look(&h, vols, me, t + WAIT).is_empty());
        }
        // another file under its name is a new one
        fs::remove_file(t.join("files/late")).unwrap();
        fs::remove_file(t.join("info/late.trashinfo")).unwrap();
        put("late", "/home/linux/later");
        assert_eq!(x.look(&h, vols, me, t0), ["Linux Home:later"]);
        for n in ["hidden", "out", "linked", "gone", "other", "taken"] {
            assert!(t.join("files").join(n).exists(), "{n}");
        }
        assert_eq!(fs::read_to_string(h.join("Documents/taken")).unwrap(), "new");
        // the Linux trash itself a link: nothing is touched
        fs::rename(&t, h.join("elsewhere")).unwrap();
        std::os::unix::fs::symlink(h.join("elsewhere"), &t).unwrap();
        put("b", "/home/linux/b");
        assert!(Trash::default().look(&h, vols, me, t0).is_empty() && !h.join("b").exists());
        fs::remove_dir_all(h).unwrap();
    }
    #[test]
    fn the_finders_trash_survives_a_restart() {
        let h = std::env::temp_dir().join(format!("encored-keep-{}", std::process::id()));
        let _ = fs::remove_dir_all(&h);
        let (home, usb) = (h.join("home"), h.join("usb"));
        for d in [home.join("Letters"), home.join("Network Trash Folder/Trash Can #4/Folder"), usb.join("Network Trash Folder/Trash Can #2/.AppleDouble")] {
            fs::create_dir_all(d).unwrap();
        }
        let me = fs::metadata(&h).map(|m| (m.uid(), m.gid())).unwrap();
        let vol = |n: &str, at: &Path, dev: &str| Volume { name: n.into(), dev: dev.into(), fs: "vfat".into(), mountpoint: at.into(), readonly: false, removable: !dev.is_empty() };
        let vols = vec![vol("Linux Home", &home, ""), vol("STICK", &usb, "sdb1")];
        let can = home.join("Network Trash Folder/Trash Can #4");
        let can2 = usb.join("Network Trash Folder/Trash Can #2");
        fs::write(can.join("50% ä.txt"), "1").unwrap();
        fs::write(can.join("Folder/in"), "2").unwrap();
        fs::write(can2.join("pic"), "3").unwrap();
        fs::write(can2.join(".AppleDouble/pic"), "mac").unwrap();
        fs::write(home.join("Letters/mine"), "4").unwrap();
        let (mut x, t0) = (Trash::default(), Instant::now());
        assert!(x.keep(&vols, &can.join("50% ä.txt"), Some(&home.join("Letters")), me, t0));
        assert!(x.keep(&vols, &can.join("Folder"), None, me, t0));
        assert!(x.keep(&vols, &can2.join("pic"), Some(&usb), me, t0));
        assert!(!x.keep(&vols, &home.join("Letters/mine"), None, me, t0));      // not from the Trash
        assert!(!x.keep(&vols, &can, None, me, t0));
        let trash = home.join(".local/share/Trash");
        let note = fs::read_to_string(trash.join("info/50% ä.txt.trashinfo")).unwrap();
        assert!(note.starts_with("[Trash Info]\nPath=/home/linux/Letters/50%25%20%C3%A4.txt\nDeletionDate=20"), "{note}");
        assert!(trash.join("files/Folder/in").exists());
        let t2 = usb.join(format!(".Trash-{}", me.0));
        assert!(fs::read_to_string(t2.join("info/pic.trashinfo")).unwrap().contains("\nPath=pic\n"));
        assert_eq!(fs::read_to_string(t2.join("files/.AppleDouble/pic")).unwrap(), "mac");
        // after the start the Finder gets them back
        assert!(x.look(&home, || vols.clone(), me, t0).is_empty());
        let got = x.look(&home, || vols.clone(), me, t0 + PAUSE);
        assert_eq!(got, ["Linux Home:Letters:50% ä.txt", "STICK:pic"]);
        assert_eq!(fs::read_to_string(usb.join(".AppleDouble/pic")).unwrap(), "mac");
        assert!(trash.join("files/Folder/in").exists());        // no Documents to put it away to
        // a crash, with the picture and another file in the Trash again
        fs::create_dir_all(usb.join("Pictures")).unwrap();
        fs::rename(usb.join("pic"), can2.join("pic")).unwrap();
        fs::write(can2.join("new"), "5").unwrap();
        let mut y = Trash::default();
        y.rescue(&vols, me);
        assert_eq!(y.look(&home, || vols.clone(), me, t0), ["STICK:new", "STICK:pic"]);
        fs::remove_dir_all(h).unwrap();
    }
}
