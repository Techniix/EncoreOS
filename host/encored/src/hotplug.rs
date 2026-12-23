// SPDX-License-Identifier: GPL-2.0-or-later
//! When the PC's disks change. Mac OS asks for the PC's disks every few
//! seconds; looking at every partition each time read from disks nobody
//! uses, so that a hard disk could never stop, and tried a disk that does
//! not mount again and again. udev sends a message for every disk,
//! partition or card that comes, goes or changes, once it has written down
//! what it found (labels, file systems); encored listens and looks again
//! only then (pcdisks::refresh).

use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Mutex, PoisonError};

/// 0: nobody listens; else one more than the changes seen so far.
static CHANGES: AtomicU64 = AtomicU64::new(0);

/// Whether a message from udev is about a disk or partition. It has a
/// binary header, then NAME=value strings, each ended by a zero.
pub fn about_disks(msg: &[u8]) -> bool {
    msg.split(|b| *b == 0).any(|p| p.ends_with(b"SUBSYSTEM=block"))
}

/// Listens to udev for as long as encored runs. Without it (no udev, a
/// test) every look is a fresh one, as before.
pub fn spawn() {
    if std::env::var_os("ENCORED_STATE").is_some() {
        return; // test runs: the PC's own disks are not ours
    }
    // SAFETY: plain socket calls; addr is a valid sockaddr_nl of its size
    let fd = unsafe {
        let fd = libc::socket(libc::AF_NETLINK, libc::SOCK_RAW | libc::SOCK_CLOEXEC, libc::NETLINK_KOBJECT_UEVENT);
        if fd < 0 {
            return;
        }
        let mut addr: libc::sockaddr_nl = std::mem::zeroed();
        addr.nl_family = libc::AF_NETLINK as _;
        addr.nl_groups = 2; // udev's own messages, sent after its rules ran; 1 would be the kernel's
        if libc::bind(fd, (&raw const addr).cast(), size_of::<libc::sockaddr_nl>() as _) != 0 {
            libc::close(fd);
            return;
        }
        fd
    };
    CHANGES.store(1, Ordering::SeqCst);
    std::thread::spawn(move || {
        let mut buf = vec![0u8; 16384];
        loop {
            // SAFETY: the kernel writes at most buf.len() bytes into buf
            let n = unsafe { libc::recv(fd, buf.as_mut_ptr().cast(), buf.len(), 0) };
            if n < 0 {
                match std::io::Error::last_os_error().raw_os_error() {
                    Some(libc::EINTR) => continue,
                    // messages were lost: something changed
                    Some(libc::ENOBUFS) => { CHANGES.fetch_add(1, Ordering::SeqCst); }
                    _ => {
                        CHANGES.store(0, Ordering::SeqCst); // look every time again
                        return;
                    }
                }
            } else if about_disks(&buf[..n as usize]) {
                CHANGES.fetch_add(1, Ordering::SeqCst);
            }
        }
    });
}

/// The last look, kept while nothing changed.
pub struct Kept<T> {
    last: Mutex<Option<(u64, String, T)>>,
}

impl<T: Clone> Kept<T> {
    pub const fn new() -> Self {
        Kept { last: Mutex::new(None) }
    }

    /// What `look` found last, or a new look (and true) when udev reported a
    /// change or `state` (the mounted file systems, which the look depends
    /// on) is another. Never because of time alone: that would keep the
    /// PC's hard disks running.
    pub fn get(&self, state: &str, look: impl FnOnce() -> T) -> (T, bool) {
        // read before looking: a change during the look leads to another
        self.get_at(CHANGES.load(Ordering::SeqCst), state, look)
    }

    fn get_at(&self, changes: u64, state: &str, look: impl FnOnce() -> T) -> (T, bool) {
        let mut last = self.last.lock().unwrap_or_else(PoisonError::into_inner);
        if let Some((c, s, found)) = last.as_ref()
            && changes != 0 && *c == changes && s == state
        {
            return (found.clone(), false);
        }
        let found = look();
        *last = Some((changes, state.to_string(), found.clone()));
        (found, true)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn udev_messages_about_disks() {
        let msg = |sub: &str| {
            let mut m = b"libudev\0\xfe\xed\xca\xfe\x28\0\0\0\x28\0\0\0".to_vec();
            m.extend(format!("ACTION=add\0SUBSYSTEM={sub}\0DEVTYPE=partition\0").bytes());
            m
        };
        assert!(about_disks(&msg("block")));
        assert!(!about_disks(&msg("input")));
        assert!(!about_disks(&msg("blocky")));
        assert!(!about_disks(b""));
    }

    #[test]
    fn looks_again_only_after_a_change() {
        let k = Kept::new();
        let n = std::cell::Cell::new(0);
        let look = || { n.set(n.get() + 1); n.get() };
        assert_eq!(k.get_at(1, "a", look), (1, true));
        assert_eq!(k.get_at(1, "a", look), (1, false));
        assert_eq!(k.get_at(2, "a", look), (2, true));    // udev
        assert_eq!(k.get_at(2, "b", look), (3, true));    // mounts
        assert_eq!(k.get_at(2, "b", look), (3, false));
        // nobody listens: every time
        assert_eq!(k.get_at(0, "b", look), (4, true));
        assert_eq!(k.get_at(0, "b", look), (5, true));
    }
}
