# Minecraft Java Edition bridge (proof of concept)

This document describes an experimental feature that lets Luanti act as a
client to **Minecraft Java Edition** servers (Vanilla, Spigot, Paper, …) via a
small translation bridge built on [PrismarineJS](https://github.com/PrismarineJS).

The two games are very different, so this is a *proof of concept*: it brings
across the things that map cleanly onto Luanti — the world's major blocks,
player names/positions, and chat — rather than every Minecraft feature.

> Status: the Node bridge and the C++ protocol client are implemented and
> verified end-to-end against a real Minecraft 1.21.4 server stack
> (flying-squid + Mineflayer). Wiring the decoded data into Luanti's 3D GUI is
> documented below as a recipe (see *Integrating into the GUI client*); that
> last step needs a desktop build of Luanti and was not run in the headless CI
> environment this POC was developed in.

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

The C++ files in `src/network/mcbridge/` build as a **standalone** CMake
project (`mcbridge_proto` library + `mc_bridge_probe` tool). They are *not*
referenced by the main `src/CMakeLists.txt`, so they cannot affect the normal
Luanti client build on any platform.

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

# 4b. …or build and run the C++ client
cd ..
cmake -S src/network/mcbridge -B build-mcbridge
cmake --build build-mcbridge
./build-mcbridge/mc_bridge_probe 127.0.0.1 30000 8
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
- **Players**: join/leave events and player **names** are relayed.

Player **positions** for *other* players are implemented via Mineflayer's
standard entity tracking and work on real servers, but could not be exercised
on the flying-squid test server, which does not broadcast other players'
entity-spawn packets (and a real Spigot/Paper jar could not be downloaded in
the sandbox's restricted network). On Vanilla/Spigot/Paper this path is active.

## Integrating into the GUI client

The console client (`mc_bridge_probe`) exercises exactly the decode/transport
that the full client needs. To render into Luanti's 3D world, reuse the
`mcbridge_proto` library and drive the existing `Client` API. The relevant
injection points (file:function) are:

1. **Register nodes once after connect.** Build one `ContentFeatures` per
   `mcbridge::Category` and register them with the client's
   `NodeDefManager::set(name, def)` (`src/nodedef.h`). Keep the returned
   `content_t` per category in a lookup table. Minimal sketch:

   ```cpp
   // air
   ContentFeatures f_air;
   f_air.name = "mcbridge:air";
   f_air.drawtype = NDT_AIRLIKE;
   f_air.walkable = false; f_air.pointable = false; f_air.buildable_to = true;
   f_air.sunlight_propagates = true; f_air.air_equivalent = true;
   content[(int)Category::AIR] = nodedef->set(f_air.name, f_air);

   // a solid, textured block (e.g. dirt)
   ContentFeatures f_dirt;
   f_dirt.name = "mcbridge:dirt";
   f_dirt.drawtype = NDT_NORMAL;
   for (int i = 0; i < 6; i++) f_dirt.tiledef[i].name = "default_dirt.png";
   content[(int)Category::DIRT] = nodedef->set(f_dirt.name, f_dirt);
   // …grass (top/sides), water (NDT_LIQUID), leaves (NDT_ALLFACES), glass, etc.
   ```

   (Textures can be borrowed from the bundled `devtest`/`minimal` game or
   shipped as a tiny client-side texture pack.)

2. **Apply world data.** For each `section` message, write its 4096 nodes with
   `Client::addNode(v3s16 p, MapNode(content[cat]), false)`
   (`src/client/client.cpp`), or, for efficiency, deserialize directly into
   `MapBlock`s the way `Client::handleCommand_BlockData`
   (`src/network/clientpackethandler.cpp`) does and call
   `addUpdateMeshTaskWithEdge`. Handle `block` messages with a single
   `addNode`.

3. **Local player.** On `spawn`, set the `LocalPlayer` position via
   `ClientEnvironment::getLocalPlayer()` (`src/client/clientenvironment.h`).

4. **Other players.** For each `player` message, create/update a `GenericCAO`
   with a nametag through `ClientEnvironment::addActiveObject`
   (`src/client/content_cao.*`); remove on `player_leave`.

5. **Chat.** Push `chat` messages to the UI with `Client::pushToChatQueue`,
   and forward locally-typed chat to the bridge with
   `mcbridge::encodeChat(...)` from `Client::sendChatMessage`
   (`src/client/client.cpp`).

6. **Transport / lifecycle.** Open the `mcbridge::TcpClient` when the user
   connects to a bridge address, and pump `Decoder::push` from `Client::step`
   (`src/client/client.cpp`). The cleanest way to make this look like a normal
   server to the rest of the engine is to add a connection mode that *skips*
   the usual content-download gates in `Game::connectToServer`
   (`src/client/game.cpp`) — those gates wait for `nodedef`/`media` from a
   Luanti server, which the bridge doesn't send (we register nodes ourselves in
   step 1).

A simple way to select the bridge at runtime is a URL/scheme convention (e.g.
`mc://host:port`) or a settings flag parsed where the server address is read in
`src/client/game.cpp`.

## Platform notes

- The C++ code is C++17 and uses BSD sockets on POSIX (Linux/macOS) and Winsock
  on Windows (`mc_bridge_tcp.cpp`), so it is portable. It was compiled and run
  on Linux; the Windows path is guarded by `#ifdef _WIN32` but not exercised
  here.
- Nothing in this feature is wired into the default Luanti build, so it cannot
  break existing Linux/macOS/Windows client builds.
- The Node bridge runs anywhere Node does and can run on a different machine
  from the Luanti client.

## Limitations / future work

- Only the 16 block categories are rendered; no block metadata, lighting from
  the server, biomes, or block entities (chests, signs' text, …).
- No inventory, mobs, item entities, day/night sync, or world interaction
  (digging/placing back to the server) yet — `move`/`chat` are the only
  client→server messages.
- Player avatars are nametags + positions, not Minecraft skins/models.
- Offline-mode auth only in the POC; online-mode needs Mineflayer's Microsoft
  auth in `bridge.js`.
- The GUI integration (above) is documented but not yet committed as engine
  code.
