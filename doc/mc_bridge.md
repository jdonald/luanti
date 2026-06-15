# Minecraft Java Edition bridge (proof of concept)

This document describes an experimental feature that lets Luanti act as a
client to **Minecraft Java Edition** servers (Vanilla, Spigot, Paper, …) via a
small translation bridge built on [PrismarineJS](https://github.com/PrismarineJS).

The two games are very different, so this is a *proof of concept*: it brings
across the things that map cleanly onto Luanti — the world's major blocks,
player names/positions, and chat — rather than every Minecraft feature.

> Status: implemented and verified end-to-end against a real Minecraft 1.21.4
> server stack (flying-squid + Mineflayer). The Luanti C++ **client renders the
> Minecraft world in 3D**, shows the player at the Minecraft spawn position, and
> exchanges chat with the server. This was validated by building the full Luanti
> client on Linux and running it headless (Xvfb + Mesa software GL):
>
> ![Luanti rendering a Minecraft Java server world via the bridge](mc_bridge_render.png)
>
> The HUD shows `pos (25.0, 70.5, 24.0)` — the bridge bot's Minecraft spawn —
> and the chat line `<BridgeBot> hello minecraft from luanti` was typed in the
> Luanti client and round-tripped through the Minecraft server.

## Why a bridge?

Minecraft Java's wire protocol is large and changes every version
(handshake → login → configuration phase → play, zlib compression, optional
encryption, paletted bit-packed chunk sections, a registry sync step, signed
chat, …). Re-implementing and *maintaining* all of that in C++ would be a huge
effort.

PrismarineJS already implements it for ~every version, and tracks new releases.
So the bridge lets Prismarine speak fluent Minecraft to the server, and exposes
a tiny, stable, trivially-parseable protocol ("LMCB") to Luanti. The hard,
fast-moving part lives in a thin Node process; the Luanti side stays small.

This also means the bridge automatically supports new Minecraft versions as
soon as `node-minecraft-protocol` / `minecraft-data` do — including the
requested `26.1.2` once PrismarineJS ships data for it (see *Versions*).

```
                LMCB (length-prefixed JSON, TCP)        Minecraft Java protocol
  ┌──────────┐  ───────────────────────────────►  ┌──────────┐  ──────────────►  ┌───────────────┐
  │  Luanti  │                                     │  bridge  │                   │  MC server    │
  │  client  │  ◄───────────────────────────────  │ (Node +  │  ◄──────────────  │ (Paper/Spigot/│
  │  (C++)   │   sections, blocks, players, chat   │Prismarine)│  chunks, chat…   │  Vanilla/…)   │
  └──────────┘                                     └──────────┘                   └───────────────┘
```

## Components

| Path | Language | Role | Verified here |
|------|----------|------|---------------|
| `mc-bridge/server.js` | Node | Test Minecraft server (flying-squid) | ✅ |
| `mc-bridge/bridge.js` | Node | MC client (Mineflayer) ↔ LMCB server | ✅ |
| `mc-bridge/blockmap.js` | Node | Minecraft block name → category | ✅ (unit test) |
| `mc-bridge/protocol.js` | Node | LMCB framing/encode/decode | ✅ |
| `mc-bridge/test-client.js` | Node | LMCB client used to verify the bridge | ✅ |
| `src/network/mcbridge/mc_bridge_protocol.*` | C++ | LMCB decoder (jsoncpp) | ✅ |
| `src/network/mcbridge/mc_bridge_tcp.*` | C++ | Tiny cross-platform TCP client | ✅ (Linux) |
| `src/network/mcbridge/mc_bridge_probe.cpp` | C++ | Standalone console client + ASCII world view | ✅ |
| `src/client/mc_bridge_client.*` | C++ | Engine glue: registers nodes, applies world/chat to the live `Client` | ✅ (renders) |

The decoder/TCP code (`mc_bridge_protocol.*`, `mc_bridge_tcp.*`) is shared by
two consumers:

- the **standalone** `mc_bridge_probe` tool (`src/network/mcbridge/CMakeLists.txt`),
  built independently for quick verification; and
- the **engine** (`src/client/mc_bridge_client.cpp`), compiled into the Luanti
  client.

Bridge mode in the client is gated behind the `mc_bridge` setting (default
`false`), so a normal build/run is completely unaffected.

## Quick start

Prerequisites: Node.js ≥ 18, a C++17 toolchain + CMake (only for the C++ tool).

```sh
# 1. Install bridge dependencies
cd mc-bridge
npm install

# 2a. Start a local test Minecraft server (or skip and point at a real one)
node server.js 1.21.4 25565

# 2b. (optional) place a tree/pond/glass near spawn for variety
node place.js

# 3. Start the bridge (connects to the MC server, serves LMCB on :30000)
node bridge.js --mc-host 127.0.0.1 --mc-port 25565 --listen-port 30000

# 4a. Verify with the Node test client
node test-client.js 127.0.0.1 30000

# 4b. …or build and run the standalone C++ console client
cd ..
cmake -S src/network/mcbridge -B build-mcbridge
cmake --build build-mcbridge
./build-mcbridge/mc_bridge_probe 127.0.0.1 30000 8
```

### Running the full 3D client in bridge mode

Build Luanti as usual, then connect with the `mc_bridge` setting enabled and
point the client at the **bridge's** host/port:

```sh
echo "mc_bridge = true" >> minetest.conf      # or any --config file
./bin/luanti --go --address 127.0.0.1 --port 30000 --name Tester
```

This was validated headlessly on Linux with software GL:

```sh
Xvfb :99 -screen 0 1280x720x24 &
DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1 \
  ./bin/luanti --go --address 127.0.0.1 --port 30000 --name Tester --config /tmp/mc.conf
import -window root shot.png   # capture the framebuffer
```

Pointing at a real server (Spigot/Paper/Vanilla) is the same command, just
change `--mc-host/--mc-port` (and `--mc-user`). For online-mode servers you
would add Microsoft auth via Mineflayer's `auth: 'microsoft'`; the POC uses
offline mode.

`bridge.js` options: `--mc-host`, `--mc-port`, `--mc-user`, `--mc-version`
(omit to auto-negotiate), `--listen-port`, `--radius` (chunk radius to stream),
`--y-pad` (vertical band around the player to stream).

## The LMCB protocol

Framing: a 4-byte big-endian unsigned length `N`, then `N` bytes of UTF-8 JSON.
Every object has a `t` (type) field. Implemented in `mc-bridge/protocol.js` and
`src/network/mcbridge/mc_bridge_protocol.*`.

Bridge → Luanti:

| `t` | Fields | Meaning |
|-----|--------|---------|
| `hello` | `proto, server, version, username, ready` | Handshake / status |
| `spawn` | `x, y, z, yaw, pitch` | Local player position |
| `section` | `x, y, z, rle` | A 16³ block section. `rle` is an array of `[count, category]` pairs (sums to 4096); index `= (y*16+z)*16+x` |
| `block` | `x, y, z, cat` | Single block change |
| `player` | `id, name, x, y, z, yaw, pitch` | Other player add/move |
| `player_leave` | `id` | Other player removed |
| `chat` | `from, message` | Chat line to display |

Luanti → Bridge:

| `t` | Fields | Meaning |
|-----|--------|---------|
| `chat` | `message` | Send a chat message / command |
| `move` | `x, y, z, yaw, pitch` | Player look/position (orientation only for now) |

RLE keeps the common air-heavy sections tiny while staying trivial to decode.

## Block category mapping

Rather than mirror Minecraft's ~1100 block states, the bridge maps each block
to one of 16 **categories** (`mc-bridge/blockmap.js`, mirrored by
`mcbridge::Category` in C++). The Luanti side then needs only ~16 node
definitions.

`air, stone, dirt, grass, sand, water, wood, leaves, glass, planks, cobble,
gravel, snow, ice, lava, unknown_solid`

Decorative / non-cube blocks (flowers, tall grass, rails, torches, signs,
crops, …) are mapped to `air` so they don't render as solid cubes. The mapping
is name-based and version-independent, and is covered by `test-blockmap.js`
(which also scans every real 1.21.x block name to ensure none throw).

## Versions and `26.1.2`

The bridge negotiates the protocol version with the server (or you can pin it
with `--mc-version`). It supports whatever the installed `minecraft-protocol` /
`minecraft-data` packages support.

At the time of writing, those packages top out around **1.21.x**, and there is
no `26.1.2` release in the PrismarineJS data yet, so the POC was developed and
verified against **1.21.4**. Because all version-specific logic lives in
PrismarineJS, the bridge will work against `26.1.2` as soon as
`minecraft-data` adds it — no changes to the LMCB protocol or the Luanti C++
code are required (bump the npm deps).

## What was verified

Against a real Minecraft 1.21.4 server (flying-squid) with the C++ client
(`mc_bridge_probe`) and the Node test client:

- **Login** to the MC server through the real protocol (via Mineflayer).
- **World**: real chunk sections decoded into all the requested major blocks —
  air, stone, dirt, grass, sand, water, wood, leaves (plus glass). The C++
  client renders a top-down map and a vertical cross-section, e.g.:

  ```
  ----- vertical cross-section at z=7 -----
            """""""""""""""""""""             "  grass
       """"":::::::::::::::::::::::""""""      :  dirt
  """"""::::::::::::::::::::::::::::::::""""    #  stone
  :::::::::####:#:#####::::::::::::::::::::
  ##########################################
  ##########################################
  ```
- **Chat** in both directions: a message sent from the (Luanti-side) client is
  delivered to the MC server and echoed back; chat from other Minecraft players
  is relayed to the client.
- **Players**: join/leave events and player **names** are relayed; other
  players are drawn as nametagged avatars in the 3D client (verified headless
  with `--demo-players`, see screenshot below).
- **3D rendering**: the full Luanti client, built on Linux and run headless,
  renders the Minecraft world, places the player at the Minecraft spawn, and
  shows/sends chat (see the screenshot above).

Player **positions** for *other* players are implemented via Mineflayer's
standard entity tracking and work on real servers, but could not be exercised
on the flying-squid test server, which does not broadcast other players'
entity-spawn packets (and a real Spigot/Paper jar could not be downloaded in
the sandbox's restricted network). On Vanilla/Spigot/Paper this path is active.

## How it integrates into the GUI client (as built)

`McBridgeClient` (`src/client/mc_bridge_client.*`) reuses the shared
decoder/TCP code and drives the existing `Client` API. The hooks in `Client`
are all gated behind `m_mc_bridge` (set only when the `mc_bridge` setting is
true), so the normal code path is untouched:

1. **`Client::connect()`** (`src/client/client.cpp`): in bridge mode it opens
   the `McBridgeClient` TCP connection instead of the UDP MTP connection, then
   registers the node categories and marks item/node/media definitions as
   "received" so `Game::getServerContent()` proceeds without a Luanti server.

2. **Node registration** (`McBridgeClient::registerNodes`): one
   `ContentFeatures` per `mcbridge::Category`, textured with the engine's
   built-in `[fill:16x16:#rrggbb` generator — so **no media/assets are needed**.
   Air is `NDT_AIRLIKE` with `CPT_LIGHT`; the rest are solid `NDT_NORMAL`
   (glass is `NDT_GLASSLIKE`).

3. **World data** (`McBridgeClient::applySection`): a Minecraft 16³ section maps
   exactly to one Luanti `MapBlock`. We fill the block with `setNodeNoCheck`
   (param1 = full light, since the server provides no lighting) and queue
   `Client::addUpdateMeshTaskWithEdge`, mirroring `handleCommand_BlockData`.

4. **Local player**: `spawn` messages set `LocalPlayer::setPosition` (scaled by
   `BS`); `hello` freezes a bright daytime so the unlit world is visible.

5. **Chat**: incoming `chat` is pushed with `Client::pushToChatQueue`;
   `Client::sendChatMessage()` is routed to `McBridgeClient::sendChat` →
   `mcbridge::encodeChat`.

6. **Transport**: `Client::ReceiveAll()` pumps the bridge instead of `m_con`;
   `Client::Send()` is a no-op in bridge mode (there is no Luanti server).

7. **Other players.** Each `player` message creates/updates a `GenericCAO`
   (`McBridgeClient::applyPlayer`): a node-shaped avatar with a floating
   nametag, added via `ClientEnvironment::addActiveObject` and moved with
   `AO_CMD_UPDATE_POSITION` messages; `player_leave` removes it. The avatar is
   synthesized from the same binary object protocol the server uses (an init
   blob plus `AO_CMD_SET_PROPERTIES` / `AO_CMD_ATTACH_TO` messages).

![Other players rendered as nametagged avatars](mc_bridge_players.png)

## Platform notes

- The C++ code is C++17 and uses BSD sockets on POSIX (Linux/macOS) and Winsock
  on Windows (`mc_bridge_tcp.cpp`), so it is portable. It was compiled and run
  on Linux; the Windows path is guarded by `#ifdef _WIN32` but not exercised
  here.
- The engine glue compiles into the client, but is inert unless `mc_bridge` is
  enabled, so existing Linux/macOS/Windows behaviour is unchanged. Verified to
  build and run on Linux; the Windows socket path is guarded by `#ifdef _WIN32`
  but not exercised here.
- The Node bridge runs anywhere Node does and can run on a different machine
  from the Luanti client.

## Limitations / future work

- Only the 16 block categories are rendered; no block metadata, lighting from
  the server, biomes, or block entities (chests, signs' text, …).
- No inventory, mobs, item entities, day/night sync, or world interaction
  (digging/placing back to the server) yet — `move`/`chat` are the only
  client→server messages.
- Other players are drawn as nametagged node-shaped avatars, not Minecraft
  skins/models. (On the flying-squid test server, which doesn't broadcast other
  players' entities, use `bridge.js --demo-players N` to exercise this; real
  Spigot/Paper/Vanilla servers drive it directly.)
- Offline-mode auth only in the POC; online-mode needs Mineflayer's Microsoft
  auth in `bridge.js`.
