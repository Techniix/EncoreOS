// The rooms on any computer with Node: the same addresses as worker.js.
//
//   PORT=8787 node server.js            behind something that does TLS
//   CERT=chain.pem KEY=key.pem PORT=443 node server.js
//
// SPDX-License-Identifier: MIT
import { readFileSync } from "node:fs";
import http from "node:http";
import https from "node:https";
import { WebSocketServer } from "ws";
import { MAX_MESSAGE, PAGE_HEADERS, Room, invitation, invited, newCode, readCode } from "./room.js";

export function serve({ port = 8787, host, cert, key, perMinute = 30 } = {}) {
  const rooms = new Map();
  const knocks = new Map();
  const page = (q, r) => {
    const asked = invited(new URL(q.url, "http://room").pathname);
    if (asked) return r.writeHead(200, PAGE_HEADERS).end(invitation(asked));
    r.writeHead(q.url === "/" ? 200 : 426, { "content-type": "text/plain" });
    r.end(q.url === "/" ? "Game rooms. Nothing to see here: the game talks to this address by itself.\n" : "this address speaks WebSocket\n");
  };
  const server = cert ? https.createServer({ cert: readFileSync(cert), key: readFileSync(key) }, page) : http.createServer(page);
  const ws = new WebSocketServer({ noServer: true, maxPayload: MAX_MESSAGE, perMessageDeflate: false });
  const refuse = (socket, status, why) => {
    socket.end(`HTTP/1.1 ${status} ${http.STATUS_CODES[status]}\r\nconnection: close\r\ncontent-type: text/plain\r\ncontent-length: ${why.length + 1}\r\n\r\n${why}\n`);
  };
  const line = (s) => ({ send: (d) => { if (s.readyState === 1) s.send(d); }, close: (c, r) => s.close(c, r) });

  server.on("upgrade", (q, socket, head) => {
    socket.on("error", () => {});
    const url = new URL(q.url, "http://room"), who = q.socket.remoteAddress;
    const k = (knocks.get(who) ?? 0) + 1;
    knocks.set(who, k);
    if (k > perMinute) return refuse(socket, 429, "too many tries");
    const data = (d, binary) => (binary ? d : d.toString());
    if (url.pathname === "/v1/host") {
      const key2 = url.searchParams.get("key");
      let code = readCode(url.searchParams.get("code")), room = code && rooms.get(code);
      // a host that comes back has its code again, even if this server has been started anew
      if (!code || !key2 || (room && !room.admitsHost(key2))) {
        do code = newCode(); while (rooms.get(code)?.taken);
        room = null;
      }
      if (!room) rooms.set(code, room = new Room(code));
      return ws.handleUpgrade(q, socket, head, (s) => {
        const l = line(s);
        room.openHost(l, key2);
        s.on("message", (d, b) => room.fromHost(l, data(d, b)));
        s.on("close", (c) => room.hostGone(l, c === 1000));
        s.on("error", () => {});
      });
    }
    const m = /^\/v1\/join\/([^/]{1,16})$/.exec(url.pathname);
    const code = m && readCode(decodeURIComponent(m[1])), room = code && rooms.get(code);
    const why = room ? room.refusesGuest() : "nobody";
    if (why) return refuse(socket, why === "full" ? 409 : 404, why);
    ws.handleUpgrade(q, socket, head, (s) => {
      const l = line(s), n = room.openGuest(l);
      s.on("message", (d, b) => room.fromGuest(n, l, data(d, b)));
      s.on("close", () => room.guestGone(n, l));
      s.on("error", () => {});
    });
  });
  const tidy = setInterval(() => { for (const [c, r] of rooms) if (!r.tidy()) rooms.delete(c); }, 30_000);
  const forget = setInterval(() => knocks.clear(), 60_000);
  return new Promise((done) => server.listen(port, host, () => done({
    port: server.address().port, rooms,
    close: () => { clearInterval(tidy); clearInterval(forget); for (const s of ws.clients) s.terminate(); server.close(); },
  })));
}

if (process.argv[1] && import.meta.url === new URL(`file://${process.argv[1]}`).href) {
  const { PORT, HOST, CERT, KEY, KNOCKS } = process.env;
  const s = await serve({ port: PORT === undefined ? 8787 : +PORT, host: HOST, cert: CERT, key: KEY, perMinute: KNOCKS ? +KNOCKS : 30 });
  console.log(`rooms on port ${s.port}`);
}
