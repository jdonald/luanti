# Luanti ↔ Minecraft Java Edition bridge

A Node.js bridge that lets a Luanti client connect to **Minecraft Java
Edition** servers (Vanilla / Spigot / Paper / …) via
[PrismarineJS](https://github.com/PrismarineJS).

Prismarine handles the real (and fast-moving) Minecraft protocol; the bridge
re-exposes the world, players and chat over a tiny length-prefixed JSON
protocol ("LMCB") that Luanti's C++ client can parse easily.

See [`../doc/mc_bridge.md`](../doc/mc_bridge.md) for the full design, the LMCB
protocol spec, verification results, and how it wires into the GUI client.

## Setup

```sh
npm install
```

## Run

```sh
# Test Minecraft server (flying-squid); or point the bridge at a real server.
npm run server -- 1.21.4 25565

# (optional) place a tree/pond/glass near spawn for some variety
npm run place

# The bridge: connect to the MC server, serve LMCB on :30000
npm run bridge -- --mc-host 127.0.0.1 --mc-port 25565 --listen-port 30000

# Verify with the Node test client (or use the C++ mc_bridge_probe)
npm run test-client -- 127.0.0.1 30000
```

Against a real server, just change `--mc-host/--mc-port/--mc-user`. For
online-mode servers, switch `auth: 'offline'` to Microsoft auth in `bridge.js`.

## Test

```sh
npm test          # deterministic block-category mapping unit test
```

## Files

- `server.js` — flying-squid test Minecraft server
- `bridge.js` — Mineflayer MC client ↔ LMCB TCP server (the bridge)
- `blockmap.js` — Minecraft block name → category mapping
- `protocol.js` — LMCB framing (encode/decode)
- `test-client.js` — LMCB client that prints a world/chat/player summary
- `test-blockmap.js` — unit test for the block mapping
- `place.js` — demo helper that builds a tree/pond near spawn

`node_modules/` is git-ignored; run `npm install` to populate it.
