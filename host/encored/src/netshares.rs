// SPDX-License-Identifier: GPL-2.0-or-later
//! Network shares for Mac OS (owner request, 2026-12-19): Windows shares,
//! NAS boxes and other SMB servers appear in Mac OS as AppleShare volumes,
//! the same way the PC's own disks do (pcdisks.rs).
//!
//! The PC mounts the share with the kernel's SMB client (mount.cifs) under
//! /run/encoreos-net, and netatalk serves it to Mac OS over AFP beside the
//! PC's disks; "EncoreOS Disks" in Mac OS mounts what disks.pc lists.
//!
//! - servers(): SMB servers announced on the network (Avahi, _smb._tcp)
//!   and the ones used before.
//! - shares(): a server's shared folders (smbshares, a small libsmb2 tool).
//! - connect()/disconnect(): mount or let go of a share; with "remember",
//!   the share (and its password, in a root-only file) comes back at every
//!   start.
//! - served(): the volumes to add to netatalk's configuration.

use crate::within::Within;
use std::collections::BTreeMap;
use std::fs;
use std::io::Write;
use std::os::unix::fs::{OpenOptionsExt, PermissionsExt};
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::Mutex;
use std::time::{Duration, Instant};

pub const NET_ROOT: &str = "/run/encoreos-net";

#[derive(Clone, Debug, PartialEq)]
pub struct Share {
    pub server: String,
    pub share: String,
    pub user: String,      // empty: guest
    pub remember: bool,
}

impl Share {
    fn key(&self) -> String {
        format!("{}/{}", self.server.to_lowercase(), self.share.to_lowercase())
    }
    /// the mount point: readable, unique, safe characters only
    pub fn mountpoint(&self) -> PathBuf {
        let clean = |s: &str| -> String {
            s.chars().map(|c| if c.is_ascii_alphanumeric() || c == '-' || c == '.' { c } else { '_' }).collect()
        };
        Path::new(NET_ROOT).join(format!("{}-{}", clean(&self.server), clean(&self.share)))
    }
    /// the name Mac OS shows: "Share on Server", at most 27 characters
    pub fn mac_name(&self) -> String {
        let server = self.server.split('.').next().unwrap_or(&self.server);
        let mut n = format!("{} on {}", self.share, server);
        if n.chars().count() > 27 {
            n = self.share.chars().take(27).collect();
        }
        n.replace(':', "-")
    }
}

/// what is connected this session, and what failed recently (so a server
/// that is off is not asked again every few seconds)
static STATE: Mutex<Option<State>> = Mutex::new(None);

struct State {
    shares: Vec<Share>,
    failed: BTreeMap<String, Instant>,
    loaded: bool,
}

fn with_state<T>(f: impl FnOnce(&mut State) -> T) -> T {
    let mut g = STATE.lock().unwrap();
    let st = g.get_or_insert_with(|| State { shares: Vec::new(), failed: BTreeMap::new(), loaded: false });
    f(st)
}

fn net_dir(state_dir: &Path) -> PathBuf {
    state_dir.join("net")
}

fn valid_name(s: &str) -> bool {
    !s.is_empty() && s.len() <= 255 && !s.starts_with('-')
        && s.chars().all(|c| !c.is_control() && !matches!(c, '/' | '\\' | ',' | '"' | '\'' | '`' | '$' | ';'))
}

fn valid_server(s: &str) -> bool {
    !s.is_empty() && s.len() <= 253 && !s.starts_with('-')
        && s.chars().all(|c| c.is_ascii_alphanumeric() || matches!(c, '.' | '-' | ':' | '[' | ']'))
}

/// Remembered shares: "server TAB share TAB user" lines in net/shares.conf
fn load(state_dir: &Path) -> Vec<Share> {
    fs::read_to_string(net_dir(state_dir).join("shares.conf")).unwrap_or_default().lines()
        .filter_map(|l| {
            let f: Vec<&str> = l.split('\t').collect();
            (f.len() >= 2 && valid_server(f[0]) && valid_name(f[1])).then(|| Share {
                server: f[0].into(), share: f[1].into(), user: f.get(2).unwrap_or(&"").to_string(), remember: true,
            })
        })
        .collect()
}

fn save(state_dir: &Path, shares: &[Share]) {
    let dir = net_dir(state_dir);
    let _ = fs::create_dir_all(&dir);
    let _ = fs::set_permissions(&dir, fs::Permissions::from_mode(0o700));
    let text: String = shares.iter().filter(|s| s.remember)
        .map(|s| format!("{}\t{}\t{}\n", s.server, s.share, s.user)).collect();
    let _ = fs::write(dir.join("shares.conf"), text);
}

fn cred_file(state_dir: &Path, sh: &Share, session: bool) -> PathBuf {
    let name = format!("cred-{}", sh.server.to_lowercase().replace(|c: char| !c.is_ascii_alphanumeric(), "_"));
    if session { Path::new(NET_ROOT).join(".cred").join(name) } else { net_dir(state_dir).join(name) }
}

fn write_cred(path: &Path, user: &str, password: &str) -> std::io::Result<()> {
    if let Some(d) = path.parent() {
        fs::create_dir_all(d)?;
        fs::set_permissions(d, fs::Permissions::from_mode(0o700))?;
    }
    let mut f = fs::OpenOptions::new().write(true).create(true).truncate(true).mode(0o600).open(path)?;
    // mount.cifs credentials file; a guest connection has no file
    writeln!(f, "username={user}")?;
    writeln!(f, "password={password}")?;
    Ok(())
}

fn mounted_at(at: &Path) -> bool {
    let at = at.to_string_lossy();
    fs::read_to_string("/proc/mounts").unwrap_or_default().lines()
        .any(|l| l.split_whitespace().nth(1) == Some(at.as_ref()))
}

fn linux_ids() -> (u32, u32) {
    // the Linux user netatalk serves volumes as (guest = linux)
    let passwd = fs::read_to_string("/etc/passwd").unwrap_or_default();
    passwd.lines().find(|l| l.starts_with("linux:"))
        .and_then(|l| {
            let f: Vec<&str> = l.split(':').collect();
            Some((f.get(2)?.parse().ok()?, f.get(3)?.parse().ok()?))
        })
        .unwrap_or((1000, 1000))
}

fn mount(sh: &Share, cred: Option<&Path>) -> Result<(), String> {
    let at = sh.mountpoint();
    if mounted_at(&at) {
        return Ok(());
    }
    fs::create_dir_all(&at).map_err(|e| e.to_string())?;
    let (uid, gid) = linux_ids();
    let mut opts = format!("uid={uid},gid={gid},file_mode=0664,dir_mode=0775,iocharset=utf8,nobrl,soft");
    match cred {
        Some(c) => opts.push_str(&format!(",credentials={}", c.display())),
        None => opts.push_str(",guest"),
    }
    let out = Command::new("mount.cifs")
        .arg(format!("//{}/{}", sh.server, sh.share))
        .arg(&at)
        .args(["-o", &opts])
        .output_within(45)
        .map_err(|e| e.to_string())?;
    if out.status.success() {
        Ok(())
    } else {
        let _ = fs::remove_dir(&at);
        let err = String::from_utf8_lossy(&out.stderr).to_string();
        Err(if err.contains("Permission denied") || err.contains("error(13)") {
            "The name or password is not right for this shared folder.".into()
        } else if err.contains("error(2)") || err.contains("No such file") {
            "The shared folder was not found on the server.".into()
        } else if err.contains("Host is down") || err.contains("error(112)") || err.contains("error(115)") {
            "The server is not answering.".into()
        } else {
            format!("The shared folder could not be connected ({}).", err.trim().lines().last().unwrap_or("error"))
        })
    }
}

/// SMB servers on the network: "name TAB host" lines, announced ones first
pub fn servers(state_dir: &Path) -> Vec<String> {
    let mut out: Vec<String> = Vec::new();
    if let Ok(o) = Command::new("avahi-browse").args(["-p", "-t", "-r", "-k", "_smb._tcp"]).output_within(45) {
        for l in String::from_utf8_lossy(&o.stdout).lines() {
            let f: Vec<&str> = l.split(';').collect();
            // =;eth0;IPv4;NAME;_smb._tcp;local;host.local;192.168.1.5;445;...
            if f.len() > 7 && f[0] == "=" && f[2] == "IPv4" {
                let name = f[3].replace("\\032", " ");
                let line = format!("{}\t{}", name, f[6]);
                if !out.contains(&line) { out.push(line); }
            }
        }
    }
    // Windows 10/11 PCs answer WS-Discovery, not mDNS
    for l in crate::wsd::discover() {
        let addr = l.rsplit('\t').next().unwrap_or("").to_string();
        if !out.iter().any(|o| o.ends_with(&format!("\t{addr}"))) { out.push(l); }
    }
    for sh in load(state_dir) {
        let line = format!("{}\t{}", sh.server, sh.server);
        if !out.iter().any(|l| l.ends_with(&format!("\t{}", sh.server))) { out.push(line); }
    }
    out
}

/// A server's shared folders: "name TAB comment" lines
pub fn shares(server: &str, user: &str, password: &str) -> Result<Vec<String>, (String, String)> {
    if !valid_server(server) {
        return Err(("bad-args".into(), "That is not a server name or address.".into()));
    }
    let out = Command::new(std::env::var("ENCORED_SMBSHARES").unwrap_or_else(|_| "smbshares".into()))
        .arg(server)
        .env("SMB_USER", user)
        .env("SMB_PASSWORD", password)
        .output_within(45)
        .map_err(|e| ("failed".to_string(), e.to_string()))?;
    match out.status.code() {
        Some(0) => Ok(String::from_utf8_lossy(&out.stdout).lines().filter(|l| !l.is_empty()).map(String::from).collect()),
        Some(2) => Err(("auth".into(), "The name or password is not right for this server.".into())),
        _ => Err(("unreachable".into(), format!("The server \"{server}\" is not answering. Check its name and that it shares files."))),
    }
}

pub fn connect(state_dir: &Path, server: &str, share: &str, user: &str, password: &str, remember: bool)
    -> Result<String, (String, String)> {
    if !valid_server(server) || !valid_name(share) || user.contains(['\n', '\r']) || password.contains(['\n', '\r']) {
        return Err(("bad-args".into(), "That is not a shared folder.".into()));
    }
    let sh = Share { server: server.into(), share: share.into(), user: user.into(), remember };
    let cred = if user.is_empty() {
        None
    } else {
        let p = cred_file(state_dir, &sh, !remember);
        write_cred(&p, user, password).map_err(|e| ("failed".to_string(), e.to_string()))?;
        Some(p)
    };
    mount(&sh, cred.as_deref()).map_err(|m| ("failed".to_string(), m))?;
    with_state(|st| {
        st.shares.retain(|s| s.key() != sh.key());
        st.shares.push(sh.clone());
        st.failed.remove(&sh.key());
        if remember {
            let mut all = load(state_dir);
            all.retain(|s| s.key() != sh.key());
            all.push(sh.clone());
            save(state_dir, &all);
        }
    });
    Ok(sh.mac_name())
}

pub fn disconnect(state_dir: &Path, server: &str, share: &str) {
    let key = format!("{}/{}", server.to_lowercase(), share.to_lowercase());
    with_state(|st| st.shares.retain(|s| s.key() != key));
    let mut all = load(state_dir);
    if all.iter().any(|s| s.key() == key) {
        all.retain(|s| s.key() != key);
        save(state_dir, &all);
    }
    let sh = Share { server: server.into(), share: share.into(), user: String::new(), remember: false };
    let at = sh.mountpoint();
    let _ = Command::new("umount").arg(&at).status();
    let _ = fs::remove_dir(&at);
}

/// "Mac name TAB server TAB share TAB remembered" for each connected share
pub fn connected(state_dir: &Path) -> Vec<String> {
    let _ = served(state_dir);
    with_state(|st| st.shares.iter().filter(|s| mounted_at(&s.mountpoint()))
        .map(|s| format!("{}\t{}\t{}\t{}", s.mac_name(), s.server, s.share, u8::from(s.remember))).collect())
}

/// The connected shares as volumes for netatalk; remembered shares are
/// connected again (at most every 2 minutes while their server is away).
pub fn served(state_dir: &Path) -> Vec<crate::pcdisks::Volume> {
    let remembered = load(state_dir);
    let todo: Vec<Share> = with_state(|st| {
        if !st.loaded {
            st.loaded = true;
            for s in &remembered {
                if !st.shares.iter().any(|x| x.key() == s.key()) { st.shares.push(s.clone()); }
            }
        }
        st.shares.iter().filter(|s| {
            !mounted_at(&s.mountpoint())
                && st.failed.get(&s.key()).map(|t| t.elapsed() > Duration::from_secs(120)).unwrap_or(true)
        }).cloned().collect()
    });
    for s in todo {
        let cred = cred_file(state_dir, &s, !s.remember);
        let cred = (!s.user.is_empty() && cred.exists()).then_some(cred);
        if mount(&s, cred.as_deref()).is_err() {
            with_state(|st| { st.failed.insert(s.key(), Instant::now()); });
        }
    }
    with_state(|st| st.shares.iter().filter(|s| mounted_at(&s.mountpoint())).map(|s| crate::pcdisks::Volume {
        name: s.mac_name(),
        dev: format!("//{}/{}", s.server, s.share),
        fs: "cifs".into(),
        mountpoint: s.mountpoint(),
        readonly: false,
        removable: true,
    }).collect())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_and_paths() {
        let s = Share { server: "nas.local".into(), share: "Music Files".into(), user: "".into(), remember: false };
        assert_eq!(s.mac_name(), "Music Files on nas");
        assert_eq!(s.mountpoint(), Path::new("/run/encoreos-net/nas.local-Music_Files"));
        let long = Share { server: "a-very-long-server-name".into(), share: "Shared Documents".into(), user: "".into(), remember: false };
        assert!(long.mac_name().chars().count() <= 27);
    }

    #[test]
    fn refuses_odd_names() {
        assert!(valid_server("192.168.1.5") && valid_server("nas.local") && valid_server("DESKTOP-ABC"));
        assert!(!valid_server("-o") && !valid_server("a b") && !valid_server("x/y") && !valid_server(""));
        assert!(valid_name("Music Files") && !valid_name("a,b") && !valid_name("x/y") && !valid_name("-rf"));
        assert!(shares("bad host!", "", "").is_err());
    }

    #[test]
    fn remembers_without_passwords_in_the_list() {
        let d = std::env::temp_dir().join(format!("encored-net-{}", std::process::id()));
        let s = Share { server: "nas".into(), share: "Docs".into(), user: "dalton".into(), remember: true };
        save(&d, &[s.clone()]);
        let text = fs::read_to_string(d.join("net/shares.conf")).unwrap();
        assert_eq!(text, "nas\tDocs\tdalton\n");
        assert_eq!(load(&d), vec![s.clone()]);
        let c = cred_file(&d, &s, false);
        write_cred(&c, "dalton", "secret").unwrap();
        assert_eq!(fs::metadata(&c).unwrap().permissions().mode() & 0o777, 0o600);
        let _ = fs::remove_dir_all(d);
    }
}
