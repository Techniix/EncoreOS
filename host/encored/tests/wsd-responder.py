#!/usr/bin/env python3
# A stand-in Windows PC for WS-Discovery (src/wsd.rs): answers a Probe on
# 239.255.255.250:3702 and serves metadata naming TEST-PC on 127.0.0.1:5357.
#   python3 tests/wsd-responder.py & cargo test live_discovery -- --ignored
import socket, struct, threading, http.server
META = "<soap:Envelope><soap:Body><wsdp:Relationship><wsdp:Host><pub:Computer>TEST-PC/Workgroup:WORKGROUP</pub:Computer></wsdp:Host></wsdp:Relationship></soap:Body></soap:Envelope>"
class H(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        self.rfile.read(int(self.headers.get('Content-Length', 0)))
        b = META.encode(); self.send_response(200); self.send_header('Content-Length', str(len(b))); self.end_headers(); self.wfile.write(b)
    def log_message(self, *a): pass
threading.Thread(target=http.server.HTTPServer(('127.0.0.1', 5357), H).serve_forever, daemon=True).start()
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(('', 3702))
mreq = struct.pack('4s4s', socket.inet_aton('239.255.255.250'), socket.inet_aton('0.0.0.0'))
s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, mreq)
while True:
    data, addr = s.recvfrom(65536)
    if b'Probe' in data and b'ProbeMatches' not in data:
        s.sendto(b'<e><a:ProbeMatches><a:ProbeMatch><a:XAddrs>http://127.0.0.1:5357/x/</a:XAddrs></a:ProbeMatch></a:ProbeMatches></e>', addr)
