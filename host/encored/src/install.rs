// SPDX-License-Identifier: GPL-2.0-or-later
//! Install EncoreOS from inside the live Mac OS (os/installer,
//! docs/design/live-session.md). The person chooses the disk in Mac OS;
//! encored only asks Setup (tools/encoreos/setup.py) what is possible and
//! has it write the plan. Nothing touches a disk here: the session applies
//! the plan once Mac OS has stopped, with EncoreOS Setup showing the
//! progress, because the Mac OS disk being copied must not be in use and
//! the PC's partitions that PC Disks shares must be let go first.

use crate::within::Within;
use std::path::Path;

use crate::linuxwin::pytool;

/// The session writes `live` in its run directory on a start that is not an
/// installed EncoreOS (memory, or a live system kept on the stick).
pub fn is_live(run: &Path) -> bool {
    run.join("live").exists()
}

fn not_live() -> (String, String) {
    ("installed".into(), "EncoreOS is already installed on this computer.".into())
}

fn lines(out: &std::process::Output) -> Vec<String> {
    String::from_utf8_lossy(&out.stdout).lines().filter(|l| !l.is_empty()).map(String::from).collect()
}

/// Setup's last word when it refuses: its "failed ..." line.
fn failure(out: &std::process::Output, fallback: &str) -> (String, String) {
    let text = String::from_utf8_lossy(&out.stdout);
    let msg = text.lines().rev().find_map(|l| l.strip_prefix("failed ")).unwrap_or(fallback);
    ("failed".into(), msg.to_string())
}

pub fn disks(run: &Path) -> Result<Vec<String>, (String, String)> {
    if !is_live(run) {
        return Ok(Vec::new());
    }
    let out = pytool("encoreos.setup", &["probe", "--lines"]).output_within(120)
        .map_err(|e| ("failed".to_string(), e.to_string()))?;
    if !out.status.success() {
        return Err(failure(&out, "The disks could not be looked at."));
    }
    Ok(lines(&out))
}

pub fn plan(run: &Path, disk: &str, mode: &str, serial: &str, size: &str, mac_gb: u64, name: &str)
    -> Result<Vec<String>, (String, String)> {
    if !is_live(run) {
        return Err(not_live());
    }
    // only what the Mac app offers; Advanced stays in Setup at startup,
    // where partitions can be deleted with the PC's disks let go
    if !matches!(mode, "free" | "replace" | "erase") {
        return Err(("bad-args".into(), "mode must be free, replace or erase".into()));
    }
    if !disk.starts_with("/dev/") || disk.contains("..") || size.parse::<u64>().is_err() || mac_gb > 2048 {
        return Err(("bad-args".into(), "not a disk Setup listed".into()));
    }
    std::fs::create_dir_all(run).map_err(|e| ("failed".to_string(), e.to_string()))?;
    let file = run.join("install-plan.json");
    let _ = std::fs::remove_file(&file);
    let _ = std::fs::remove_file(run.join("after-mac"));
    let file_s = file.to_string_lossy().to_string();
    let mac = mac_gb.to_string();
    let mut args = vec!["plan", disk, mode, "--serial", serial, "--size", size, "--out", &file_s];
    if mac_gb > 0 {
        args.extend(["--mac-gb", &mac]);
    }
    let name: String = name.chars().filter(|c| !c.is_control()).take(63).collect();
    if !name.trim().is_empty() {
        args.extend(["--name", &name]);
    }
    let out = pytool("encoreos.setup", &args).output_within(120).map_err(|e| ("failed".to_string(), e.to_string()))?;
    if !out.status.success() || !file.exists() {
        let _ = std::fs::remove_file(&file);
        // Setup's reason goes to the person as a line (the Bridge keeps
        // only an error's code, and this one has words worth showing)
        let (_, why) = failure(&out, "The plan for this disk could not be made.");
        return Ok(vec![format!("failed\t{}", why.replace('\t', " "))]);
    }
    Ok(lines(&out))
}

/// After Mac OS stops, the session installs (after-mac = "install").
pub fn schedule(run: &Path) -> Result<(), (String, String)> {
    if !is_live(run) {
        return Err(not_live());
    }
    if !run.join("install-plan.json").exists() {
        return Err(("no-plan".into(), "Choose where to install EncoreOS first.".into()));
    }
    std::fs::write(run.join("after-mac"), "install").map_err(|e| ("failed".to_string(), e.to_string()))
}

pub fn cancel(run: &Path) {
    if std::fs::read_to_string(run.join("after-mac")).map(|s| s == "install").unwrap_or(false) {
        let _ = std::fs::remove_file(run.join("after-mac"));
    }
    let _ = std::fs::remove_file(run.join("install-plan.json"));
}
