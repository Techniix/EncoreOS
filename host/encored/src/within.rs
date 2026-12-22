// SPDX-License-Identifier: GPL-2.0-or-later
//! Running other programs with a time limit.
//!
//! Mac OS's calls are answered one at a time, so a program that never ends
//! (bluetoothctl waits for ever when the PC has no Bluetooth; found on the
//! image, 2026-12-22) would stop everything EncoreOS does in Mac OS.

use std::io::{Error, ErrorKind, Read, Result};
use std::process::{Command, Output, Stdio};
use std::time::{Duration, Instant};

pub trait Within {
    /// `Command::output`, killed with an error after so many seconds.
    fn output_within(&mut self, seconds: u64) -> Result<Output>;
}

fn collect(mut r: impl Read + Send + 'static) -> std::thread::JoinHandle<Vec<u8>> {
    std::thread::spawn(move || {
        let mut v = Vec::new();
        let _ = r.read_to_end(&mut v);
        v
    })
}

impl Within for Command {
    fn output_within(&mut self, seconds: u64) -> Result<Output> {
        let mut child = self.stdin(Stdio::null()).stdout(Stdio::piped()).stderr(Stdio::piped()).spawn()?;
        let out = collect(child.stdout.take().expect("piped"));
        let err = collect(child.stderr.take().expect("piped"));
        let end = Instant::now() + Duration::from_secs(seconds);
        let mut pause = 1;
        let status = loop {
            if let Some(s) = child.try_wait()? {
                break s;
            }
            if Instant::now() >= end {
                let _ = child.kill();
                let _ = child.wait();
                eprintln!("encored: {:?} did not answer in {seconds} s", self.get_program());
                // the readers are left: a child of the child may hold on
                return Err(Error::new(ErrorKind::TimedOut, "no answer in time"));
            }
            std::thread::sleep(Duration::from_millis(pause));
            pause = (pause * 2).min(50);
        };
        Ok(Output { status, stdout: out.join().unwrap_or_default(), stderr: err.join().unwrap_or_default() })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_program_that_never_ends_is_ended() {
        let o = Command::new("sh").args(["-c", "echo out; echo err >&2; exit 3"]).output_within(5).unwrap();
        assert_eq!((o.status.code(), &o.stdout[..], &o.stderr[..]), (Some(3), &b"out\n"[..], &b"err\n"[..]));
        let start = Instant::now();
        assert_eq!(Command::new("sleep").arg("60").output_within(1).unwrap_err().kind(), ErrorKind::TimedOut);
        assert!(start.elapsed() < Duration::from_secs(10));
        // more than a pipe holds
        let o = Command::new("head").args(["-c", "300000", "/dev/zero"]).output_within(20).unwrap();
        assert_eq!(o.stdout.len(), 300000);
    }
}
