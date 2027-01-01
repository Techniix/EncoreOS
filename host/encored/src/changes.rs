// SPDX-License-Identifier: GPL-2.0-or-later
//! Folders of the PC's disks that changed without Mac OS doing it.
//!
//! The Finder looks at a server's folders again only at the top of the disk,
//! so a file that a Linux app saved in an open window's folder stayed unseen.
//! netatalk (patches/netatalk/0006) knows which folders the Finder listed
//! last and sends the path of each that changed as a datagram; linux.poll
//! has them as "changed VOLUME:FOLDER", and Linux Windows has the Finder
//! update the folder.
//!
//! Twice: at once, which usually shows it, and again after the last change.
//! Mac OS's file sharing client keeps a folder's listing for about ten
//! seconds and answers the Finder from it, so that what changed soon after
//! another look (removed files above all) was missed the first time.

use crate::pcdisks::Volume;
use std::os::unix::net::UnixDatagram;
use std::path::PathBuf;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

/// At most so many wait, and go out at once: a copy of a large tree changes
/// many, and the Finder needs time for each.
const WAITING_MAX: usize = 24;
const AT_ONCE: usize = 4;
/// Until the client's listing is surely gone.
const AGAIN: Duration = Duration::from_secs(11);

#[derive(Clone, Default)]
pub struct Changes(Arc<Mutex<Waiting>>);

#[derive(Default)]
struct Waiting {
    now: Vec<PathBuf>,
    again: Vec<(PathBuf, Instant)>,
}

impl Changes {
    pub fn add(&self, path: PathBuf) {
        let mut g = self.0.lock().unwrap_or_else(std::sync::PoisonError::into_inner);
        if path.is_absolute() && g.now.len() < WAITING_MAX && !g.now.contains(&path) {
            g.now.push(path);
        }
    }

    /// Mac OS's names of them; `volumes` is asked only if there are any.
    pub fn events(&self, volumes: &dyn Fn() -> Vec<Volume>, t: Instant) -> Vec<String> {
        let mut g = self.0.lock().unwrap_or_else(std::sync::PoisonError::into_inner);
        let n = g.now.len().min(AT_ONCE);
        let mut now: Vec<PathBuf> = g.now.drain(..n).collect();
        g.again.retain(|(p, _)| !now.contains(p));
        let first = now.len();
        while now.len() < AT_ONCE {
            let Some(at) = g.again.iter().position(|(_, due)| *due <= t) else { break };
            now.push(g.again.remove(at).0);
        }
        g.again.extend(now[..first].iter().map(|p| (p.clone(), t + AGAIN)));
        if now.is_empty() {
            return Vec::new();
        }
        drop(g);
        let vols = volumes();
        now.iter().filter_map(|p| crate::documents::mac_path(&vols, p))
            .map(|p| format!("changed {}", crate::linuxwin::encode(&p))).collect()
    }
}

/// Listens beside the apps' sockets; netatalk's sessions run as the linux
/// user.
pub fn start(changes: Changes) {
    let dir = std::env::var_os("ENCORED_LINUX_ROOT").map(PathBuf::from).unwrap_or_else(|| "/run/encoreos-linux-root".into());
    let (uid, gid) = crate::pcdisks::linux_ids();
    let path = dir.join("changed");
    let _ = std::fs::create_dir_all(&dir);
    let _ = std::fs::remove_file(&path);
    let socket = match UnixDatagram::bind(&path) {
        Ok(s) => s,
        Err(e) => return eprintln!("encored: no changed folders: {}: {e}", path.display()),
    };
    let _ = std::os::unix::fs::chown(&path, Some(uid), Some(gid));
    let _ = std::fs::set_permissions(&path, std::os::unix::fs::PermissionsExt::from_mode(0o600));
    std::thread::spawn(move || {
        let mut buf = [0; 4200];
        while let Ok(n) = socket.recv(&mut buf) {
            if let Ok(p) = std::str::from_utf8(&buf[..n]) {
                changes.add(p.into());
            }
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_folder_goes_out_at_once_and_again_after_the_last_change() {
        let c = Changes::default();
        let vols = || vec![Volume { name: "Linux Home".into(), dev: String::new(), fs: String::new(), mountpoint: "/h".into(), readonly: false, removable: false }];
        let t = Instant::now();
        let secs = Duration::from_secs;
        assert!(c.events(&|| panic!("nothing to ask for"), t).is_empty());
        // twice the same, one of no disk, the top of a disk (the Finder sees to that itself), no path
        for p in ["/h/My Files/a", "/h/My Files/a", "/elsewhere/b", "/h", "x"] {
            c.add(p.into());
        }
        let a = ["changed Linux%20Home:My%20Files:a"];
        assert_eq!(c.events(&vols, t), a);
        assert!(c.events(&vols, t + secs(5)).is_empty());
        // another change meanwhile: the second look is after that one
        c.add("/h/My Files/a".into());
        assert_eq!(c.events(&vols, t + secs(8)), a);
        assert!(c.events(&vols, t + secs(12)).is_empty());
        assert_eq!(c.events(&vols, t + secs(19)), a);
        assert!(c.events(&vols, t + secs(99)).is_empty());
        for n in 0..100 {
            c.add(format!("/h/{n}").into());
        }
        assert_eq!(c.events(&vols, t).len(), AT_ONCE);
        assert_eq!(std::iter::from_fn(|| Some(c.events(&vols, t).len()).filter(|n| *n > 0)).sum::<usize>(), WAITING_MAX - AT_ONCE);
        assert_eq!(std::iter::from_fn(|| Some(c.events(&vols, t + AGAIN).len()).filter(|n| *n > 0)).sum::<usize>(), WAITING_MAX);
    }
}
