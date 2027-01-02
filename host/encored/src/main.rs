// SPDX-License-Identifier: GPL-2.0-or-later
//! encored: the host side of the Encore Bridge (docs/design/system-apps.md).
//!
//! Mac OS 9 programs (control panels, the installer, Repertoire...) call a
//! fixed, versioned set of host methods defined in `bridge/schema.toml`.
//! Messages are length-prefixed CBOR maps over virtio-vsock (or a Unix
//! socket while developing and in tests). The guest never gets a shell:
//! only the methods in the dispatch table exist.
//!
//!   encored --vsock PORT        listen for the guest on virtio-vsock
//!   encored --unix PATH         listen on a Unix socket (development)
//!   ENCORED_STATE=DIR           where host-side settings are kept
//!   ENCORED_PC=1                this is the PC's own encored (encored.service): it
//!                               may set the clock and the firewall
//!                               (default $XDG_STATE_HOME/encoreos)

mod backstage;
mod boot;
mod brightkeys;
mod bridge;
mod ddc;
mod disks;
mod documents;
mod filedialog;
mod firewall;
mod hardware;
mod hotplug;
mod infinitehd;
mod install;
mod inuse;
mod library;
mod pcdisks;
mod realhw;
mod report;
mod picture;
mod power;
mod programs;
mod linuxroot;
mod linuxwin;
mod modem;
mod netshares;
mod network;
mod pads;
mod wsd;
mod services;
mod timezone;
mod bluetooth;
mod kinds;
mod lpd;
mod macshare;
mod sound;
mod style;
mod term;
mod trash;
mod appmenu;
mod appsettings;
mod changes;
mod wifi;
mod within;

use std::io::{Read, Write};
use std::path::PathBuf;
use std::sync::{Arc, Mutex};

fn serve<S: Read + Write>(mut stream: S, state: Arc<Mutex<services::State>>) {
    // ENCORED_TRACE: every call, for finding out what a program does
    let trace = std::env::var_os("ENCORED_TRACE").is_some();
    let mut first = true;
    loop {
        let msg = match bridge::read_message(&mut stream) {
            Ok(Some(m)) => m,
            Ok(None) => return, // the guest closed the connection
            Err(e) => {
                eprintln!("encored: bad message: {e}");
                return;
            }
        };
        if std::mem::take(&mut first) {
            state.lock().unwrap().mac_started();
        }
        let reply = {
            let mut st = state.lock().unwrap();
            let began = std::time::Instant::now();
            let reply = services::dispatch_safely(&mut st, &msg);
            // Mac OS waits while a call is answered, with every program on
            // it: a slow one is worth knowing about
            let took = began.elapsed().as_millis();
            if took >= 250 || trace {
                let method = bridge::get(&msg, "method").and_then(|v| v.as_text()).unwrap_or("?");
                eprintln!("encored: {method} took {took} ms");
            }
            reply
        };
        if let Err(e) = bridge::write_message(&mut stream, &reply) {
            eprintln!("encored: write failed: {e}");
            return;
        }
    }
}

/// Whether encored runs as the PC's own service, and not in a test or for
/// development: only then may it set the clock and the firewall and listen
/// to the PC's keyboards and disks. encored.service says so. (Until
/// 2027-01-01 this was told from ENCORED_STATE being unset, which the
/// service sets too, so the image did none of it.)
pub fn is_the_pc() -> bool {
    std::env::var_os("ENCORED_PC").is_some()
}

fn state_dir() -> PathBuf {
    if let Some(d) = std::env::var_os("ENCORED_STATE") {
        return PathBuf::from(d);
    }
    let base = std::env::var_os("XDG_STATE_HOME")
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from(std::env::var_os("HOME").unwrap_or_default()).join(".local/state"));
    base.join("encoreos")
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.get(1).is_some_and(|a| a == "--pci-args") {
        // the session, before it starts macrt
        let s = services::State::load(state_dir());
        for a in realhw::pci_args(&s.dir_path(), &s.sysfs, &s.run) {
            println!("{a}");
        }
        return;
    }
    let state = Arc::new(Mutex::new(services::State::load(state_dir())));
    // Lid, power button, profile and charge limit as last saved.
    state.lock().unwrap().apply_power(true);
    state.lock().unwrap().apply_time(false);
    state.lock().unwrap().apply_firewall();
    state.lock().unwrap().look_at_monitors();
    // the daily start time: its alarm is good for once, so it is looked at
    // again every quarter of an hour
    {
        let st = state.clone();
        std::thread::spawn(move || loop {
            std::thread::sleep(std::time::Duration::from_secs(900));
            let (settings, sysfs) = { let s = st.lock().unwrap(); (s.settings.clone(), s.sysfs.clone()) };
            power::arm_start(&settings, &sysfs);
        });
    }
    {
        let s = state.lock().unwrap();
        if let Err(e) = pads::restore_mappings(&s.run, &s.dir_path()) {
            eprintln!("encored: controller mappings: {e}");
        }
    }
    // read once, and Mac OS stands still for an answer: before it asks
    std::thread::spawn(|| programs::all().len());
    linuxroot::start(state.lock().unwrap().linux.asks.clone());
    changes::start(state.lock().unwrap().linux.changes.clone());
    appmenu::start(state.lock().unwrap().linux.menus.clone());
    filedialog::start(state.lock().unwrap().linux.choices.clone());
    lpd::start(&state.lock().unwrap().run);
    macshare::start();
    // airplane mode stays on over a restart
    {
        let s = state.lock().unwrap();
        network::keep_airplane(&s.sysfs, &s.dir_path());
    }
    // devices Mac OS was given follow the plug
    {
        let s = state.lock().unwrap();
        let (dir, sysfs, run) = (s.dir_path(), s.sysfs.clone(), s.run.clone());
        std::thread::spawn(move || loop {
            std::thread::sleep(std::time::Duration::from_secs(2));
            realhw::apply(&dir, &sysfs, &run);
        });
    }
    // the PC's disks are looked at when udev says that they changed
    hotplug::spawn();
    inuse::spawn();
    // a laptop's brightness keys move the backlight
    brightkeys::spawn(state.lock().unwrap().sysfs.clone());
    // Infinite HD: carry on with a download that a restart interrupted
    {
        let st = state.lock().unwrap();
        if st.settings.get("disks-infinite-hd").map(String::as_str) == Some("1") {
            infinitehd::apply(&st.dir_path(), true);
        }
    }
    match args.get(1).map(String::as_str) {
        Some("--unix") if args.len() > 2 => {
            let path = &args[2];
            let _ = std::fs::remove_file(path);
            let listener = std::os::unix::net::UnixListener::bind(path).expect("bind");
            eprintln!("encored: listening on {path}");
            for conn in listener.incoming().flatten() {
                let st = state.clone();
                std::thread::spawn(move || serve(conn, st));
            }
        }
        Some("--vsock") if args.len() > 2 => {
            let port: u32 = args[2].parse().expect("port");
            let listener = vsock::VsockListener::bind(&vsock::VsockAddr::new(vsock::VMADDR_CID_ANY, port))
                .expect("bind vsock");
            eprintln!("encored: listening on vsock port {port}");
            for conn in listener.incoming().flatten() {
                let st = state.clone();
                std::thread::spawn(move || serve(conn, st));
            }
        }
        _ => {
            eprintln!("usage: encored --vsock PORT | --unix PATH");
            std::process::exit(2);
        }
    }
}
