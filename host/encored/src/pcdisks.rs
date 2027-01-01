// SPDX-License-Identifier: GPL-2.0-or-later
//! The PC's own disks in the Mac OS Finder (docs/design/host-settings-map.md,
//! "Disks"; owner test 2026-12-19: "I did not see the laptop's disks").
//!
//! Mac OS 9 cannot read NTFS, exFAT or ext4, but it has always been able to
//! use AppleShare volumes. So the PC's partitions are mounted on the Linux
//! side and served to Mac OS by netatalk (AFP over TCP, the server Mac users
//! of the time used, still maintained), listening only on the PC's loopback,
//! which Mac OS reaches through macrt's network as 10.0.2.2. The EncoreOS
//! Disks program in Mac OS mounts each volume at startup and as disks come
//! and go, so they appear on the desktop like any other disk.
//!
//! What is offered: partitions with NTFS, exFAT, FAT or ext2/3/4 on any
//! disk that EncoreOS itself is not running from; never EFI, Microsoft
//! reserved or Windows recovery partitions, swap, or EncoreOS's own data.
//! A Windows partition that Windows left hibernated or "fast started" is
//! offered read-only (writing to it would lose data when Windows resumes).
//!
//! Mounts live under /run/encoreos-pc (never inside encored's own runtime
//! directory, which systemd empties when encored restarts).

use std::collections::BTreeMap;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

pub const MOUNT_ROOT: &str = "/run/encoreos-pc";

/// GPT partition types never shown: EFI system, Microsoft reserved,
/// Windows recovery, Linux swap, BIOS boot.
const HIDDEN_TYPES: &[&str] = &[
    "c12a7328-f81f-11d2-ba4b-00a0c93ec93b",
    "e3c9e316-0b5c-4db8-817d-f92df00215ae",
    "de94bba4-06d1-4d40-a16a-bfd50179d6ac",
    "0657fd6d-a4ab-43c4-84e5-0933c84b4f4f",
    "21686148-6449-6e6f-744e-656564454649",
];

#[derive(Debug, Clone, PartialEq)]
pub struct Volume {
    /// the name Mac OS shows (unique, at most 27 characters, no colons)
    pub name: String,
    pub dev: String,
    pub fs: String,
    pub mountpoint: PathBuf,
    pub readonly: bool,
    pub removable: bool,
}

impl Volume {
    /// What Mac OS shows it as (os/pcdisks/pcdisks.c): 'p' a disk in the
    /// PC, 'u' a USB stick or card, 'n' a network share, 'h' Linux Home.
    pub fn kind(&self) -> char {
        match self {
            v if v.dev.is_empty() => 'h',
            v if v.dev.starts_with("//") => 'n',
            v if v.removable => 'u',
            _ => 'p',
        }
    }
}

/// udev's properties for a block device (/run/udev/data/bMAJ:MIN).
fn udev_props(udev: &Path, sysfs_dev: &Path) -> BTreeMap<String, String> {
    let mut m = BTreeMap::new();
    let Ok(majmin) = fs::read_to_string(sysfs_dev.join("dev")) else { return m };
    let Ok(text) = fs::read_to_string(udev.join(format!("b{}", majmin.trim()))) else { return m };
    for line in text.lines() {
        if let Some(kv) = line.strip_prefix("E:") {
            if let Some((k, v)) = kv.split_once('=') {
                m.insert(k.to_string(), v.to_string());
            }
        }
    }
    m
}

/// Whether udev is still looking at a device that came just now (it writes
/// its file last). Offered before that, a stick would be on the desktop
/// under its maker's name first, and under its own a moment later.
fn udev_pending(udev: &Path, sysfs_dev: &Path) -> bool {
    let Ok(majmin) = fs::read_to_string(sysfs_dev.join("dev")) else { return false };
    udev.is_dir() && !udev.join(format!("b{}", majmin.trim())).exists()
}

/// Tries to mount what the PC could not read before: three, then none until
/// the disk is plugged in again or holds something else. Each try makes
/// udev report a change, which would lead to the next one for ever.
#[derive(Default)]
struct Failures(BTreeMap<String, u32>);

impl Failures {
    /// What tells this disk, with what is on it, from another one that
    /// gets the same name (the kernel numbers disks as they come).
    fn key(sysfs: &Path, v: &Volume) -> String {
        let at = fs::canonicalize(sysfs.join("class/block").join(&v.dev)).unwrap_or_default();
        let read = |p: PathBuf| fs::read_to_string(p).map(|s| s.trim().to_string()).ok();
        let seq = read(at.join("diskseq")).or_else(|| read(at.parent()?.join("diskseq"))).unwrap_or_default();
        format!("{} {seq} {} {} {}", v.dev, v.fs, read(at.join("size")).unwrap_or_default(), v.name)
    }
    fn hopeless(&self, key: &str) -> bool {
        self.0.get(key).is_some_and(|n| *n >= 3)
    }
    fn failed(&mut self, key: String) {
        if self.0.len() > 100 {
            self.0.clear();
        }
        *self.0.entry(key).or_insert(0) += 1;
    }
}

/// udev's \x20-style escapes in ID_FS_LABEL_ENC.
fn unescape(s: &str) -> String {
    let b = s.as_bytes();
    let mut out = Vec::new();
    let mut i = 0;
    while i < b.len() {
        if b[i] == b'\\' && i + 3 < b.len() && b[i + 1] == b'x' {
            if let Ok(v) = u8::from_str_radix(&s[i + 2..i + 4], 16) {
                out.push(v);
                i += 4;
                continue;
            }
        }
        out.push(b[i]);
        i += 1;
    }
    String::from_utf8_lossy(&out).into_owned()
}

/// The file system from the first sectors, when udev has not said.
fn sniff(head: &[u8]) -> Option<&'static str> {
    if head.len() < 2048 {
        return None;
    }
    if &head[3..11] == b"NTFS    " {
        return Some("ntfs");
    }
    if &head[3..11] == b"EXFAT   " {
        return Some("exfat");
    }
    if &head[82..87] == b"FAT32" || &head[54..59] == b"FAT16" || &head[54..59] == b"FAT12" {
        return Some("vfat");
    }
    if head[1080] == 0x53 && head[1081] == 0xef {
        return Some("ext4");
    }
    None
}

/// A Mac-safe volume name: no colons (the Mac's path separator), at most
/// 27 characters (AFP 2), never empty.
fn mac_name(s: &str) -> String {
    let t: String = s.replace(':', "-").replace('"', "'").chars().filter(|c| !c.is_control()).collect();
    let t = t.trim();
    let t: String = t.chars().take(27).collect();
    if t.trim().is_empty() { "PC Disk".into() } else { t.trim_end().to_string() }
}

fn mounted(proc_mounts: &str) -> Vec<(String, String)> {
    proc_mounts
        .lines()
        .filter_map(|l| {
            let mut f = l.split_whitespace();
            Some((f.next()?.to_string(), f.next()?.replace("\\040", " ")))
        })
        .collect()
}

/// Partitions to offer, before mounting. `dev` is /dev, `udev` is
/// /run/udev/data; all three roots are parameters for tests.
pub fn candidates(sysfs: &Path, dev: &Path, udev: &Path, proc_mounts: &str) -> Vec<Volume> {
    let mounts = mounted(proc_mounts);
    let mut out: Vec<Volume> = Vec::new();
    for disk in crate::disks::list(sysfs) {
        let blk = sysfs.join("block").join(&disk);
        let mut parts: Vec<String> = fs::read_dir(&blk)
            .map(|d| {
                d.flatten()
                    .map(|e| e.file_name().to_string_lossy().into_owned())
                    .filter(|n| n.starts_with(&disk) && n.len() > disk.len())
                    .collect()
            })
            .unwrap_or_default();
        parts.sort();
        if parts.is_empty() {
            parts.push(disk.clone()); // a file system filling the disk
        }
        // EncoreOS's own disk (its system or data is mounted from it) and
        // disks mounted by anything else are left alone.
        let busy = parts.iter().chain(std::iter::once(&disk)).any(|p| {
            let node = format!("/dev/{p}");
            mounts.iter().any(|(src, at)| src == &node && !at.starts_with(MOUNT_ROOT))
        });
        if busy {
            continue;
        }
        let removable = fs::read_to_string(blk.join("removable")).is_ok_and(|s| s.trim() == "1")
            || fs::canonicalize(&blk).is_ok_and(|p| p.to_string_lossy().contains("/usb"));
        let model = fs::read_to_string(blk.join("device/model")).unwrap_or_default().trim().to_string();
        for p in parts {
            let sys = if p == disk { blk.clone() } else { blk.join(&p) };
            if udev_pending(udev, &sys) {
                continue; // it says when it is done
            }
            let props = udev_props(udev, &sys);
            if props.get("ID_PART_ENTRY_TYPE").is_some_and(|t| HIDDEN_TYPES.contains(&t.to_lowercase().as_str())) {
                continue;
            }
            // read only when udev does not know what is on it
            let begin = || {
                let mut head = vec![0u8; 4096];
                fs::File::open(dev.join(&p)).and_then(|mut f| std::io::Read::read_exact(&mut f, &mut head)).ok().map(|_| head)
            };
            let fs_type = match props.get("ID_FS_TYPE").map(String::as_str) {
                Some("ntfs") | Some("ntfs3") => "ntfs",
                Some("exfat") => "exfat",
                Some("vfat") => "vfat",
                Some("ext2") | Some("ext3") | Some("ext4") => "ext4",
                Some(_) => continue,
                None => match begin().and_then(|h| sniff(&h)) {
                    Some(f) => f,
                    None => continue,
                },
            };
            let label = props
                .get("ID_FS_LABEL_ENC")
                .map(|l| unescape(l))
                .or_else(|| props.get("ID_FS_LABEL").cloned())
                .unwrap_or_default();
            if label == "ENCOREOS-DATA" || label.starts_with("ENCOREOS") {
                continue;
            }
            // a small FAT partition with no label is almost always a
            // firmware or boot partition on an MBR disk
            let size_mb = fs::read_to_string(sys.join("size"))
                .ok()
                .and_then(|s| s.trim().parse::<u64>().ok())
                .unwrap_or(0)
                / 2048;
            if fs_type == "vfat" && label.is_empty() && size_mb < 1024 && !removable {
                continue;
            }
            let name = if !label.is_empty() {
                label
            } else if fs_type == "ntfs" {
                "Windows".to_string()
            } else if !model.is_empty() {
                model.clone()
            } else {
                "PC Disk".to_string()
            };
            out.push(Volume {
                name: mac_name(&name),
                dev: p.clone(),
                fs: fs_type.into(),
                mountpoint: Path::new(MOUNT_ROOT).join(&p),
                readonly: false,
                removable,
            });
        }
    }
    // unique names: "Windows", "Windows 2", ...
    let mut seen: BTreeMap<String, u32> = BTreeMap::new();
    for v in &mut out {
        let n = seen.entry(v.name.to_lowercase()).or_insert(0);
        *n += 1;
        if *n > 1 {
            let suffix = format!(" {n}");
            let base: String = v.name.chars().take(27 - suffix.len()).collect();
            v.name = format!("{}{suffix}", base.trim_end());
        }
    }
    out
}

/// Mounts a volume for the Linux user that serves it, read-only when a
/// read-write mount is refused (a hibernated Windows, a damaged disk).
fn mount(v: &mut Volume, uid: u32, gid: u32) -> bool {
    let _ = fs::create_dir_all(&v.mountpoint);
    let src = format!("/dev/{}", v.dev);
    let owner = format!("uid={uid},gid={gid}");
    let attempts: Vec<(&str, String)> = match v.fs.as_str() {
        // ntfs3 refuses to write to a volume Windows left hibernated or
        // dirty; then it is mounted read-only
        "ntfs" => vec![
            ("ntfs3", format!("{owner},iocharset=utf8,windows_names")),
            ("ntfs3", format!("{owner},iocharset=utf8,ro")),
        ],
        "exfat" => vec![("exfat", format!("{owner},iocharset=utf8,fmask=0022,dmask=0022"))],
        "vfat" => vec![("vfat", format!("{owner},utf8,shortname=mixed,fmask=0022,dmask=0022"))],
        _ => vec![("ext4", String::new()), ("ext4", "ro".into())],
    };
    for (t, opts) in attempts {
        let mut c = Command::new(std::env::var("ENCORED_MOUNT").unwrap_or_else(|_| "mount".into()));
        c.args(["-t", t]);
        if !opts.is_empty() {
            c.args(["-o", &opts]);
        }
        if c.arg(&src).arg(&v.mountpoint).status().is_ok_and(|s| s.success()) {
            v.readonly = opts.split(',').any(|o| o == "ro");
            return true;
        }
    }
    let _ = fs::remove_dir(&v.mountpoint); // empty: nothing was mounted
    false
}

/// What Windows, macOS and Linux keep on a disk for themselves: never of use
/// in Mac OS, and harmful to throw away (a paging or hibernation file, the
/// Recycle Bin, restore points). Mac OS does not see them. Only names nobody
/// gives a file of their own, because they are hidden in every folder.
const SYSTEM_FILES: &[&str] = &[
    "$RECYCLE.BIN", "$Recycle.Bin", "RECYCLER", "System Volume Information", "pagefile.sys", "hiberfil.sys",
    "swapfile.sys", "DumpStack.log.tmp", "$WINDOWS.~BT", "$Windows.~WS", "$WinREAgent", "$SysReset", "bootmgr",
    "BOOTNXT", "BOOTSECT.BAK", ".Trashes", ".Spotlight-V100", ".fseventsd", ".DS_Store", ".Trash-1000", "lost+found",
];

/// Folders Mac OS makes on every server volume, hidden from Windows.
const MAC_FOLDERS: &[&str] = &["Network Trash Folder", "TheVolumeSettingsFolder", "Temporary Items", "Icon\r", ".AppleDouble"];

const HIDDEN: u32 = 2;

/// Gives a file or folder Windows' "hidden" attribute: an ioctl on FAT and
/// exFAT, an extended attribute on ntfs3. Nothing to do when it has it.
fn hide_from_windows(path: &Path) -> std::io::Result<()> {
    use std::os::fd::AsRawFd;
    use std::os::unix::ffi::OsStrExt;
    const GET: libc::c_ulong = 0x8004_7210; // FAT_IOCTL_GET_ATTRIBUTES
    const SET: libc::c_ulong = 0x4004_7211; // FAT_IOCTL_SET_ATTRIBUTES
    let f = fs::File::open(path)?;
    let mut attr: u32 = 0;
    // SAFETY: both ioctls take a pointer to a u32, which outlives the call
    if unsafe { libc::ioctl(f.as_raw_fd(), GET as _, &mut attr) } == 0 {
        if attr & HIDDEN == 0 {
            attr |= HIDDEN;
            if unsafe { libc::ioctl(f.as_raw_fd(), SET as _, &attr) } != 0 {
                return Err(std::io::Error::last_os_error());
            }
        }
        return Ok(());
    }
    let c = std::ffi::CString::new(path.as_os_str().as_bytes()).map_err(std::io::Error::other)?;
    let name = c"system.ntfs_attrib";
    let mut b = [0u8; 4];
    // SAFETY: the buffer is as long as said, the strings end in NUL
    if unsafe { libc::getxattr(c.as_ptr(), name.as_ptr(), b.as_mut_ptr().cast(), 4) } != 4 {
        return Err(std::io::Error::last_os_error());
    }
    attr = u32::from_le_bytes(b);
    if attr & HIDDEN == 0 {
        b = (attr | HIDDEN).to_le_bytes();
        if unsafe { libc::setxattr(c.as_ptr(), name.as_ptr(), b.as_ptr().cast(), 4, 0) } != 0 {
            return Err(std::io::Error::last_os_error());
        }
    }
    Ok(())
}

/// The Finder's own folders do not show in Linux applications' file dialogs:
/// GTK and Qt leave out what a folder's ".hidden" lists. Made once and only
/// where there is nothing of that name, not even a link: the folder is the
/// Linux user's, and this runs as root.
fn hide_from_linux(home: &Path) {
    use std::io::Write;
    use std::os::unix::fs::MetadataExt;
    let Ok(mut f) = fs::OpenOptions::new().write(true).create_new(true).open(home.join(".hidden")) else { return };
    let _ = writeln!(f, "Network Trash Folder\nTheVolumeSettingsFolder\nTemporary Items");
    if let Ok(m) = fs::metadata(home) {
        let _ = std::os::unix::fs::fchown(&f, Some(m.uid()), Some(m.gid()));
    }
}

/// The Mac's helper folders at the top of a Windows file system.
fn tidy(v: &Volume) {
    if v.readonly || !matches!(v.fs.as_str(), "vfat" | "exfat" | "ntfs") {
        return;
    }
    let trash = format!(".Trash-{}", linux_ids().0);        // trash.rs
    for n in MAC_FOLDERS.iter().copied().chain([trash.as_str()]) {
        let p = v.mountpoint.join(n);
        if p.exists() {
            let _ = hide_from_windows(&p);
        }
    }
}

/// netatalk's configuration for these volumes: guest access as the Linux
/// user, loopback only. Metadata (Finder info, resource forks) goes in
/// extended attributes where the file system has them, and in a hidden
/// .AppleDouble folder in each folder on FAT and exFAT (netatalk makes it;
/// os/buildroot/patches/netatalk hides it from Windows).
/// The disk's name is given as "volume name", quoted, and "$" doubled:
/// netatalk makes section names lower case ("linux home" on the desktop),
/// takes "#" and ";" as comments and "$v" as a variable. Files whose name begins with a dot are there for
/// programs and invisible in the Finder.
pub fn afp_conf(vols: &[Volume], guest: &str, cnid: &Path, kinds: &Path) -> String {
    let mut s = format!(
        "; Written by encored: the PC's disks for Mac OS (pcdisks.rs)\n\
         [Global]\n\
         hostname = EncoreOS PC\n\
         afp listen = 127.0.0.1\n\
         uam list = uams_guest.so\n\
         guest account = {guest}\n\
         vol dbpath = {}/$v\n\
         log file = /var/log/encoreos-afp.log\n\
         log level = default:warn\n\
         extmap file = {}\n",
        cnid.display(), kinds.display()
    );
    for (i, v) in vols.iter().enumerate() {
        let ea = if matches!(v.fs.as_str(), "vfat" | "exfat") { "ad" } else { "auto" };
        s.push_str(&format!(
            "\n[disk {i}]\nvolume name = \"{0}\"\npath = {1}\ninvisible dots = yes\nea = {ea}\nread only = {2}\nconvert appledouble = no\nmac text = yes\nveto files = /{3}/\n",
            v.name.replace('$', "$$"),
            v.mountpoint.display(),
            if v.readonly { "yes" } else { "no" },
            SYSTEM_FILES.join("/")
        ));
    }
    s
}

pub fn linux_ids() -> (u32, u32) {
    let text = fs::read_to_string("/etc/passwd").unwrap_or_default();
    for l in text.lines() {
        let f: Vec<&str> = l.split(':').collect();
        if f.len() > 3 && f[0] == "linux" {
            return (f[2].parse().unwrap_or(65534), f[3].parse().unwrap_or(65534));
        }
    }
    (65534, 65534)
}

/// The person put away a removable disk's volume in the Finder (dragged
/// it to the Trash): the PC lets go of the disk and powers it down, as a
/// Mac ejects a disk, so it can be pulled out at once. Only when it is that
/// disk's one volume on the Mac; a disk with several stays as it is.
/// Returns the disk that was let go ("sdb").
pub fn eject(sysfs: &Path, name: &str, vols: &[Volume], proc_mounts: &str) -> Result<String, String> {
    let v = vols.iter().find(|v| v.name == name).ok_or("no such disk")?;
    if !v.removable {
        return Err("not a removable disk".into());
    }
    // the whole disk the volume is on (sdb for sdb1; sdb for sdb itself)
    let disk = crate::disks::list(sysfs).into_iter()
        .find(|d| v.dev == *d || (v.dev.starts_with(d.as_str()) && sysfs.join("block").join(d).join(&v.dev).is_dir()))
        .ok_or("no such disk")?;
    let on_disk: Vec<&Volume> = vols.iter().filter(|o| o.dev == disk || o.dev.starts_with(disk.as_str()) && o.dev != disk
        && sysfs.join("block").join(&disk).join(&o.dev).is_dir()).collect();
    if on_disk.len() > 1 {
        return Err("the disk has other volumes".into());
    }
    for (src, at) in mounted(proc_mounts) {
        if src.starts_with(&format!("/dev/{disk}")) && at.starts_with(MOUNT_ROOT) {
            let ok = Command::new("umount").arg(&at).status().is_ok_and(|s| s.success());
            if !ok {
                return Err("a program on the PC is still using the disk".into());
            }
            let _ = fs::remove_dir(&at);
        }
    }
    // the kernel forgets the device (what udisks' power-off does first);
    // USB sticks stop, and the slot is free until something is plugged in
    fs::write(sysfs.join("block").join(&disk).join("device/delete"), "1\n").map_err(|e| e.to_string())?;
    Ok(disk)
}

/// The Linux applications' files as the disk "Linux Home" ("Show my Linux
/// home folder as a disk"), once there is a Linux system to have some.
fn linux_home(on: bool, state_dir: &Path, served: &[Volume]) -> Option<Volume> {
    let home = std::env::var_os("ENCORED_LINUX_HOME").map(PathBuf::from).unwrap_or_else(|| state_dir.join("linux-home"));
    let system = std::env::var_os("ENCOREOS_LINUX_SYSTEM").map(PathBuf::from).unwrap_or_else(|| state_dir.join("linux-system"));
    if !on || !home.is_dir() || !system.is_dir() {
        return None;
    }
    let mut name = "Linux Home".to_string();
    while served.iter().any(|s| s.name.eq_ignore_ascii_case(&name)) {
        name.push('+');
    }
    hide_from_linux(&home);
    Some(Volume { name, dev: String::new(), fs: "ext4".into(), mountpoint: home, readonly: false, removable: false })
}

/// Whether a program listens on this TCP port, from /proc/net/tcp. Asking
/// by connecting would start a session in netatalk every few seconds.
fn listens(table: &str, port: u16) -> bool {
    listener(table, port).is_some()
}

/// The inode of the socket that listens there, another one each time the
/// program is started.
fn listener(table: &str, port: u16) -> Option<&str> {
    table.lines().skip(1).find_map(|l| {
        let f: Vec<&str> = l.split_whitespace().collect();
        (f.len() > 3 && f[3] == "0A" && f[1].ends_with(&format!(":{port:04X}"))).then(|| f.get(9).copied().unwrap_or("0"))
    })
}

/// Whether Mac OS has disks from netatalk.
pub fn mac_is_connected() -> bool {
    connected(&fs::read_to_string("/proc/net/tcp").unwrap_or_default(), 548)
}

fn connected(table: &str, port: u16) -> bool {
    table.lines().skip(1).any(|l| {
        let f: Vec<&str> = l.split_whitespace().collect();
        f.len() > 3 && f[3] == "01" && f[1].ends_with(&format!(":{port:04X}"))
    })
}

/// Which start of netatalk this is: when it is another and disks are gone
/// from Mac OS, the person did not put them away.
pub fn server_start() -> String {
    listener(&fs::read_to_string("/proc/net/tcp").unwrap_or_default(), 548).unwrap_or("0").to_string()
}

/// When netatalk was last told of other volumes.
static TOLD: std::sync::Mutex<Option<std::time::Instant>> = std::sync::Mutex::new(None);

/// Whether netatalk takes connections. Only just after it was told of a
/// change is it given a moment: Mac OS stands still for as long as this
/// takes, and asks every three seconds, also when netatalk does not run.
pub fn server_answers() -> bool {
    let told = TOLD.lock().unwrap_or_else(std::sync::PoisonError::into_inner).take();
    answers(told.is_some_and(|t| t.elapsed() < std::time::Duration::from_secs(2)), || {
        listens(&fs::read_to_string("/proc/net/tcp").unwrap_or_default(), 548)
    })
}

fn answers(wait: bool, up: impl Fn() -> bool) -> bool {
    up() || wait && {
        std::thread::sleep(std::time::Duration::from_millis(100));
        up()
    }
}

/// Brings mounts and the AFP server in line with the PC's disks (or with
/// none, when "Show the PC's disks" is off), and returns what is served.
pub fn refresh(sysfs: &Path, enabled: bool, home: bool, state_dir: &Path) -> Vec<Volume> {
    let proc_mounts = fs::read_to_string("/proc/mounts").unwrap_or_default();
    // the partitions are looked at again only when a disk came, went or
    // changed; Mac OS asks every few seconds (hotplug.rs)
    static LOOK: crate::hotplug::Kept<Vec<Volume>> = crate::hotplug::Kept::new();
    let (want, new) = if enabled {
        LOOK.get(&proc_mounts, || candidates(sysfs, Path::new("/dev"), Path::new("/run/udev/data"), &proc_mounts))
    } else {
        (Vec::new(), true)
    };
    let ours: Vec<String> = mounted(&proc_mounts)
        .into_iter()
        .filter(|(_, at)| at.starts_with(&format!("{MOUNT_ROOT}/")))
        .map(|(_, at)| at)
        .collect();
    // gone or no longer wanted: unmount (lazily: a Mac still holding a
    // file open must not keep a pulled USB stick mounted)
    for at in &ours {
        if !want.iter().any(|v| v.mountpoint.to_string_lossy() == *at) {
            let _ = Command::new("umount").args(["-l", at]).status();
            let _ = fs::remove_dir(at);
        }
    }
    let (uid, gid) = linux_ids();
    static FAILURES: std::sync::Mutex<Failures> = std::sync::Mutex::new(Failures(BTreeMap::new()));
    let mut failures = FAILURES.lock().unwrap_or_else(std::sync::PoisonError::into_inner);
    let mut served = Vec::new();
    for mut v in want {
        let at = v.mountpoint.to_string_lossy().into_owned();
        if ours.contains(&at) {
            v.readonly = proc_mounts.lines().any(|l| {
                let f: Vec<&str> = l.split_whitespace().collect();
                f.len() > 3 && f[1] == at && f[3].split(',').any(|o| o == "ro")
            });
            tidy(&v);
            served.push(v);
        } else if new {
            let key = Failures::key(sysfs, &v);
            if failures.hopeless(&key) {
                continue;
            }
            if mount(&mut v, uid, gid) {
                served.push(v);
            } else {
                failures.failed(key);
            }
        }
    }
    // network shares the person connected (netshares.rs), served the same way
    let mut net = crate::netshares::served(state_dir);
    for v in &mut net {
        while served.iter().any(|s: &Volume| s.name == v.name) {
            v.name.push('+');
        }
    }
    served.extend(net);
    // the Software Library's Downloads folder, once something was downloaded
    let dl = crate::library::downloads_dir(state_dir);
    if dl.is_dir() {
        served.push(Volume { name: "Downloads".into(), dev: String::new(), fs: "ext4".into(),
                             mountpoint: dl, readonly: false, removable: false });
    }
    if let Some(v) = linux_home(home, state_dir, &served) {
        served.push(v);
    }
    // kinds of documents (kinds.rs): looked at again when a Linux app came
    // or went, which changes its folder's date
    static KINDS: crate::hotplug::Kept<String> = crate::hotplug::Kept::new();
    let dirs = crate::linuxwin::app_dirs();
    let dates: String = dirs.iter().map(|d| format!("{:?};", fs::metadata(d.join("applications")).and_then(|m| m.modified()).ok())).collect();
    let (kinds, _) = KINDS.get(&dates, || crate::kinds::extension_map(&crate::linuxwin::entries(&dirs)));
    let kinds_path = Path::new(MOUNT_ROOT).join("extmap.conf");
    let conf = afp_conf(&served, "linux", &state_dir.join("afp-cnid"), &kinds_path);
    let path = Path::new(MOUNT_ROOT).join("afp.conf");
    let same = |p: &Path, s: &str| fs::read_to_string(p).ok().as_deref() == Some(s);
    if !same(&path, &conf) || !same(&kinds_path, &kinds) {
        let _ = fs::create_dir_all(MOUNT_ROOT);
        let _ = fs::write(&kinds_path, &kinds);
        let _ = fs::create_dir_all(state_dir.join("afp-cnid"));
        if fs::write(&path, &conf).is_ok() {
            // netatalk re-reads its volumes on reload; started on first use
            let _ = Command::new("systemctl").args(["reload-or-restart", "encoreos-afp.service"]).status();
            *TOLD.lock().unwrap_or_else(std::sync::PoisonError::into_inner) = Some(std::time::Instant::now());
        }
    }
    served
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tmp(n: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("encored-pc-{n}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        fs::create_dir_all(&d).unwrap();
        d
    }

    #[test]
    fn waits_for_the_server_only_after_a_change() {
        let n = std::cell::Cell::new(0);
        let second = || { n.set(n.get() + 1); n.get() == 2 };
        assert!(!answers(false, second));
        assert_eq!(n.get(), 1);                     // asked once, no wait
        assert!(answers(true, second));
        assert!(answers(true, || true));
    }

    /// A disk with partitions in a fake sysfs, /dev and udev database.
    fn part(root: &Path, disk: &str, p: &str, majmin: &str, props: &[(&str, &str)], head: Option<&[u8]>) {
        let d = root.join("sys/block").join(disk).join(p);
        fs::create_dir_all(&d).unwrap();
        fs::write(d.join("dev"), format!("{majmin}\n")).unwrap();
        fs::write(d.join("size"), "209715200\n").unwrap();
        fs::create_dir_all(root.join("udev")).unwrap();
        let mut text = String::new();
        for (k, v) in props {
            text.push_str(&format!("E:{k}={v}\n"));
        }
        fs::write(root.join("udev").join(format!("b{majmin}")), text).unwrap();
        fs::create_dir_all(root.join("dev")).unwrap();
        let mut h = vec![0u8; 4096];
        if let Some(src) = head {
            h[..src.len()].copy_from_slice(src);
        }
        fs::write(root.join("dev").join(p), h).unwrap();
    }

    #[test]
    fn offers_the_right_partitions() {
        let r = tmp("offer");
        // a Windows laptop disk: EFI, reserved, Windows, recovery, data
        part(&r, "nvme0n1", "nvme0n1p1", "259:1", &[("ID_FS_TYPE", "vfat"),
            ("ID_PART_ENTRY_TYPE", "C12A7328-F81F-11D2-BA4B-00A0C93EC93B")], None);
        part(&r, "nvme0n1", "nvme0n1p2", "259:2", &[("ID_PART_ENTRY_TYPE", "e3c9e316-0b5c-4db8-817d-f92df00215ae")], None);
        part(&r, "nvme0n1", "nvme0n1p3", "259:3", &[("ID_FS_TYPE", "ntfs"), ("ID_FS_LABEL_ENC", "Acer")], None);
        part(&r, "nvme0n1", "nvme0n1p4", "259:4", &[("ID_FS_TYPE", "ntfs"),
            ("ID_PART_ENTRY_TYPE", "de94bba4-06d1-4d40-a16a-bfd50179d6ac")], None);
        part(&r, "nvme0n1", "nvme0n1p5", "259:5", &[("ID_FS_TYPE", "ntfs")], None);
        // a USB stick without udev data: found by its boot sector
        let mut ex = vec![0u8; 16];
        ex[3..11].copy_from_slice(b"EXFAT   ");
        part(&r, "sdb", "sdb1", "8:17", &[], Some(&ex));
        fs::write(r.join("sys/block/sdb/removable"), "1\n").unwrap();
        // the disk EncoreOS runs from is left alone
        part(&r, "sda", "sda1", "8:1", &[("ID_FS_TYPE", "vfat")], None);
        part(&r, "sda", "sda2", "8:2", &[("ID_FS_TYPE", "ext4"), ("ID_FS_LABEL", "ENCOREOS-DATA")], None);
        // a stick udev is still looking at waits
        part(&r, "sdc", "sdc1", "8:33", &[], Some(&ex));
        fs::remove_file(r.join("udev/b8:33")).unwrap();
        let mounts = "/dev/sda2 /var/lib/encoreos ext4 rw 0 0\n";

        let v = candidates(&r.join("sys"), &r.join("dev"), &r.join("udev"), mounts);
        let got: Vec<(&str, &str, &str, bool)> =
            v.iter().map(|v| (v.name.as_str(), v.dev.as_str(), v.fs.as_str(), v.removable)).collect();
        assert_eq!(got, [
            ("Acer", "nvme0n1p3", "ntfs", false),
            ("Windows", "nvme0n1p5", "ntfs", false),
            ("PC Disk", "sdb1", "exfat", true),
        ]);
        assert_eq!(v[2].mountpoint, Path::new("/run/encoreos-pc/sdb1"));
        // putting the stick away lets go of it; internal disks are refused
        fs::create_dir_all(r.join("sys/block/sdb/device")).unwrap();
        assert_eq!(eject(&r.join("sys"), "PC Disk", &v, mounts).as_deref(), Ok("sdb"));
        assert_eq!(fs::read_to_string(r.join("sys/block/sdb/device/delete")).unwrap(), "1\n");
        assert!(eject(&r.join("sys"), "Acer", &v, mounts).is_err());
        assert!(eject(&r.join("sys"), "Nothing", &v, mounts).is_err());
    }

    #[test]
    fn a_disk_that_does_not_mount_is_left_after_three_tries() {
        let r = tmp("fail");
        let d = r.join("class/block/sdc");
        fs::create_dir_all(&d).unwrap();
        fs::write(d.join("diskseq"), "16\n").unwrap();
        let v = Volume { name: "BROKEN".into(), dev: "sdc".into(), fs: "vfat".into(), mountpoint: r.clone(), readonly: false, removable: true };
        let mut f = Failures::default();
        let key = Failures::key(&r, &v);
        for _ in 0..3 {
            assert!(!f.hopeless(&key));
            f.failed(key.clone());
        }
        assert!(f.hopeless(&key));
        // plugged in again, or made anew
        fs::write(d.join("diskseq"), "17\n").unwrap();
        assert!(!f.hopeless(&Failures::key(&r, &v)));
        fs::write(d.join("diskseq"), "16\n").unwrap();
        assert!(!f.hopeless(&Failures::key(&r, &Volume { fs: "exfat".into(), ..v })));
    }

    #[test]
    fn linux_home_is_a_disk_when_there_is_a_linux_system() {
        let d = tmp("home");
        assert_eq!(linux_home(true, &d, &[]), None);
        fs::create_dir_all(d.join("linux-home")).unwrap();
        assert_eq!(linux_home(true, &d, &[]), None);            // made by the image, nothing in it yet
        fs::create_dir_all(d.join("linux-system")).unwrap();
        assert_eq!(linux_home(false, &d, &[]), None);
        let v = linux_home(true, &d, &[]).unwrap();
        assert_eq!((v.name.as_str(), v.mountpoint.clone(), v.kind()), ("Linux Home", d.join("linux-home"), 'h'));
        let hidden = d.join("linux-home/.hidden");
        assert!(fs::read_to_string(&hidden).unwrap().contains("Network Trash Folder\n"));
        // the person's own file stays, and a link is not written through
        fs::remove_file(&hidden).unwrap();
        std::os::unix::fs::symlink(d.join("elsewhere"), &hidden).unwrap();
        assert_eq!(linux_home(true, &d, &[v]).unwrap().name, "Linux Home+");
        assert!(!d.join("elsewhere").exists());
    }

    #[test]
    fn names_are_mac_safe_and_unique() {
        assert_eq!(mac_name("Data: 2024"), "Data- 2024");
        assert_eq!(mac_name("   "), "PC Disk");
        assert_eq!(mac_name("My \"big\" disk"), "My 'big' disk");
        assert_eq!(mac_name("A very long volume name that goes on"), "A very long volume name tha");
        assert_eq!(unescape("My\\x20Stuff"), "My Stuff");
        let r = tmp("dup");
        part(&r, "nvme0n1", "nvme0n1p1", "259:1", &[("ID_FS_TYPE", "ntfs")], None);
        part(&r, "nvme1n1", "nvme1n1p1", "259:9", &[("ID_FS_TYPE", "ntfs")], None);
        let v = candidates(&r.join("sys"), &r.join("dev"), &r.join("udev"), "");
        assert_eq!(v.iter().map(|v| v.name.as_str()).collect::<Vec<_>>(), ["Windows", "Windows 2"]);
    }

    #[test]
    fn a_listening_port_is_seen() {
        let t = "  sl  local_address rem_address   st\n   0: 0100007F:0224 00000000:0000 0A 0:0\n   1: 0100007F:0050 0100007F:9C40 01 0:0\n";
        let u = "  sl  local_address rem_address   st\n   0: 0100007F:0224 00000000:0000 0A 00000000:00000000 00:00000000 00000000     0        0 52071 1 0\n";
        assert_eq!(listener(u, 548), Some("52071"));
        assert!(connected(t, 80) && !connected(t, 548));
        assert!(listens(t, 548) && !listens(t, 80) && !listens("", 548));
    }

    #[test]
    fn afp_configuration() {
        let v = vec![
            Volume { name: "Acer".into(), dev: "nvme0n1p3".into(), fs: "ntfs".into(),
                     mountpoint: "/run/encoreos-pc/nvme0n1p3".into(), readonly: true, removable: false },
            Volume { name: "STICK [1] $v; #2".into(), dev: "sdb1".into(), fs: "exfat".into(),
                     mountpoint: "/run/encoreos-pc/sdb1".into(), readonly: false, removable: true },
        ];
        let c = afp_conf(&v, "linux", Path::new("/var/lib/encoreos/afp-cnid"), Path::new("/run/k.conf"));
        assert!(c.contains("extmap file = /run/k.conf\n\n[disk 0]") && c.contains("afp listen = 127.0.0.1\n") && c.contains("guest account = linux\n"));
        assert!(c.contains("volume name = \"Acer\"\npath = /run/encoreos-pc/nvme0n1p3\ninvisible dots = yes\nea = auto\nread only = yes\n"));
        assert!(c.contains("volume name = \"STICK [1] $$v; #2\"\npath = /run/encoreos-pc/sdb1\ninvisible dots = yes\nea = ad\nread only = no\n"));
    }
}
