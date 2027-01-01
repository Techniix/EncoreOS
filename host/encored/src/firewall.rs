// SPDX-License-Identifier: GPL-2.0-or-later
//! The PC's firewall (nftables), a setting of the EncoreOS control panel.
//!
//! On, which it is unless turned off, the PC answers only what it asked
//! for itself, and what EncoreOS offers on purpose: Mac OS's File Sharing
//! (macshare.rs, private addresses only), a modem waiting for a call
//! (modem.rs), Bonjour and being pinged. Programs inside the PC reach each
//! other as before, and nothing that goes out is held back. A Linux
//! program that others are to connect to, such as a game server, needs it
//! off.
//!
//! The rules are one table of our own, replaced in one step, so they never
//! touch what another program (a VPN, containers) has set up.

use std::collections::BTreeMap;
use std::io::Write;
use std::process::{Command, Stdio};

pub const KEY: &str = "firewall";

pub fn on(settings: &BTreeMap<String, String>) -> bool {
    settings.get(KEY).map(String::as_str) != Some("0")
}

/// What `nft -f -` reads. Naming the table before deleting it makes the
/// deletion work whether or not it was there.
pub fn rules(on: bool) -> String {
    let clear = "table inet encoreos\ndelete table inet encoreos\n";
    if !on {
        return clear.into();
    }
    format!("{clear}table inet encoreos {{
	chain input {{
		type filter hook input priority filter; policy drop;
		iif \"lo\" accept
		ct state established,related accept
		ct state invalid drop
		meta l4proto {{ icmp, ipv6-icmp }} accept
		udp dport {{ 68, 546 }} accept comment \"addresses from the network\"
		udp dport 5353 accept comment \"Bonjour\"
		ip saddr {{ 10.0.0.0/8, 172.16.0.0/12, 192.168.0.0/16, 169.254.0.0/16 }} udp sport {{ 137, 161, 427, 1900, 3702 }} accept comment \"answers to a search for printers and servers\"
		tcp dport 548 accept comment \"Mac OS File Sharing\"
		tcp dport {} accept comment \"a modem waiting for a call\"
		meta l4proto tcp reject with tcp reset
	}}
}}
", crate::modem::PORT)
}

/// Sets it up; an error is for the log, as the PC works either way.
pub fn apply(settings: &BTreeMap<String, String>) -> Result<(), String> {
    let mut c = Command::new("nft").args(["-f", "-"])
        .stdin(Stdio::piped()).stdout(Stdio::null()).stderr(Stdio::piped())
        .spawn().map_err(|e| format!("nft: {e}"))?;
    let sent = c.stdin.take().is_some_and(|mut i| i.write_all(rules(on(settings)).as_bytes()).is_ok());
    let out = c.wait_with_output().map_err(|e| format!("nft: {e}"))?;
    if sent && out.status.success() {
        return Ok(());
    }
    Err(format!("nft: {}", String::from_utf8_lossy(&out.stderr).lines().next().unwrap_or("no answer")))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn on_unless_turned_off() {
        let mut s = BTreeMap::new();
        assert!(on(&s));
        s.insert(KEY.to_string(), "0".to_string());
        assert!(!on(&s) && !rules(false).contains("drop"));
        assert!(rules(true).contains("tcp dport 6400 accept"));
    }
}
