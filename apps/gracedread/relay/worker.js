// The rooms on Cloudflare: one Durable Object for each code (room.js).
//
//   GET /v1/host                      a WebSocket; opens a room under a new code
//   GET /v1/host?code=CODE&key=KEY    the same room again, after a broken line
//   GET /v1/join/CODE                 a WebSocket; comes into that room
//   GET /j/CODE                       an invitation: a page that opens the game
//   GET /                             a word for people who look here
//
// SPDX-License-Identifier: MIT
import { DurableObject } from "cloudflare:workers";
import { PAGE_HEADERS, Room, invitation, invited, newCode, readCode } from "./room.js";

const say = (status, text) => new Response(text + "\n", { status, headers: { "content-type": "text/plain; charset=utf-8" } });

export class GameRoom extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.room = null;
    this.watch = null;
  }

  async fetch(request) {
    const url = new URL(request.url);
    const code = url.searchParams.get("room");
    this.room ??= new Room(code);
    const room = this.room, hosting = url.pathname === "/host", key = url.searchParams.get("key");
    if (hosting) {
      if (!room.admitsHost(key)) return say(409, "taken");
    } else {
      const why = room.refusesGuest();
      if (why) return say(why === "full" ? 409 : 404, why);
    }
    const [theirs, ours] = Object.values(new WebSocketPair());
    ours.accept();
    ours.binaryType = "arraybuffer";
    const line = {
      send: (d) => { try { ours.send(d); } catch { /* the close event tells */ } },
      close: (c, r) => { try { ours.close(c, r); } catch { /* closed already */ } },
    };
    if (hosting) {
      room.openHost(line, key);
      ours.addEventListener("message", (e) => room.fromHost(line, e.data));
      const gone = (e) => { room.hostGone(line, e.code === 1000); this.rest(); };
      ours.addEventListener("close", (e) => { line.close(1000, ""); gone(e); });
      ours.addEventListener("error", () => gone({ code: 1006 }));
      // the object lives while its lines do; this ends one that has gone silent
      this.watch ??= setInterval(() => { room.tidy(); this.rest(); }, 30_000);
    } else {
      const n = room.openGuest(line);
      ours.addEventListener("message", (e) => room.fromGuest(n, line, e.data));
      ours.addEventListener("close", () => { room.guestGone(n, line); line.close(1000, ""); });
      ours.addEventListener("error", () => room.guestGone(n, line));
    }
    return new Response(null, { status: 101, webSocket: theirs });
  }

  // nobody here: let the object go. A code kept for its host goes with it when
  // Cloudflare puts the object away, a while later
  rest() {
    if (!this.room.host && this.watch) {
      clearInterval(this.watch);
      this.watch = null;
    }
  }
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname === "/") return say(200, "Game rooms. Nothing to see here: the game talks to this address by itself.");
    const asked = invited(url.pathname);
    if (asked) return new Response(invitation(asked), { headers: PAGE_HEADERS });
    if (request.headers.get("upgrade")?.toLowerCase() !== "websocket") return say(426, "this address speaks WebSocket");
    const who = request.headers.get("cf-connecting-ip") ?? "?";
    if (env.DOOR && !(await env.DOOR.limit({ key: who })).success) return say(429, "too many tries");
    const to = (code, path) => {
      const u = new URL(`https://room${path}`);
      u.searchParams.set("room", code);
      return env.ROOMS.get(env.ROOMS.idFromName(code)).fetch(new Request(u, request));
    };
    if (url.pathname === "/v1/host") {
      const again = readCode(url.searchParams.get("code")), key = url.searchParams.get("key") ?? "";
      if (again && /^[0-9a-f]{32}$/.test(key)) {
        const r = await to(again, `/host?key=${key}`);
        if (r.status !== 409) return r;
      }
      for (let i = 0; i < 5; i++) {
        const r = await to(newCode(), "/host");
        if (r.status !== 409) return r;
      }
      return say(503, "no free code");
    }
    const m = /^\/v1\/join\/([^/]{1,16})$/.exec(url.pathname);
    const code = m && readCode(decodeURIComponent(m[1]));
    return code ? to(code, "/join") : say(404, "nobody");
  },
};
