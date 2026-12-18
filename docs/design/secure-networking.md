# Secure networking: modern TLS for Mac OS 9, and Protoweb

Owner request (2026-12-18): modern TLS so Mac OS 9 programs can use HTTPS
and other secured protocols, "similar to KernelExEx", plus the Protoweb
proxy as an option that is **on by default**.

## What KernelExEx did, and what carries over

KernelExEx (Techniix/KernelExEx, `net/`) gives Windows 98 one TLS stack
for every process: Mbed TLS 3.6 LTS in `kextls.dll`, reached through the
APIs applications already call (`winhttp.dll`, `bcrypt.dll`). Its fixed
policy carries over unchanged:

- TLS 1.2 and 1.3 only, ECDHE + AEAD only, ChaCha20-Poly1305 first on CPUs
  without AES instructions;
- certificate verification always on; SHA-1 and RSA under 2048 bits
  rejected in chains; a clock sanity check (plus time sync, since a wrong
  clock breaks every check);
- a request to ignore certificate errors is refused, not honoured;
- **HTTPS is never routed through Protoweb** or any proxy the user did not
  set up.

EncoreOS differs in one important way: there is a modern Linux system
under Mac OS 9 on the same machine. TLS done there runs natively (AES-NI,
current OpenSSL/rustls, a trust store Linux keeps up to date), while TLS
inside Mac OS runs through PowerPC translation. So EncoreOS splits the
work:

## Layers

1. **Old programs that cannot be changed** (Internet Explorer 5, iCab,
   Classilla, Netscape 4, Fetch, Eudora, the Software Update and Sherlock
   plug-ins): a **local gateway on the Linux side**, which Mac OS reaches as
   an ordinary HTTP proxy at the NAT gateway address.
   - Plain HTTP from Mac OS is fetched over HTTPS when the site supports it
     (TLS 1.2/1.3, full verification on the Linux side), and returned to
     the old program as HTTP 1.1 with cookies/headers it understands.
   - Programs that do speak (old) SSL/TLS by themselves go through a
     CONNECT gateway that talks modern TLS to the site and old TLS to the
     program, with a per-installation EncoreOS root certificate that the
     installer adds to Mac OS's certificate stores. The site's real
     certificate is still verified on the Linux side; failures are shown
     to the user as an error page, never passed through silently.
   - Candidate to reuse: **WebOne** (atauenis/webone, BSD-3-Clause, C#/.NET 10,
     v0.19.1), which already does HTTPS→HTTP, cipher downgrade with its own
     CA, FTP, and per-browser fixes; built self-contained for linux-x64 in
     CI and shipped in the image (needs OpenSSL and ICU or invariant
     globalisation). To be weighed against a small own gateway in Rust
     (rustls, hyper) inside encored's process family if the .NET runtime
     proves too large or slow to start. Decision after a prototype.
2. **New and ported Mac programs**: **EncoreTLS**, a Mac OS shared
   library with a small socket-like API (connect by host name, send,
   receive, close, certificate details for UI) backed by the Bridge: the
   Linux side opens the TLS connection, verifies it with the fixed policy,
   and moves plaintext through the Bridge. Same policy, native speed, one
   trust store. EncoreOS's own apps (Software Update, the Linux app
   manager, Media Creator downloads) use it.
3. **Mac OS's own HTTPS client** (URL Access Manager, used by Sherlock
   and some apps): later, route it to EncoreTLS by patching its transport,
   the way KernelExEx plans an SChannel provider for WinINet.

Guest-side TLS (Mbed TLS compiled for PowerPC, as in KernelExEx) stays the
fallback for running Mac OS 9 outside EncoreOS (no Bridge); not first.

## Protoweb (on by default)

Protoweb (protoweb.org) is an HTTP/FTP proxy serving restored 1990s
websites (primary `wayback.protoweb.org:7851`, secondary
`wayback2.protoweb.org:7851`, 56k-simulating `:7856`). Turned on, the old
web of the era fits Mac OS 9's browsers. EncoreOS's gateway decides per
request:

- **plain HTTP and FTP** go to Protoweb first; when Protoweb has no copy of
  the site, the request goes to the live web (upgraded to HTTPS where the
  site supports it), so turning Protoweb on never breaks normal browsing;
- **HTTPS never goes to Protoweb** (KernelExEx rule 10);
- the setting lives in the EncoreOS control panel (Network: "Browse
  restored 1990s websites with Protoweb", on by default; server choice:
  T1, second server, 56k modem), applied at once by encored.

To check on a real network before release: how Protoweb answers for a
site it does not host (status code / error page), so the fallback is
reliable; and Protoweb's terms for automatic use.

## Checklist (M7)

- [x] Gateway prototype (`.github/workflows/gateway.yml`): WebOne v0.19.1
      self-contained single file for linux-x64 is 15 MB, answers 0.73 s
      after start, 52 MB resident, and serves http://example.com to a
      plain-HTTP client by fetching it over HTTPS (2026-12-18). Good
      enough to adopt: WebOne it is, unless its TLS downgrade path for old
      Mac browsers disappoints in tests
- [ ] Gateway in the image as a service; Mac OS proxy settings (Internet
      control panel / Internet Config) pointed at it on install
- [x] Protoweb routing (`host/webgate`, Rust, std only): CONNECT always to
      the HTTPS gateway; plain http/ftp to Protoweb first while
      `net-protoweb` is on (default), replayed to the gateway when Protoweb
      is unreachable or answers 502/503/504; server choice
      `net-protoweb-server` (t1, second, 56k); settings read per connection,
      so changes apply at once; encored accepts both keys. Tests with fake
      servers (2026-12-18). Still to confirm on a real network: what
      Protoweb returns for a site it does not host
- [ ] Control panel: Network section rows for the two Protoweb settings
- [ ] EncoreOS root certificate for the CONNECT gateway, installed into Mac
      OS's stores; verification failures shown as Mac-style error pages
- [ ] Bridge `tls` service + EncoreTLS library for Mac programs; fixed
      policy tests (the KernelExEx 16-case matrix against openssl s_server)
- [ ] Time sync on the Linux side (systemd-timesyncd) and Mac OS clock
      from it
- [ ] Later: URL Access Manager over EncoreTLS; guest-side Mbed TLS
      fallback
