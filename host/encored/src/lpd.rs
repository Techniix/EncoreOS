// SPDX-License-Identifier: GPL-2.0-or-later
//! Printing from Mac OS 9 on the PC's printers.
//!
//! Mac OS 9's LaserWriter 8 prints PostScript to an "LPR" printer at an
//! Internet address: in Desktop Printer Utility, Printer (LPR), address
//! 10.0.2.2 (the PC, through macrt's network). This is the other end, an
//! LPD server (RFC 1179) on the loopback address only, which hands each
//! job to CUPS (`lp`). CUPS prints on any printer it knows or finds on the
//! network (IPP Everywhere, AirPrint).
//!
//! CUPS's own cups-lpd does not work here: LaserWriter 8.7 sends one more
//! zero byte after the control file and its terminator (seen on 9.2.2),
//! which cups-lpd takes for an unknown command and hangs up. Here anything
//! between two subcommands that is not one is skipped. A file must only be
//! acknowledged once its terminating zero has come: answered a byte
//! earlier, LaserWriter sent the control file again or stopped for good.
//! It also stops for good now and then when the answer comes at once, as
//! it can only here, inside one computer: answers wait ACK_DELAY, about
//! what a printer on a network takes.
//!
//! The queue names a CUPS printer; empty, or a name CUPS does not have
//! ("Printer"), means the default printer, else the first one found.

use crate::within::Within;
use std::io::{BufRead, BufReader, Read, Write};
use std::net::{TcpListener, TcpStream};
use std::process::{Command, Stdio};
use std::time::Duration;

const FILE_MAX: u64 = 2 << 30;
const ACK_DELAY: Duration = Duration::from_millis(50);

fn answer(mut w: &TcpStream, code: u8) -> std::io::Result<()> {
    std::thread::sleep(ACK_DELAY);
    w.write_all(&[code])
}

fn tool(var: &str, default: &str) -> Command {
    let mut c = Command::new(std::env::var(var).unwrap_or_else(|_| default.into()));
    c.env("LC_ALL", "C").stdin(Stdio::null());
    c
}

fn output(var: &str, default: &str, args: &[&str]) -> String {
    tool(var, default).args(args).output_within(10).map(|o| String::from_utf8_lossy(&o.stdout).into_owned()).unwrap_or_default()
}

/// Which CUPS printer a queue name means: `known` is `lpstat -e` (set-up
/// and found printers), `default` is `lpstat -d`.
fn printer_for(queue: &str, known: &str, default: &str) -> Option<String> {
    let names: Vec<&str> = known.lines().map(str::trim).filter(|l| !l.is_empty()).collect();
    if let Some(n) = names.iter().find(|n| n.eq_ignore_ascii_case(queue)) {
        return Some(n.to_string());
    }
    if let Some(d) = default.trim().strip_prefix("system default destination: ") {
        return Some(d.trim().to_string());
    }
    names.first().map(|n| n.to_string())
}

/// More than these are an office's, and not all wanted on a desktop.
const DESKTOP_MAX: usize = 6;

fn for_desktop(known: &str, default: &str) -> Vec<String> {
    let Some(first) = printer_for("", known, default) else { return Vec::new() };
    let others: Vec<String> = known.lines().map(str::trim).filter(|l| !l.is_empty() && *l != first).map(String::from).collect();
    let mut all = vec![first];
    if others.len() < DESKTOP_MAX {
        all.extend(others);
    }
    all
}

pub fn printers() -> Vec<String> {
    for_desktop(&output("ENCORED_LPSTAT", "lpstat", &["-e"]), &output("ENCORED_LPSTAT", "lpstat", &["-d"]))
}

pub fn printer(queue: &str) -> Option<String> {
    printer_for(queue, &output("ENCORED_LPSTAT", "lpstat", &["-e"]), &output("ENCORED_LPSTAT", "lpstat", &["-d"]))
}

/// The document's name from a control file: J (job), else N (file), in
/// Mac OS Roman with underscores for spaces.
fn title(control: &[u8]) -> String {
    let line = |k: u8| control.split(|b| *b == b'\n').find(|l| l.first() == Some(&k) && l.len() > 1).map(|l| &l[1..]);
    let t: String = line(b'J').or_else(|| line(b'N')).unwrap_or(b"Mac OS document").iter()
        .map(|b| match b { b'_' => ' ', 0x20..=0x7e => *b as char, _ => '-' }).take(80).collect();
    t.trim().to_string()
}

/// One connection. Returns the jobs printed.
fn serve(conn: &TcpStream, spool: &std::path::Path) -> std::io::Result<usize> {
    let mut r = BufReader::new(conn);
    let mut w = conn;
    let mut line = Vec::new();
    r.by_ref().take(1024).read_until(b'\n', &mut line)?;
    let Some((&cmd, rest)) = line.split_first() else { return Ok(0) };
    let queue = String::from_utf8_lossy(rest).split_whitespace().next().unwrap_or("").to_string();
    let printer = printer(&queue);
    match cmd {
        2 => {}
        3 | 4 => {
            let t = match &printer {
                Some(p) => format!("{p} is ready\n{}", match output("ENCORED_LPSTAT", "lpstat", &["-o", p]) {
                    o if o.trim().is_empty() => "no entries\n".to_string(),
                    o => o,
                }),
                None => "No printer was found.\n".into(),
            };
            w.write_all(t.as_bytes())?;
            return Ok(0);
        }
        _ => { answer(conn, 0)?; return Ok(0) }
    }
    let Some(printer) = printer else {
        answer(conn, 1)?;             // the Mac says the printer refused the job
        return Ok(0);
    };
    answer(conn, 0)?;
    let (mut control, mut files) = (Vec::new(), Vec::new());
    let result = (|| -> std::io::Result<()> {
        loop {
            let mut sub = [0u8; 1];
            if r.read(&mut sub)? == 0 { return Ok(()); }
            if !(1..=3).contains(&sub[0]) { continue; }
            let mut l = String::new();
            r.by_ref().take(1024).read_line(&mut l)?;
            let size: u64 = l.split_whitespace().next().and_then(|n| n.parse().ok()).unwrap_or(0);
            match sub[0] {
                1 => { control.clear(); files.clear(); answer(conn, 0)?; }
                2 if size <= 65536 => {
                    answer(conn, 0)?;
                    control = vec![0; size as usize];
                    r.read_exact(&mut control)?;
                    r.read_exact(&mut sub)?;
                    answer(conn, 0)?;
                }
                3 if size <= FILE_MAX => {
                    answer(conn, 0)?;
                    let path = spool.join(format!("job-{}-{}-{}", std::process::id(), conn.peer_addr()?.port(), files.len()));
                    let mut f = std::fs::File::create(&path)?;
                    files.push(path);
                    // no size given: the file ends with the connection
                    let n = std::io::copy(&mut r.by_ref().take(if size == 0 { FILE_MAX } else { size }), &mut f)?;
                    if n < size { return Err(std::io::ErrorKind::UnexpectedEof.into()); }
                    if size > 0 { r.read_exact(&mut sub)?; }
                    answer(conn, 0)?;
                }
                _ => { answer(conn, 1)?; return Err(std::io::ErrorKind::InvalidData.into()); }
            }
        }
    })();
    let mut done = 0;
    for f in &files {
        // a job cut short is not printed
        if result.is_ok() && tool("ENCORED_LP", "lp").args(["-d", &printer, "-t", &title(&control)]).arg(f)
            .stdout(Stdio::null()).stderr(Stdio::null()).status().is_ok_and(|s| s.success()) {
            done += 1;
        }
        let _ = std::fs::remove_file(f);        // lp has copied it to CUPS
    }
    result.map(|()| done)
}

fn accept(l: TcpListener, spool: std::path::PathBuf) {
    for c in l.incoming().flatten() {
        let spool = spool.clone();
        std::thread::spawn(move || {
            let _ = c.set_read_timeout(Some(Duration::from_secs(300)));
            if let Err(e) = serve(&c, &spool) { eprintln!("encored: printing: {e}"); }
        });
    }
}

/// Listens on 127.0.0.1, port 515 or `$ENCORED_LPD` (0 turns it off).
pub fn start(run: &std::path::Path) {
    let port: u16 = std::env::var("ENCORED_LPD").ok().and_then(|p| p.parse().ok()).unwrap_or(515);
    if port == 0 { return; }
    let spool = run.join("print");
    let _ = std::fs::create_dir_all(&spool);
    match TcpListener::bind(("127.0.0.1", port)) {
        Ok(l) => { std::thread::spawn(move || accept(l, spool)); }
        Err(e) => eprintln!("encored: printing from Mac OS is off (port {port}: {e})"),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn queue_names() {
        let known = "Brother_HL\nEPSON_ET_2850\n";
        assert_eq!(printer_for("epson_et_2850", known, "").as_deref(), Some("EPSON_ET_2850"));
        assert_eq!(printer_for("Printer", known, "system default destination: Brother_HL\n").as_deref(), Some("Brother_HL"));
        assert_eq!(printer_for("", known, "no system default destination\n").as_deref(), Some("Brother_HL"));
        assert_eq!(printer_for("x", "", "lpstat: error\n"), None);
        assert_eq!(for_desktop("A\nB\nC\n", "system default destination: B\n"), ["B", "A", "C"]);
        assert_eq!(for_desktop("A\nB\nC\nD\nE\nF\nG\n", ""), ["A"]);
        assert!(for_desktop("", "no system default destination\n").is_empty());
        assert_eq!(title(b"H\nP\nldfA851\nJMy_Letter\n"), "My Letter");
        assert_eq!(title(b"Hmac\n"), "Mac OS document");
    }

    /// The bytes LaserWriter 8.7.1 on Mac OS 9.2.2 sends, extra zero included.
    #[test]
    fn laserwriter_job() {
        let dir = std::env::temp_dir().join(format!("encored-lpd-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let script = |name: &str, body: &str| {
            let p = dir.join(name);
            std::fs::write(&p, format!("#!/bin/sh\n{body}\n")).unwrap();
            std::fs::set_permissions(&p, std::os::unix::fs::PermissionsExt::from_mode(0o755)).unwrap();
            p
        };
        let (lp, stat) = (script("lp", &format!("echo \"$1 $2 $3 $4\" >> {0}/log; cat \"$5\" >> {0}/log", dir.display())),
                          script("lpstat", "[ \"$1\" = -e ] && echo Laser; exit 0"));
        // SAFETY: only this test uses these variables
        unsafe { std::env::set_var("ENCORED_LP", lp); std::env::set_var("ENCORED_LPSTAT", stat); }
        let l = TcpListener::bind("127.0.0.1:0").unwrap();
        let at = l.local_addr().unwrap();
        let spool = dir.clone();
        std::thread::spawn(move || accept(l, spool));
        let mut c = TcpStream::connect(at).unwrap();
        let ack = |c: &mut TcpStream| { let mut b = [9u8]; c.read_exact(&mut b).unwrap(); assert_eq!(b[0], 0); };
        c.write_all(b"\x02Printer\n").unwrap(); ack(&mut c);
        c.write_all(b"\x0248 cfA851\n").unwrap(); ack(&mut c);
        c.write_all(b"H\nP\nldfA851\nUdfA851\nNMacintosh_HD\nJMacintosh_HD\n\0").unwrap(); ack(&mut c);
        c.write_all(b"\0H\nP\nldfA851\nUdfA851\n").unwrap();
        c.write_all(b"\x0312 dfA851\n").unwrap(); ack(&mut c);
        c.write_all(b"%!PS\nshowpg\n\0").unwrap(); ack(&mut c);
        drop(c);
        let mut log = String::new();
        for _ in 0..100 {
            log = std::fs::read_to_string(dir.join("log")).unwrap_or_default();
            if log.contains("showpg") { break; }
            std::thread::sleep(Duration::from_millis(30));
        }
        assert_eq!(log, "-d Laser -t Macintosh HD\n%!PS\nshowpg\n");
        // the job's state, and a job cut short
        let mut c = TcpStream::connect(at).unwrap();
        c.write_all(b"\x04Printer\n").unwrap();
        let mut s = String::new();
        c.read_to_string(&mut s).unwrap();
        assert_eq!(s, "Laser is ready\nno entries\n");
        let mut c = TcpStream::connect(at).unwrap();
        c.write_all(b"\x02Printer\n\x03999 dfA1\n%!PS").unwrap();
        drop(c);
        std::thread::sleep(Duration::from_millis(300));
        assert_eq!(std::fs::read_to_string(dir.join("log")).unwrap(), log);
    }
}
