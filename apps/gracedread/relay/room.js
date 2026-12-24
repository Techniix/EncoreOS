// Game rooms: one room per match, found by a short code.
//
// A match has one host and up to seven guests. None of them can reach the
// others directly without changes to a router, but each can open a WebSocket
// to a server. The host opens a room and gets a code; a guest who knows the
// code comes in; the room hands the bytes of each guest to the host and the
// other way round. It understands no more of the game than its greeting.
//
// This file is the room itself, without anything of the server it runs on:
// worker.js runs it as a Cloudflare Durable Object, server.js on any computer
// with Node. A "line" is what either gives it: { send(string | Uint8Array),
// close(code, reason) }.
//
// What travels (README.md):
//   binary, guest <-> room   the guest's bytes, as they are
//   binary, host <-> room    pieces: guest (1 byte), length (4, little-endian), bytes
//   text, room -> host       "code CODE KEY", "in N", "out N", "ack N BYTES"
//   text, host -> room       "out N"
//   text, guest -> room      "ack BYTES", what it has taken so far
//
// SPDX-License-Identifier: MIT

export const GUESTS = 7;
export const MAX_MESSAGE = 1 << 20;        // one WebSocket message
export const MAX_UNREAD = 24 << 20;        // sent to a guest and not taken yet
export const QUIET = 100_000;              // ms without a word from the host: over
export const KEPT = 10 * 60_000;           // ms a code is kept for a host whose line broke
export const LONGEST = 16 * 3600_000;      // ms a room lives at most

// no vowels and nothing that looks like something else: a code spells no word
// and can be read out over the telephone
export const LETTERS = "BCDFGHJKLMNPQRSTVWXZ346789";
export const CODE = 6;

export function newCode(random = (n) => crypto.getRandomValues(new Uint8Array(n))) {
  let s = "";
  while (s.length < CODE)
    for (const b of random(16))
      // 234 = 9 * 26: every letter as likely as any other
      if (b < 234 && s.length < CODE) s += LETTERS[b % LETTERS.length];
  return s;
}

// as people type it: lower case, with a dash or spaces; null if it cannot be one
export function readCode(text) {
  const s = String(text ?? "").toUpperCase().replace(/[\s-]/g, "");
  return s.length === CODE && [...s].every((c) => LETTERS.includes(c)) ? s : null;
}

// the page behind an invitation's link: it opens the game, or says how to
// come in by hand. Only a code that readCode has read gets into it
export const GAME = "https://github.com/Techniix/EncoreOS/releases";
export const PAGE_HEADERS = {
  "content-type": "text/html; charset=utf-8",
  "content-security-policy": "default-src 'none'; style-src 'unsafe-inline'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'",
  "referrer-policy": "no-referrer",
  "x-content-type-options": "nosniff",
  "cache-control": "public, max-age=300",
};
export function invitation(code) {
  const said = `${code.slice(0, 3)}-${code.slice(3)}`;
  return `<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="robots" content="noindex">
<title>Join a game of Grace &amp; Dread</title>
<meta property="og:title" content="Join a game of Grace &amp; Dread">
<meta property="og:description" content="Code ${said}. Up to eight gods, one sky.">
<style>
  body { margin: 0; min-height: 100vh; display: grid; place-items: center; background: #1b1430; color: #f1e6cf; font: 17px/1.5 Georgia, serif; }
  main { max-width: 26rem; padding: 2rem 1.25rem; text-align: center; }
  h1 { font-size: 1.7rem; font-weight: normal; margin: 0 0 .25rem; color: #f3c969; }
  .code { font: 700 2.4rem/1.2 ui-monospace, Consolas, monospace; letter-spacing: .08em; margin: 1.25rem 0; color: #fff; }
  .go { display: inline-block; padding: .7rem 1.6rem; border-radius: 6px; background: #6b3fb5; color: #fff; text-decoration: none; }
  .go:hover, .go:focus-visible { background: #7f52cb; }
  p { margin: 1rem 0; } a { color: #c9b3f5; } small { color: #b5a9c9; font-size: .9rem; }
</style></head><body><main>
<h1>You are invited to a game</h1>
<div>Grace &amp; Dread: The Eightfold Sky</div>
<div class="code">${said}</div>
<p><a class="go" href="gracedread://join/${code}">Open the game</a></p>
<p><small>If nothing opens, start the game yourself, choose <b>Join a Game</b>, then <b>Join with a code</b>, and type the code above.</small></p>
<p><small>No game yet? <a href="${GAME}">Get it here</a>. The code works while your friend's table is open.</small></p>
</main></body></html>
`;
}
// the code in "/j/CODE", or null
export function invited(path) {
  const m = /^\/j\/([A-Za-z0-9-]{6,8})\/?$/.exec(path);
  return m && readCode(m[1]);
}

export function newKey(random = (n) => crypto.getRandomValues(new Uint8Array(n))) {
  return [...random(16)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

// the first message of a guest is the game's greeting: type 1, its length, "FWHI"
function greets(b) {
  return b.length >= 9 && b[0] === 1 && b[5] === 0x46 && b[6] === 0x57 && b[7] === 0x48 && b[8] === 0x49;
}

function bytes(data) {
  return data instanceof Uint8Array ? data : new Uint8Array(data);
}

export class Room {
  constructor(code, now = () => Date.now()) {
    this.code = code;
    this.now = now;
    this.key = null;
    this.host = null;
    this.guests = new Array(GUESTS).fill(null);   // { line, greeted, sent, taken }
    this.born = this.heard = this.lost = now();
  }

  // whether the code is spoken for
  get taken() {
    return this.host !== null || (this.key !== null && this.now() - this.lost < KEPT);
  }

  // whether a host with this key may open it: a new one if it is free, the old one again
  admitsHost(key) {
    return this.key !== null && key === this.key ? true : !this.taken;
  }

  openHost(line, key) {
    if (this.key === null || key !== this.key) {
      this.key = newKey();
      this.born = this.now();
    } else if (this.host) {
      const old = this.host;
      this.host = null;
      this.emptyOut("the host came anew");
      old.close(4001, "opened again elsewhere");
    }
    this.host = line;
    this.heard = this.now();
    line.send(`code ${this.code} ${this.key}`);
  }

  // why a guest cannot come in, or null
  refusesGuest() {
    if (!this.host) return "nobody";
    return this.guests.includes(null) ? null : "full";
  }

  openGuest(line) {
    const n = this.guests.indexOf(null);
    if (n < 0 || !this.host) return -1;
    this.guests[n] = { line, greeted: false, sent: 0, taken: 0 };
    this.host.send(`in ${n}`);
    return n;
  }

  fromHost(line, data) {
    if (line !== this.host) return;
    this.heard = this.now();
    if (typeof data === "string") {
      const m = /^out ([0-6])$/.exec(data);
      if (m) this.dropGuest(+m[1], 4000, "the host closed it", false);
      return;
    }
    const b = bytes(data);
    if (b.length > MAX_MESSAGE) return this.endHost("too large");
    // one guest may be named several times: its pieces go out as one message
    const parts = new Map();
    for (let at = 0; at < b.length;) {
      if (at + 5 > b.length) return this.endHost("cut short");
      const n = b[at], len = (b[at + 1] | (b[at + 2] << 8) | (b[at + 3] << 16) | (b[at + 4] << 24)) >>> 0;
      at += 5;
      if (n >= GUESTS || at + len > b.length) return this.endHost("cut short");
      if (this.guests[n]) {
        if (!parts.has(n)) parts.set(n, []);
        parts.get(n).push(b.subarray(at, at + len));
      }
      at += len;
    }
    for (const [n, list] of parts) {
      const g = this.guests[n];
      const total = list.reduce((s, p) => s + p.length, 0);
      if (!g || !total) continue;
      g.sent += total;
      if (g.sent - g.taken > MAX_UNREAD) {
        this.dropGuest(n, 4002, "too slow");
        continue;
      }
      let whole = list[0];
      if (list.length > 1) {
        whole = new Uint8Array(total);
        let o = 0;
        for (const p of list) whole.set(p, o), o += p.length;
      }
      g.line.send(whole);
    }
  }

  fromGuest(n, line, data) {
    const g = this.guests[n];
    if (!g || g.line !== line || !this.host) return;
    if (typeof data === "string") {
      const m = /^ack (\d{1,15})$/.exec(data);
      if (m && +m[1] > g.taken && +m[1] <= g.sent) {
        g.taken = +m[1];
        this.host.send(`ack ${n} ${g.taken}`);
      }
      return;
    }
    const b = bytes(data);
    if (!b.length) return;
    if (b.length > MAX_MESSAGE || (!g.greeted && !greets(b))) return this.dropGuest(n, 4003, "not a game");
    g.greeted = true;
    const f = new Uint8Array(5 + b.length);
    f[0] = n;
    new DataView(f.buffer).setUint32(1, b.length, true);
    f.set(b, 5);
    this.host.send(f);
  }

  dropGuest(n, code, reason, tell = true) {
    const g = this.guests[n];
    if (!g) return;
    this.guests[n] = null;
    if (tell && this.host) this.host.send(`out ${n}`);
    g.line.close(code, reason);
  }

  guestGone(n, line) {
    if (this.guests[n]?.line === line) this.dropGuest(n, 1000, "");
  }

  emptyOut(reason) {
    for (let n = 0; n < GUESTS; n++) this.dropGuest(n, 4004, reason, false);
  }

  // the host's line broke or it said goodbye; bye: the code is free at once
  hostGone(line, bye) {
    if (line !== this.host) return;
    this.host = null;
    this.lost = this.now();
    if (bye) this.key = null;
    this.emptyOut("the host left");
  }

  endHost(reason) {
    const h = this.host;
    this.hostGone(h, true);
    h?.close(4003, reason);
  }

  // now and then: ends what has been quiet too long. True while there is anything to keep
  tidy() {
    const t = this.now();
    if (this.host && (t - this.heard > QUIET || t - this.born > LONGEST)) this.endHost("quiet too long");
    return this.taken;
  }
}
