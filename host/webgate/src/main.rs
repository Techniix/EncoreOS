// SPDX-License-Identifier: GPL-2.0-or-later
//! webgate: the web proxy Mac OS 9 is set to use in EncoreOS
//! (docs/design/secure-networking.md).
//!
//! It decides where each request goes, and nothing more; the work is done
//! by the services behind it:
//!
//! * `CONNECT` (HTTPS and other tunnels) always goes to the HTTPS gateway
//!   (WebOne), never to Protoweb (KernelExEx rule: HTTPS is never routed
//!   through a proxy the user did not choose).
//! * Plain `http://` and `ftp://` requests go to Protoweb first while the
//!   EncoreOS control panel's "Browse restored 1990s websites with
//!   Protoweb" is on (the default). When Protoweb cannot be reached or
//!   answers with a gateway error (502/503/504), the same request is sent
//!   to the HTTPS gateway, which fetches the live site (over HTTPS where
//!   it can), so turning Protoweb on never breaks normal browsing.
//! * With Protoweb off, everything goes to the HTTPS gateway.
//!
//! Settings are read from encored's settings.conf for every connection,
//! so a change in the control panel applies at once:
//!   net-protoweb = 1 | 0                     (default 1)
//!   net-protoweb-server = t1 | second | 56k  (default t1)
//!
//!   webgate [--listen ADDR] [--gateway ADDR] [--settings FILE]
//!           [--protoweb ADDR]   (overrides the server choice; tests)

use std::io::{self, BufRead, BufReader, Read, Write};
use std::net::{Shutdown, TcpListener, TcpStream, ToSocketAddrs};
use std::path::PathBuf;
use std::sync::Arc;
use std::thread;
use std::time::Duration;

const MAX_HEAD: usize = 64 * 1024;
/// bodies up to this size are kept so a request can be sent again to the
/// live web when Protoweb has no copy; larger ones go to Protoweb only
const MAX_REPLAY_BODY: usize = 1024 * 1024;

#[derive(Clone)]
struct Config {
    gateway: String,
    settings: PathBuf,
    protoweb_override: Option<String>,
}

#[derive(Debug, PartialEq)]
enum Route {
    Tunnel,          // CONNECT: to the HTTPS gateway, piped
    ProtowebFirst,   // plain http/ftp with Protoweb on
    Gateway,         // everything else
}

fn setting(cfg: &Config, key: &str) -> Option<String> {
    let text = std::fs::read_to_string(&cfg.settings).ok()?;
    text.lines()
        .filter_map(|l| l.split_once('='))
        .filter(|(k, _)| k.trim() == key)
        .map(|(_, v)| v.trim().to_string())
        .next_back()
}

/// Protoweb's servers (protoweb.org/wiki/servers)
fn protoweb_server(cfg: &Config) -> String {
    if let Some(o) = &cfg.protoweb_override { return o.clone(); }
    match setting(cfg, "net-protoweb-server").as_deref() {
        Some("second") => "wayback2.protoweb.org:7851".into(),
        Some("56k") => "wayback.protoweb.org:7856".into(),
        _ => "wayback.protoweb.org:7851".into(),
    }
}

fn route(cfg: &Config, method: &str, target: &str) -> Route {
    if method.eq_ignore_ascii_case("CONNECT") { return Route::Tunnel; }
    let plain = target.len() >= 7 && (target[..7].eq_ignore_ascii_case("http://")
        || target.len() >= 6 && target[..6].eq_ignore_ascii_case("ftp://"));
    let on = setting(cfg, "net-protoweb").as_deref() != Some("0");
    if plain && on { Route::ProtowebFirst } else { Route::Gateway }
}

/// read the request or response head (up to the blank line)
fn read_head(r: &mut BufReader<TcpStream>) -> io::Result<Vec<u8>> {
    let mut head = Vec::new();
    loop {
        let n = r.read_until(b'\n', &mut head)?;
        if n == 0 { return Err(io::Error::new(io::ErrorKind::UnexpectedEof, "closed in head")); }
        if head.ends_with(b"\r\n\r\n") || head.ends_with(b"\n\n") { return Ok(head); }
        if head.len() > MAX_HEAD { return Err(io::Error::other("head too large")); }
    }
}

fn header_value(head: &[u8], name: &str) -> Option<String> {
    String::from_utf8_lossy(head).lines().skip(1)
        .filter_map(|l| l.split_once(':'))
        .find(|(k, _)| k.trim().eq_ignore_ascii_case(name))
        .map(|(_, v)| v.trim().to_string())
}

fn connect(addr: &str) -> io::Result<TcpStream> {
    let sa = addr.to_socket_addrs()?.next().ok_or_else(|| io::Error::other("no address"))?;
    let s = TcpStream::connect_timeout(&sa, Duration::from_secs(10))?;
    s.set_nodelay(true).ok();
    Ok(s)
}

/// copy both ways until either side closes
fn pipe(a: TcpStream, b: TcpStream) {
    let (mut a2, mut b2) = (a.try_clone().unwrap(), b.try_clone().unwrap());
    let t = thread::spawn(move || { let _ = io::copy(&mut a2, &mut b2); let _ = b2.shutdown(Shutdown::Write); });
    let (mut a3, mut b3) = (a, b);
    let _ = io::copy(&mut b3, &mut a3);
    let _ = a3.shutdown(Shutdown::Write);
    let _ = t.join();
}

fn status_of(head: &[u8]) -> u16 {
    String::from_utf8_lossy(head).split_whitespace().nth(1).and_then(|s| s.parse().ok()).unwrap_or(0)
}

fn handle(cfg: &Config, client: TcpStream) -> io::Result<()> {
    client.set_nodelay(true).ok();
    let mut reader = BufReader::new(client.try_clone()?);
    let head = read_head(&mut reader)?;
    let line = String::from_utf8_lossy(&head);
    let mut parts = line.split_whitespace();
    let (method, target) = (parts.next().unwrap_or(""), parts.next().unwrap_or(""));
    let r = route(cfg, method, target);
    // whatever the client already sent past the head (pipelined bytes)
    let early = reader.buffer().to_vec();
    match r {
        Route::Tunnel | Route::Gateway => {
            let mut up = connect(&cfg.gateway)?;
            up.write_all(&head)?;
            up.write_all(&early)?;
            pipe(client, up);
        }
        Route::ProtowebFirst => {
            // keep a small body so the request can be replayed
            let len: usize = header_value(&head, "Content-Length").and_then(|v| v.parse().ok()).unwrap_or(0);
            let mut body = early;
            if len <= MAX_REPLAY_BODY {
                while body.len() < len {
                    let mut buf = vec![0u8; len - body.len()];
                    let n = reader.get_mut().read(&mut buf)?;
                    if n == 0 { break; }
                    body.extend_from_slice(&buf[..n]);
                }
            }
            let tried = connect(&protoweb_server(cfg)).and_then(|mut pw| {
                pw.write_all(&head)?;
                pw.write_all(&body)?;
                let mut pr = BufReader::new(pw.try_clone()?);
                let rhead = read_head(&mut pr)?;
                Ok((pw, pr, rhead))
            });
            match tried {
                Ok((pw, pr, rhead)) if !matches!(status_of(&rhead), 502..=504) || len > MAX_REPLAY_BODY => {
                    let mut c = client.try_clone()?;
                    c.write_all(&rhead)?;
                    c.write_all(pr.buffer())?;
                    drop(pr);
                    pipe(client, pw);
                }
                _ => {
                    // Protoweb has no copy (or is down): the live web
                    let mut up = connect(&cfg.gateway)?;
                    up.write_all(&head)?;
                    up.write_all(&body)?;
                    pipe(client, up);
                }
            }
        }
    }
    Ok(())
}

fn main() {
    let mut listen = "127.0.0.1:3128".to_string();
    let mut cfg = Config {
        gateway: "127.0.0.1:8080".into(),
        settings: PathBuf::from("/var/lib/encoreos/settings.conf"),
        protoweb_override: None,
    };
    let mut args = std::env::args().skip(1);
    while let Some(a) = args.next() {
        let v = args.next().unwrap_or_default();
        match a.as_str() {
            "--listen" => listen = v,
            "--gateway" => cfg.gateway = v,
            "--settings" => cfg.settings = PathBuf::from(v),
            "--protoweb" => cfg.protoweb_override = Some(v),
            _ => { eprintln!("usage: webgate [--listen ADDR] [--gateway ADDR] [--settings FILE] [--protoweb ADDR]"); std::process::exit(2) }
        }
    }
    let l = TcpListener::bind(&listen).unwrap_or_else(|e| { eprintln!("webgate: {listen}: {e}"); std::process::exit(1) });
    eprintln!("webgate: listening on {listen}, HTTPS gateway {}", cfg.gateway);
    let cfg = Arc::new(cfg);
    for c in l.incoming().flatten() {
        let cfg = cfg.clone();
        thread::spawn(move || { let _ = handle(&cfg, c); });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// a one-shot fake server that answers every connection with `reply`
    /// and remembers the first request line it saw
    fn fake(reply: &'static str) -> (String, Arc<std::sync::Mutex<Vec<String>>>) {
        let l = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = l.local_addr().unwrap().to_string();
        let seen = Arc::new(std::sync::Mutex::new(Vec::new()));
        let s2 = seen.clone();
        thread::spawn(move || {
            for c in l.incoming().flatten() {
                let mut r = BufReader::new(c.try_clone().unwrap());
                if let Ok(h) = read_head(&mut r) {
                    s2.lock().unwrap().push(String::from_utf8_lossy(&h).lines().next().unwrap_or("").to_string());
                }
                let mut c = c;
                let _ = c.write_all(reply.as_bytes());
            }
        });
        (addr, seen)
    }

    fn gate(cfg: Config) -> String {
        let l = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = l.local_addr().unwrap().to_string();
        let cfg = Arc::new(cfg);
        thread::spawn(move || for c in l.incoming().flatten() {
            let cfg = cfg.clone();
            thread::spawn(move || { let _ = handle(&cfg, c); });
        });
        addr
    }

    fn ask(gate: &str, req: &str) -> String {
        let mut s = TcpStream::connect(gate).unwrap();
        s.write_all(req.as_bytes()).unwrap();
        let mut out = String::new();
        s.read_to_string(&mut out).unwrap();
        out
    }

    fn settings(text: &str) -> PathBuf {
        let p = std::env::temp_dir().join(format!("webgate-{}-{}.conf", std::process::id(), text.len()));
        std::fs::write(&p, text).unwrap();
        p
    }

    const OK_PW: &str = "HTTP/1.0 200 OK\r\nContent-Length: 8\r\n\r\nprotoweb";
    const OK_LIVE: &str = "HTTP/1.0 200 OK\r\nContent-Length: 4\r\n\r\nlive";
    const MISS: &str = "HTTP/1.0 502 Bad Gateway\r\nContent-Length: 0\r\n\r\n";

    #[test]
    fn routes() {
        let cfg = Config { gateway: String::new(), settings: settings(""), protoweb_override: None };
        assert_eq!(route(&cfg, "CONNECT", "example.com:443"), Route::Tunnel);
        assert_eq!(route(&cfg, "GET", "http://www.apple.com/"), Route::ProtowebFirst);
        assert_eq!(route(&cfg, "GET", "ftp://ftp.infomac.org/"), Route::ProtowebFirst);
        let off = Config { gateway: String::new(), settings: settings("net-protoweb=0\n"), protoweb_override: None };
        assert_eq!(route(&off, "GET", "http://www.apple.com/"), Route::Gateway);
        assert_eq!(protoweb_server(&cfg), "wayback.protoweb.org:7851");
        let k56 = Config { gateway: String::new(), settings: settings("net-protoweb-server=56k\n"), protoweb_override: None };
        assert_eq!(protoweb_server(&k56), "wayback.protoweb.org:7856");
    }

    #[test]
    fn protoweb_serves_what_it_has() {
        let (pw, pw_seen) = fake(OK_PW);
        let (gw, gw_seen) = fake(OK_LIVE);
        let g = gate(Config { gateway: gw, settings: settings(""), protoweb_override: Some(pw) });
        let out = ask(&g, "GET http://www.netscape.com/ HTTP/1.0\r\n\r\n");
        assert!(out.ends_with("protoweb"), "{out}");
        assert_eq!(pw_seen.lock().unwrap().len(), 1);
        assert!(gw_seen.lock().unwrap().is_empty());
    }

    #[test]
    fn falls_back_to_the_live_web() {
        let (pw, _) = fake(MISS);
        let (gw, gw_seen) = fake(OK_LIVE);
        let g = gate(Config { gateway: gw, settings: settings(""), protoweb_override: Some(pw) });
        let out = ask(&g, "POST http://example.org/form HTTP/1.0\r\nContent-Length: 3\r\n\r\na=1");
        assert!(out.ends_with("live"), "{out}");
        assert_eq!(gw_seen.lock().unwrap()[0], "POST http://example.org/form HTTP/1.0");
        // Protoweb unreachable: also the live web
        let g = gate(Config { gateway: fake(OK_LIVE).0, settings: settings(""),
                              protoweb_override: Some("127.0.0.1:1".into()) });
        assert!(ask(&g, "GET http://example.org/ HTTP/1.0\r\n\r\n").ends_with("live"));
    }

    #[test]
    fn https_never_goes_to_protoweb() {
        let (pw, pw_seen) = fake(OK_PW);
        let (gw, gw_seen) = fake("HTTP/1.0 200 Connection established\r\n\r\n");
        let g = gate(Config { gateway: gw, settings: settings(""), protoweb_override: Some(pw) });
        let out = ask(&g, "CONNECT www.apple.com:443 HTTP/1.0\r\n\r\n");
        assert!(out.starts_with("HTTP/1.0 200 Connection established"));
        assert!(pw_seen.lock().unwrap().is_empty());
        assert_eq!(gw_seen.lock().unwrap()[0], "CONNECT www.apple.com:443 HTTP/1.0");
        let _ = ask(&g, "GET https://www.apple.com/ HTTP/1.0\r\n\r\n");
        assert!(pw_seen.lock().unwrap().is_empty());
    }
}
