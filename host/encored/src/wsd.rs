// SPDX-License-Identifier: GPL-2.0-or-later
//! WS-Discovery: finding Windows PCs that share files.
//!
//! Windows 10 and 11 no longer announce themselves with NetBIOS (SMB 1 is
//! off) and do not use mDNS for file sharing; they answer WS-Discovery
//! (Web Services Dynamic Discovery, SOAP over UDP multicast
//! 239.255.255.250:3702) instead, which is how other Windows PCs list them
//! under Network. EncoreOS asks the same way, so they appear in Network
//! Shares without the person typing a name:
//!
//! 1. a Probe for devices goes to the multicast group;
//! 2. each PC answers with ProbeMatches, giving its metadata address
//!    (XAddrs, `http://ADDRESS:5357/UUID/`);
//! 3. a WS-Transfer Get to that address returns the metadata, whose
//!    `pub:Computer` element names the PC ("DESKTOP-ABC/Workgroup:WORK").
//!
//! Only standard library sockets are used; everything is bounded in time
//! and size, and answers are parsed as plain text (no XML library).

use std::io::{Read, Write};
use std::net::{Ipv4Addr, SocketAddr, SocketAddrV4, TcpStream, UdpSocket};
use std::time::{Duration, Instant};

const GROUP: Ipv4Addr = Ipv4Addr::new(239, 255, 255, 250);
const PORT: u16 = 3702;
const WAIT: Duration = Duration::from_millis(1500);
const MAX_PCS: usize = 32;

fn uuid() -> String {
    let mut b = [0u8; 16];
    if let Ok(mut f) = std::fs::File::open("/dev/urandom") {
        let _ = f.read_exact(&mut b);
    }
    b[6] = (b[6] & 0x0f) | 0x40;
    b[8] = (b[8] & 0x3f) | 0x80;
    let h: String = b.iter().map(|x| format!("{x:02x}")).collect();
    format!("{}-{}-{}-{}-{}", &h[0..8], &h[8..12], &h[12..16], &h[16..20], &h[20..32])
}

fn probe(id: &str) -> String {
    format!(concat!(
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>",
        "<soap:Envelope xmlns:soap=\"http://www.w3.org/2003/05/soap-envelope\" ",
        "xmlns:wsa=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\" ",
        "xmlns:wsd=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\" ",
        "xmlns:wsdp=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\">",
        "<soap:Header><wsa:To>urn:schemas-xmlsoap-org:ws:2005:04:discovery</wsa:To>",
        "<wsa:Action>http://schemas.xmlsoap.org/ws/2005/04/discovery/Probe</wsa:Action>",
        "<wsa:MessageID>urn:uuid:{}</wsa:MessageID></soap:Header>",
        "<soap:Body><wsd:Probe><wsd:Types>wsdp:Device</wsd:Types></wsd:Probe></soap:Body>",
        "</soap:Envelope>"), id)
}

fn get(to: &str, id: &str) -> String {
    format!(concat!(
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>",
        "<soap:Envelope xmlns:soap=\"http://www.w3.org/2003/05/soap-envelope\" ",
        "xmlns:wsa=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\">",
        "<soap:Header><wsa:To>{}</wsa:To>",
        "<wsa:Action>http://schemas.xmlsoap.org/ws/2004/09/transfer/Get</wsa:Action>",
        "<wsa:MessageID>urn:uuid:{}</wsa:MessageID>",
        "<wsa:ReplyTo><wsa:Address>http://schemas.xmlsoap.org/ws/2004/08/addressing/role/anonymous</wsa:Address></wsa:ReplyTo>",
        "</soap:Header><soap:Body/></soap:Envelope>"), to, id)
}

/// The text of the first element whose local name is `name`, whatever
/// its namespace prefix (`<wsd:XAddrs>`, `<pub:Computer>`...).
pub fn element<'a>(xml: &'a str, name: &str) -> Option<&'a str> {
    let mut from = 0;
    while let Some(i) = xml[from..].find('<') {
        let start = from + i + 1;
        let end = start + xml[start..].find('>')?;
        let tag = &xml[start..end];
        from = end + 1;
        if tag.starts_with('/') || tag.starts_with('?') || tag.ends_with('/') {
            continue;
        }
        let tname = tag.split_whitespace().next().unwrap_or("");
        let local = tname.rsplit(':').next().unwrap_or("");
        if local == name {
            let close = xml[from..].find("</")?;
            return Some(xml[from..from + close].trim());
        }
    }
    None
}

/// The metadata address of a ProbeMatches answer, if it is an http URL
/// (only the first of several).
pub fn xaddr(answer: &str) -> Option<String> {
    if !answer.contains("ProbeMatches") {
        return None;
    }
    let a = element(answer, "XAddrs")?.split_whitespace().next()?;
    a.starts_with("http://").then(|| a.to_string())
}

/// The PC's name from its metadata: "DESKTOP-ABC/Workgroup:WORK" gives
/// "DESKTOP-ABC". Only names a server can be reached by are taken.
pub fn computer_name(metadata: &str) -> Option<String> {
    let c = element(metadata, "Computer")?;
    let name = c.split('/').next()?.trim();
    let ok = !name.is_empty() && name.len() <= 63
        && name.chars().all(|ch| ch.is_ascii_alphanumeric() || ch == '-' || ch == '_' || ch == '.');
    ok.then(|| name.to_string())
}

/// host:port and path of an http URL.
fn split_url(url: &str) -> Option<(String, String)> {
    let rest = url.strip_prefix("http://")?;
    let (host, path) = match rest.find('/') {
        Some(i) => (&rest[..i], &rest[i..]),
        None => (rest, "/"),
    };
    let host = if host.contains(':') { host.to_string() } else { format!("{host}:80") };
    Some((host, path.to_string()))
}

fn fetch_metadata(url: &str) -> Option<String> {
    let (host, path) = split_url(url)?;
    let addr: SocketAddr = host.parse().ok()?;      // an address, as Windows gives
    let mut s = TcpStream::connect_timeout(&addr, Duration::from_millis(800)).ok()?;
    s.set_read_timeout(Some(Duration::from_millis(1200))).ok()?;
    let body = get(url, &uuid());
    let req = format!("POST {path} HTTP/1.1\r\nHost: {host}\r\nContent-Type: application/soap+xml\r\n\
                       User-Agent: EncoreOS\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{body}", body.len());
    s.write_all(req.as_bytes()).ok()?;
    let mut buf = Vec::new();
    let _ = s.take(256 * 1024).read_to_end(&mut buf);
    Some(String::from_utf8_lossy(&buf).into_owned())
}

/// Windows PCs (and other WS-Discovery devices that name a computer) on
/// the local network: "NAME TAB ADDRESS" lines. Takes about 1.5 seconds.
pub fn discover() -> Vec<String> {
    let mut out = Vec::new();
    let Ok(sock) = UdpSocket::bind(SocketAddrV4::new(Ipv4Addr::UNSPECIFIED, 0)) else { return out };
    let _ = sock.set_multicast_ttl_v4(1);
    if sock.send_to(probe(&uuid()).as_bytes(), SocketAddrV4::new(GROUP, PORT)).is_err() {
        return out;
    }
    let deadline = Instant::now() + WAIT;
    let mut addrs: Vec<String> = Vec::new();
    let mut buf = vec![0u8; 16 * 1024];
    while addrs.len() < MAX_PCS {
        let left = deadline.saturating_duration_since(Instant::now());
        if left.is_zero() || sock.set_read_timeout(Some(left)).is_err() {
            break;
        }
        let Ok((n, _)) = sock.recv_from(&mut buf) else { break };
        if let Some(a) = xaddr(&String::from_utf8_lossy(&buf[..n])) {
            if !addrs.contains(&a) {
                addrs.push(a);
            }
        }
    }
    for a in addrs {
        let Some(meta) = fetch_metadata(&a) else { continue };
        let Some(name) = computer_name(&meta) else { continue };
        let ip = split_url(&a).map(|(h, _)| h.rsplit_once(':').map(|(ip, _)| ip.to_string()).unwrap_or(h))
            .unwrap_or_default();
        let line = format!("{name}\t{ip}");
        if !out.contains(&line) {
            out.push(line);
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    const MATCH: &str = r#"<?xml version="1.0" encoding="utf-8"?><soap:Envelope xmlns:soap="http://www.w3.org/2003/05/soap-envelope" xmlns:wsa="http://schemas.xmlsoap.org/ws/2004/08/addressing" xmlns:wsd="http://schemas.xmlsoap.org/ws/2005/04/discovery"><soap:Header><wsa:Action>http://schemas.xmlsoap.org/ws/2005/04/discovery/ProbeMatches</wsa:Action></soap:Header><soap:Body><wsd:ProbeMatches><wsd:ProbeMatch><wsa:EndpointReference><wsa:Address>urn:uuid:6f2e0a8c-1b2d-4c3e-9f00-112233445566</wsa:Address></wsa:EndpointReference><wsd:Types>wsdp:Device pub:Computer</wsd:Types><wsd:XAddrs>http://192.168.1.20:5357/6f2e0a8c-1b2d-4c3e-9f00-112233445566/ http://[fe80::1]:5357/x/</wsd:XAddrs><wsd:MetadataVersion>2</wsd:MetadataVersion></wsd:ProbeMatch></wsd:ProbeMatches></soap:Body></soap:Envelope>"#;

    const META: &str = "HTTP/1.1 200 \r\nContent-Type: application/soap+xml\r\n\r\n<soap:Envelope><soap:Body><wsx:Metadata><wsx:MetadataSection Dialect=\"http://schemas.xmlsoap.org/ws/2006/02/devprof/Relationship\"><wsdp:Relationship><wsdp:Host><pub:Computer>DESKTOP-K3J9Q/Workgroup:WORKGROUP</pub:Computer></wsdp:Host></wsdp:Relationship></wsx:MetadataSection></wsx:Metadata></soap:Body></soap:Envelope>";

    #[test]
    fn reads_probe_matches_and_metadata() {
        assert_eq!(xaddr(MATCH).as_deref(), Some("http://192.168.1.20:5357/6f2e0a8c-1b2d-4c3e-9f00-112233445566/"));
        assert_eq!(xaddr("<a:Probe/>"), None);
        assert_eq!(computer_name(META).as_deref(), Some("DESKTOP-K3J9Q"));
        assert_eq!(split_url("http://192.168.1.20:5357/abc/"), Some(("192.168.1.20:5357".into(), "/abc/".into())));
    }

    #[test]
    #[ignore] // needs tests/wsd-responder.py running (multicast on this host)
    fn live_discovery() {
        println!("{:?}", discover());
        assert!(discover().iter().any(|l| l.starts_with("TEST-PC\t")));
    }

    #[test]
    fn refuses_odd_names_and_addresses() {
        assert_eq!(computer_name("<pub:Computer>bad name;rm/x</pub:Computer>"), None);
        assert_eq!(computer_name("<pub:Computer></pub:Computer>"), None);
        assert_eq!(xaddr("<ProbeMatches><wsd:XAddrs>file:///etc/passwd</wsd:XAddrs></ProbeMatches>"), None);
        assert!(probe(&uuid()).contains("wsdp:Device"));
        assert_eq!(uuid().len(), 36);
    }
}
