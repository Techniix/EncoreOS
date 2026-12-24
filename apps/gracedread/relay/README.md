# Game rooms

> **A copy.** The game rooms belong to Techniix/Grace-Dread (`relay/`) now. This
> folder stays only until Cloudflare, which puts it online at each push here,
> has been pointed there. Change nothing in it.

How two homes meet in one game without touching a router. The host's
computer opens a WebSocket to this small server and gets a **code** of six
letters; whoever types the code into *Join a Game* comes into the same room.
Every connection goes outward, so no port has to be opened anywhere.

An invitation is a link to `/j/CODE` here: a page that shows the code and
opens the game with it (`gracedread://join/CODE`).

The server hands bytes from one side to the other. It keeps nothing, has no
accounts, and only takes guests that speak the game's greeting.

| File | |
|---|---|
| `room.js` | The room itself, without anything of the server it runs on |
| `worker.js`, `wrangler.toml` | On Cloudflare: one Durable Object per room |
| `server.js` | On any computer with Node 20 or later |
| `test.js` | The same checks for both (`npm install && npm test`) |

The game's side is `../rooms.c`.

## Put it online

**Cloudflare** (the free plan is enough to begin with):

    npm install
    npx wrangler login
    npx wrangler deploy

The last command prints the address, `https://game-rooms.NAME.workers.dev`.
The game is built with it: `-DFW_ROOMS_ADDRESS=wss://game-rooms.NAME.workers.dev`.
For a try without building, set `GRACE_ROOMS` in the game's environment.

**Elsewhere:** `PORT=8787 node server.js` behind a proxy that does TLS, or
with a certificate of its own: `CERT=chain.pem KEY=key.pem PORT=443 node server.js`.

## What it costs

On Cloudflare's free plan (checked 2026-12-24) an account has 100,000
requests and 13,000 GB-seconds a day for Durable Objects, and 20 incoming
WebSocket messages count as one request. The game sends at most 25 messages
a second from the host, however many guests there are, and a room is counted
as 128 MB for as long as it is open. The time is what runs out first, after
about 28 hours of open rooms a day: some fifty matches of half an hour. Over
the limit new rooms fail until midnight UTC; nothing is charged.

## What is said

| Direction | Kind | |
|---|---|---|
| guest to room, room to guest | binary | The bytes of the game's own connection |
| host to room, room to host | binary | Pieces: guest (1 byte), length (4, little-endian), bytes |
| room to host | text | `code CODE KEY`, `in N`, `out N`, `ack N BYTES` |
| host to room | text | `out N`: send this guest away; `still`: a word so that the room stays open |
| guest to room | text | `ack BYTES`: how much it has taken; the host waits when 4 MB are on the way |

`GET /v1/host` opens a room, `GET /v1/host?code=CODE&key=KEY` the same one
again after a broken line (the code is kept for ten minutes), and
`GET /v1/join/CODE` comes in. A room ends when its host says goodbye, is not
heard of for 100 seconds, or after 16 hours.
