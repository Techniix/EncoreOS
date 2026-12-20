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

use std::collections::VecDeque;
use std::io::{BufRead, BufReader, Write};
use std::os::unix::net::UnixStream;
use std::path::PathBuf;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

/// Events kept for a Mac side that is slow to poll; past this the oldest
/// go (a "hello" replay rebuilds the picture when that matters).
const QUEUE_MAX: usize = 4096;
/// Lines handed over per poll, so one Bridge reply stays small.
const POLL_MAX: usize = 64;
const RETRY: Duration = Duration::from_secs(2);

struct Inner {
    events: VecDeque<String>,
    writer: Option<UnixStream>,
    last_try: Option<Instant>,
}

pub struct LinuxWin {
    path: PathBuf,
    inner: Arc<Mutex<Inner>>,
}

impl LinuxWin {
    pub fn new() -> LinuxWin {
        let path = std::env::var_os("ENCORED_WS")
            .map(PathBuf::from)
            .unwrap_or_else(|| PathBuf::from("/run/encoreos/encore-ws.sock"));
        LinuxWin { path, inner: Arc::new(Mutex::new(Inner { events: VecDeque::new(), writer: None, last_try: None })) }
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
        std::thread::spawn(move || {
            for line in BufReader::new(reader).lines() {
                let Ok(line) = line else { break };
                let mut g = inner.lock().unwrap();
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
    pub fn poll(&self) -> Vec<String> {
        let up = self.ensure();
        let mut g = self.inner.lock().unwrap();
        let n = g.events.len().min(POLL_MAX);
        let mut out: Vec<String> = g.events.drain(..n).collect();
        if out.is_empty() && !up {
            out.push("down".into());
        }
        out
    }

    /// Sends command lines; returns how many were sent.
    pub fn send(&self, lines: &[String]) -> Result<u64, (String, String)> {
        if lines.iter().any(|l| l.is_empty() || l.len() > 1000 || l.chars().any(|c| c.is_control())) {
            return Err(("bad-args".into(), "each command must be one line of text".into()));
        }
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
            s.write_all(b"hello 1\nnew 1 toplevel\ntitle 1 Untitled%201\n").unwrap();
            let mut got = [0u8; 64];
            let n = s.read(&mut got).unwrap();
            String::from_utf8_lossy(&got[..n]).to_string()
        });
        let lw = LinuxWin { path: sock.clone(), inner: Arc::new(Mutex::new(Inner {
            events: VecDeque::new(), writer: None, last_try: None })) };
        let mut events = Vec::new();
        for _ in 0..50 {
            events.extend(lw.poll());
            if events.len() >= 3 { break; }
            std::thread::sleep(Duration::from_millis(20));
        }
        assert_eq!(events, ["hello 1", "new 1 toplevel", "title 1 Untitled%201"]);
        assert!(lw.send(&["focus 1\nclose 1".into()]).is_err());
        assert_eq!(lw.send(&["place 1 40 60".into(), "focus 1".into()]).unwrap(), 2);
        assert_eq!(server.join().unwrap(), "place 1 40 60\nfocus 1\n");
        // the server hung up
        let mut tail = Vec::new();
        for _ in 0..50 {
            tail.extend(lw.poll());
            if tail.contains(&"down".to_string()) { break; }
            std::thread::sleep(Duration::from_millis(20));
        }
        assert!(tail.contains(&"down".to_string()));
    }

    #[test]
    fn no_server_is_down() {
        let lw = LinuxWin { path: PathBuf::from("/nonexistent/ws.sock"), inner: Arc::new(Mutex::new(Inner {
            events: VecDeque::new(), writer: None, last_try: None })) };
        assert_eq!(lw.poll(), ["down"]);
        assert_eq!(lw.send(&["focus 0".into()]).unwrap_err().0, "down");
    }
}
