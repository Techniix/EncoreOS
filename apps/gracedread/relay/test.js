// The rooms, on Node and as the Worker in Cloudflare's own runtime: the same
// checks for both.  npm install && npm test
//
// SPDX-License-Identifier: MIT
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { test } from "node:test";
import WebSocket from "ws";
import { CODE, KEPT, LETTERS, QUIET, Room, newCode, readCode } from "./room.js";
import { serve } from "./server.js";

const hello = (extra = 0) => {
  const b = Buffer.alloc(53 + extra, 7);
  b[0] = 1;
  b.writeUInt32LE(48, 1);
  b.write("FWHI", 5);
  return b;
};
const piece = (n, data) => {
  const h = Buffer.alloc(5);
  h[0] = n;
  h.writeUInt32LE(data.length, 1);
  return Buffer.concat([h, data]);
};

// a WebSocket whose messages can be waited for one by one
function open(url) {
  return new Promise((ok, no) => {
    const s = new WebSocket(url), got = [], want = [];
    const put = (x) => (want.length ? want.shift()(x) : got.push(x));
    s.on("message", (d, b) => put(b ? d : d.toString()));
    s.on("close", (c) => put({ closed: c }));
    s.next = () => (got.length ? Promise.resolve(got.shift()) : new Promise((r) => want.push(r)));
    s.on("open", () => ok(s));
    s.on("unexpected-response", (_, r) => { no(Object.assign(new Error("refused"), { status: r.statusCode })); s.terminate(); });
    s.on("error", no);
  });
}

async function checks(at) {
  const web = at.replace(/^ws/, "http");
  const card = await fetch(`${web}/j/bcd-fgh`), text = await card.text();
  assert.equal(card.status, 200);
  assert.match(card.headers.get("content-type"), /^text\/html/);
  assert.match(text, /gracedread:\/\/join\/BCDFGH"/);
  assert.match(text, /BCD-FGH/);
  for (const bad of ["/j/", "/j/AAAAAA", "/j/BCDFGH%22%3E", "/j/BCDFGHJ"]) assert.equal((await fetch(web + bad)).status, 426);

  const host = await open(`${at}/v1/host`);
  const [, code, key] = /^code (\w+) ([0-9a-f]{32})$/.exec(await host.next());
  assert.equal(readCode(code), code);
  await assert.rejects(open(`${at}/v1/join/${code === "BBBBBB" ? "CCCCCC" : "BBBBBB"}`), { status: 404 });
  await assert.rejects(open(`${at}/v1/join/nonsense`), { status: 404 });

  // as somebody types it
  const a = await open(`${at}/v1/join/${code.slice(0, 3).toLowerCase()}-${code.slice(3)}`);
  assert.equal(await host.next(), "in 0");
  const b = await open(`${at}/v1/join/${code}`);
  assert.equal(await host.next(), "in 1");
  a.send(hello(3));
  assert.deepEqual(await host.next(), piece(0, hello(3)));
  b.send(hello());
  assert.deepEqual(await host.next(), piece(1, hello()));

  // one message of the host's for both; the pieces of one guest arrive together
  host.send(Buffer.concat([piece(1, Buffer.from("one")), piece(0, Buffer.from("zero")), piece(1, Buffer.from("more"))]));
  assert.equal((await a.next()).toString(), "zero");
  assert.equal((await b.next()).toString(), "onemore");
  a.send("ack 4");
  assert.equal(await host.next(), "ack 0 4");

  // much, in order
  const big = Buffer.alloc(900_000, 0).map((_, i) => (i * 7) & 255);
  for (let i = 0; i < 4; i++) host.send(piece(0, big));
  for (let i = 0; i < 4; i++) assert.ok((await a.next()).equals(big));

  // one goes, one is sent away
  a.close();
  assert.equal(await host.next(), "out 0");
  host.send("out 1");
  assert.deepEqual(await b.next(), { closed: 4000 });

  // who does not speak the game does not stay
  const c = await open(`${at}/v1/join/${code}`);
  assert.equal(await host.next(), "in 0");
  c.send(Buffer.from("GET / HTTP/1.1\r\n\r\n"));
  assert.equal(await host.next(), "out 0");
  assert.deepEqual(await c.next(), { closed: 4003 });

  // full
  const all = [];
  for (let n = 0; n < 7; n++) {
    all.push(await open(`${at}/v1/join/${code}`));
    assert.equal(await host.next(), `in ${n}`);
  }
  await assert.rejects(open(`${at}/v1/join/${code}`), { status: 409 });

  // the host's line breaks: the guests are told, the code waits for it, and for nobody else
  host.terminate();
  for (const g of all) assert.deepEqual(await g.next(), { closed: 4004 });
  await assert.rejects(open(`${at}/v1/join/${code}`), { status: 404 });
  const again = await open(`${at}/v1/host?code=${code}&key=${key}`);
  assert.equal(await again.next(), `code ${code} ${key}`);
  const other = await open(`${at}/v1/host?code=${code}&key=${"0".repeat(32)}`);
  assert.notEqual((await other.next()).split(" ")[1], code);
  other.close();

  // and a proper goodbye ends it
  const d = await open(`${at}/v1/join/${code}`);
  assert.equal(await again.next(), "in 0");
  again.close(1000);
  assert.deepEqual(await d.next(), { closed: 4004 });
}

test("on Node", async () => {
  const s = await serve({ port: 0, host: "127.0.0.1", perMinute: 1000 });
  try { await checks(`ws://127.0.0.1:${s.port}`); } finally { s.close(); }
});

test("on Node, too many knocks", async () => {
  const s = await serve({ port: 0, host: "127.0.0.1", perMinute: 3 });
  try {
    for (let i = 0; i < 3; i++) await assert.rejects(open(`ws://127.0.0.1:${s.port}/v1/join/BBBBBB`), { status: 404 });
    await assert.rejects(open(`ws://127.0.0.1:${s.port}/v1/join/BBBBBB`), { status: 429 });
  } finally { s.close(); }
});

test("as a Worker", async () => {
  const { Miniflare } = await import("miniflare");
  const mf = new Miniflare({
    modules: ["worker.js", "room.js"].map((path) => ({ type: "ESModule", path, contents: readFileSync(new URL(path, import.meta.url), "utf8") })),
    compatibilityDate: "2026-08-01",
    durableObjects: { ROOMS: { className: "GameRoom", useSQLite: true } },
  });
  try {
    const u = await mf.ready;
    await checks(`ws://${u.host}`);
  } finally { await mf.dispose(); }
});

test("codes", () => {
  for (let i = 0; i < 1000; i++) {
    const c = newCode();
    assert.equal(c.length, CODE);
    assert.ok([...c].every((x) => LETTERS.includes(x)));
  }
  assert.equal(readCode(" bcd-fgh "), "BCDFGH");
  assert.equal(readCode("BCDFG0"), null);
  assert.equal(readCode(undefined), null);
});

test("time", () => {
  let t = 0;
  const line = () => ({ got: [], send(d) { this.got.push(d); }, close(c) { this.closed = c; } });
  const r = new Room("BCDFGH", () => t), h = line(), g = line();
  r.openHost(h, null);
  r.openGuest(g);
  t = QUIET - 1;
  assert.ok(r.tidy() && !h.closed);
  t += 2;
  assert.ok(!r.tidy() && h.closed && g.closed);
  const h2 = line();
  r.openHost(h2, null);
  r.hostGone(h2, false);
  assert.ok(!r.admitsHost("wrong") && r.admitsHost(r.key));
  t += KEPT + 1;
  assert.ok(r.admitsHost("wrong") && !r.tidy());
});

test("a guest that takes nothing is let go", () => {
  const line = () => ({ got: [], send(d) { this.got.push(d); }, close(c) { this.closed = c; } });
  const r = new Room("BCDFGH"), h = line(), g = line();
  r.openHost(h, null);
  r.openGuest(g);
  for (let i = 0; i < 30 && !g.closed; i++) r.fromHost(h, piece(0, Buffer.alloc(1_000_000)));
  assert.equal(g.closed, 4002);
});
