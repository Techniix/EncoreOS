// SPDX-License-Identifier: GPL-2.0-or-later
//! Which programs listen to a microphone or hold a camera open, for the
//! sign in the Control Strip (os/sound/strip). Nothing here runs by the
//! clock: PipeWire says when a stream changes (its `pw-dump --monitor`, or
//! `$ENCORED_PW_DUMP`), and the kernel when a camera is opened or closed
//! (inotify on /dev/video*).

use serde_json::Value;
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};
use std::sync::{Mutex, PoisonError};
use std::time::{Duration, Instant};

pub const MICROPHONE: u32 = 1;
pub const CAMERA: u32 = 2;

#[derive(Default)]
struct State {
    microphone: Vec<String>,
    camera: Vec<String>,
    /// what Mac OS was last told, and when
    told: Option<(u32, Instant)>,
}
static STATE: Mutex<State> = Mutex::new(State { microphone: Vec::new(), camera: Vec::new(), told: None });

fn state() -> std::sync::MutexGuard<'static, State> {
    STATE.lock().unwrap_or_else(PoisonError::into_inner)
}

impl State {
    fn bits(&self) -> u32 {
        u32::from(!self.microphone.is_empty()) * MICROPHONE | u32::from(!self.camera.is_empty()) * CAMERA
    }

    /// "inuse BITS" when that is news. While something is in use it is said
    /// again twice a minute, as a Mac OS that was started again forgot it.
    fn event(&mut self, now: Instant) -> Option<String> {
        let bits = self.bits();
        if let Some((b, t)) = self.told
            && b == bits && (bits == 0 || now.duration_since(t) < Duration::from_secs(30)) {
            return None;
        }
        if self.told.is_none() && bits == 0 {
            return None;
        }
        self.told = Some((bits, now));
        Some(format!("inuse {bits}"))
    }
}

pub fn event() -> Option<String> {
    state().event(Instant::now())
}

/// For the menu: 1 (microphone) or 2 (camera) TAB the program's name.
pub fn programs() -> Vec<String> {
    let s = state();
    s.microphone.iter().map(|n| format!("{MICROPHONE}\t{n}"))
        .chain(s.camera.iter().map(|n| format!("{CAMERA}\t{n}"))).collect()
}

fn set(list: impl Fn(&mut State) -> &mut Vec<String>, mut names: Vec<String>) {
    names.sort();
    names.dedup();
    *list(&mut state()) = names;
}

// --- names ----------------------------------------------------------------

/// What the person calls the program with this process number: a Linux app
/// by its name in the Applications menu (linux-run gives each ENCOREOS_APP).
fn program(proc: &Path, pid: u64) -> Option<String> {
    let dir = proc.join(pid.to_string());
    let comm = std::fs::read_to_string(dir.join("comm")).ok()?.trim().to_string();
    if comm.starts_with("macrt") || comm.starts_with("qemu-system") {
        return Some("Mac OS 9".into());
    }
    let env = std::fs::read(dir.join("environ")).unwrap_or_default();
    let app = env.split(|b| *b == 0).find_map(|v| v.strip_prefix(b"ENCOREOS_APP="))
        .map(|v| String::from_utf8_lossy(v).into_owned()).filter(|a| !a.is_empty());
    Some(match app {
        Some(a) => crate::linuxwin::app_name(&a).unwrap_or(a),
        None => comm,
    })
}

fn plain(name: &str) -> String {
    name.chars().map(|c| if c.is_control() { ' ' } else { c }).take(60).collect::<String>().trim().to_string()
}

// --- microphones ----------------------------------------------------------

/// PipeWire's objects by number, as `pw-dump` describes them.
#[derive(Default)]
struct Graph(BTreeMap<u64, Value>);

impl Graph {
    fn take(&mut self, changes: Vec<Value>) {
        for o in changes {
            let Some(id) = o["id"].as_u64() else { continue };
            if o["info"].is_null() { self.0.remove(&id); } else { self.0.insert(id, o); }
        }
    }

    fn class(&self, node: u64) -> &str {
        self.0.get(&node).and_then(|n| n["info"]["props"]["media.class"].as_str()).unwrap_or("")
    }

    /// The programs with a running stream that comes from a microphone, and
    /// not from what another program plays: by process number if PipeWire
    /// knows it, and the name the program gave.
    fn listening(&self) -> Vec<(Option<u64>, String)> {
        let mut v = Vec::new();
        for l in self.0.values().filter(|o| o["type"] == "PipeWire:Interface:Link") {
            let (Some(from), Some(to)) = (l["info"]["output-node-id"].as_u64(), l["info"]["input-node-id"].as_u64()) else { continue };
            if l["info"]["state"] != "active" || !(self.class(from).starts_with("Audio/Source") || self.class(from) == "Audio/Duplex")
                || self.class(to) != "Stream/Input/Audio" {
                continue;
            }
            let Some(node) = self.0.get(&to).map(|n| &n["info"]) else { continue };
            let p = &node["props"];
            if node["state"] != "running" || !p["node.link-group"].is_null() {
                continue;       // a filter of the sound system's own
            }
            let client = id(&p["client.id"]).and_then(|c| self.0.get(&c)).map(|c| &c["info"]["props"]).unwrap_or(&Value::Null);
            // one that speaks PulseAudio's language is named by itself: the
            // process PipeWire sees is its own PulseAudio side
            let pid = if client["client.api"] == "pipewire-pulse" {
                id(&p["application.process.id"]).or_else(|| id(&client["application.process.id"]))
            } else {
                id(&client["pipewire.sec.pid"])
            };
            let name = [&p["application.name"], &client["application.name"], &p["node.name"]].iter().find_map(|n| n.as_str()).unwrap_or("A program");
            let entry = (pid, plain(name));
            if !v.contains(&entry) {
                v.push(entry);
            }
        }
        v
    }
}

/// PipeWire gives numbers as numbers or as text.
fn id(v: &Value) -> Option<u64> {
    v.as_u64().or_else(|| v.as_str()?.parse().ok())
}

/// Follows PipeWire until it ends.
fn follow_microphones() -> std::io::Result<()> {
    use std::process::{Command, Stdio};
    let mut c = Command::new(std::env::var("ENCORED_PW_DUMP").unwrap_or_else(|_| "pw-dump".into()));
    if std::env::var_os("PIPEWIRE_RUNTIME_DIR").is_none() {
        c.env("PIPEWIRE_RUNTIME_DIR", "/run/pipewire");
    }
    let mut child = c.args(["--monitor", "--no-colors"]).stdin(Stdio::null()).stdout(Stdio::piped()).stderr(Stdio::null()).spawn()?;
    let mut graph = Graph::default();
    if let Some(out) = child.stdout.take() {
        for changes in serde_json::Deserializer::from_reader(std::io::BufReader::new(out)).into_iter::<Vec<Value>>() {
            let Ok(changes) = changes else { break };
            graph.take(changes);
            let names = graph.listening().into_iter()
                .map(|(pid, name)| match pid.and_then(|p| program(Path::new("/proc"), p)) {
                    Some(n) => plain(&n),
                    None => name,
                }).collect();
            set(|s| &mut s.microphone, names);
        }
    }
    set(|s| &mut s.microphone, Vec::new());
    let _ = child.kill();
    child.wait().map(|_| ())
}

// --- cameras --------------------------------------------------------------

fn is_camera(name: &str) -> bool {
    name.strip_prefix("video").is_some_and(|n| !n.is_empty() && n.bytes().all(|b| b.is_ascii_digit()))
}

/// The processes that hold one of these devices open.
fn holders(proc: &Path, dev: &Path) -> Vec<u64> {
    let Ok(rd) = std::fs::read_dir(proc) else { return Vec::new() };
    rd.flatten().filter_map(|e| e.file_name().to_str()?.parse().ok()).filter(|pid: &u64| {
        let Ok(fds) = std::fs::read_dir(proc.join(pid.to_string()).join("fd")) else { return false };
        fds.flatten().any(|f| std::fs::read_link(f.path()).is_ok_and(|t| {
            // an app's own /dev may be a mount of its own: the name is the same
            t.parent() == Some(dev) && t.file_name().and_then(|n| n.to_str()).is_some_and(is_camera)
        }))
    }).collect()
}

/// Follows the cameras for as long as encored runs.
fn follow_cameras() {
    let dev = PathBuf::from("/dev");
    // SAFETY: plain system calls; every path is a C string that outlives its call
    let fd = unsafe { libc::inotify_init1(libc::IN_CLOEXEC) };
    if fd < 0 {
        return;
    }
    let watch = |path: &Path, what: u32| {
        if let Ok(p) = std::ffi::CString::new(path.as_os_str().as_encoded_bytes()) {
            // SAFETY: as above
            unsafe { libc::inotify_add_watch(fd, p.as_ptr(), what) };
        }
    };
    watch(&dev, libc::IN_CREATE | libc::IN_ATTRIB);
    let mut buf = [0u8; 4096];
    loop {
        // those that are there, new ones among them (a watch that exists stays)
        let names: Vec<_> = std::fs::read_dir(&dev).map(|d| d.flatten().map(|e| e.file_name()).collect()).unwrap_or_default();
        let mut any = false;
        for n in names.iter().filter(|n| n.to_str().is_some_and(is_camera)) {
            watch(&dev.join(n), libc::IN_OPEN | libc::IN_CLOSE | libc::IN_DELETE_SELF);
            any = true;
        }
        let found = if any {
            holders(Path::new("/proc"), &dev).into_iter().filter_map(|p| program(Path::new("/proc"), p)).map(|n| plain(&n))
                // the sound and video system looks at every camera itself
                .filter(|n| n != "wireplumber" && n != "pipewire").collect()
        } else {
            Vec::new()
        };
        set(|s| &mut s.camera, found);
        // SAFETY: the kernel writes at most buf.len() bytes into buf
        if unsafe { libc::read(fd, buf.as_mut_ptr().cast(), buf.len()) } <= 0 && std::io::Error::last_os_error().raw_os_error() != Some(libc::EINTR) {
            return;
        }
        // programs open each camera for a moment when they look for one
        std::thread::sleep(Duration::from_millis(700));
    }
}

pub fn spawn() {
    if !crate::is_the_pc() && std::env::var_os("ENCORED_PW_DUMP").is_none() {
        return;
    }
    std::thread::spawn(|| loop {
        let _ = follow_microphones();
        std::thread::sleep(Duration::from_secs(10));    // not there yet, or started again
    });
    std::thread::spawn(follow_cameras);
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn node(n: u64, class: &str, state: &str, props: Value) -> Value {
        let mut p = props;
        p["media.class"] = class.into();
        json!({"id": n, "type": "PipeWire:Interface:Node", "info": {"state": state, "props": p}})
    }
    fn link(n: u64, from: u64, to: u64) -> Value {
        json!({"id": n, "type": "PipeWire:Interface:Link", "info": {"output-node-id": from, "input-node-id": to, "state": "active"}})
    }

    #[test]
    fn who_listens() {
        let mut g = Graph::default();
        g.take(vec![
            json!({"id": 5, "type": "PipeWire:Interface:Client", "info": {"props": {"pipewire.sec.pid": 70, "application.name": "rec"}}}),
            json!({"id": 6, "type": "PipeWire:Interface:Client", "info": {"props": {"pipewire.sec.pid": 9, "client.api": "pipewire-pulse", "application.name": "Firefox", "application.process.id": "71"}}}),
            node(10, "Audio/Source", "running", json!({})),
            node(11, "Audio/Sink", "running", json!({})),
            node(20, "Stream/Input/Audio", "running", json!({"client.id": 5})),
            node(21, "Stream/Input/Audio", "running", json!({"client.id": 6})),
            node(22, "Stream/Input/Audio", "running", json!({"client.id": 5, "node.name": "records what is played"})),
            node(23, "Stream/Input/Audio", "running", json!({"client.id": 5, "node.link-group": "filter"})),
            link(30, 10, 20), link(31, 10, 21), link(32, 11, 22), link(33, 10, 23), link(34, 10, 20),
        ]);
        assert_eq!(g.listening(), [(Some(70), "rec".into()), (Some(71), "Firefox".to_string())]);
        // a stream at rest, and a program that ended
        g.take(vec![node(20, "Stream/Input/Audio", "suspended", json!({"client.id": 5})), json!({"id": 21, "info": null})]);
        assert_eq!(g.listening(), []);
    }

    #[test]
    fn says_it_when_it_changes() {
        let t = Instant::now();
        let mut s = State::default();
        assert_eq!(s.event(t), None);
        s.camera.push("Cheese".into());
        assert_eq!(s.event(t).as_deref(), Some("inuse 2"));
        assert_eq!(s.event(t + Duration::from_secs(5)), None);
        assert_eq!(s.event(t + Duration::from_secs(31)).as_deref(), Some("inuse 2"));
        s.microphone.push("Cheese".into());
        assert_eq!(s.event(t + Duration::from_secs(32)).as_deref(), Some("inuse 3"));
        s.microphone.clear();
        s.camera.clear();
        assert_eq!(s.event(t + Duration::from_secs(33)).as_deref(), Some("inuse 0"));
        assert_eq!(s.event(t + Duration::from_secs(99)), None);
    }

    #[test]
    fn who_holds_a_camera() {
        let d = std::env::temp_dir().join(format!("inuse-{}", std::process::id()));
        for (pid, to) in [("12", "/dev/video0"), ("13", "/dev/videodev"), ("14", "/tmp/video0")] {
            std::fs::create_dir_all(d.join(pid).join("fd")).unwrap();
            std::os::unix::fs::symlink(to, d.join(pid).join("fd/3")).unwrap();
        }
        assert_eq!(holders(&d, Path::new("/dev")), [12]);
        std::fs::write(d.join("12/comm"), "cheese\n").unwrap();
        assert_eq!(program(&d, 12).as_deref(), Some("cheese"));
        std::fs::write(d.join("12/comm"), "qemu-system-ppc\n").unwrap();
        assert_eq!(program(&d, 12).as_deref(), Some("Mac OS 9"));
        std::fs::remove_dir_all(&d).unwrap();
    }
}
