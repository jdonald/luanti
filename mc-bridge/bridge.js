'use strict'

// Luanti <-> Minecraft Java Edition bridge.
//
// One side: a Minecraft Java client (mineflayer / PrismarineJS) that connects
// to a real or test MC server and handles all the hard protocol details
// (login, configuration phase, compression, encryption, chunk decoding,
// entity tracking, chat).
//
// Other side: a tiny LMCB/JSON TCP server (see protocol.js) that a Luanti
// client connects to. We translate Minecraft world/entity/chat data into the
// small, easy-to-consume LMCB message set.
//
// Usage:
//   node bridge.js [--mc-host H] [--mc-port P] [--mc-user NAME]
//                  [--mc-version V] [--listen-port L] [--radius R]
//
// Defaults connect to a local testbed (see server.js) and listen on :30000.

const net = require('net')
const mineflayer = require('mineflayer')
const { Vec3 } = require('vec3')
const { encode, Decoder, PROTOCOL_VERSION } = require('./protocol')
const { categoryForBlockName, CATEGORIES } = require('./blockmap')

function parseArgs (argv) {
  const a = {
    mcHost: '127.0.0.1',
    mcPort: 25565,
    mcUser: 'BridgeBot',
    mcVersion: false, // false => auto-negotiate
    listenPort: 30000,
    radius: 3, // chunk radius around player to stream
    yPad: 40, // +/- vertical band around player to stream
    demoPlayers: 0 // emit N synthetic moving players (for testing avatars)
  }
  for (let i = 2; i < argv.length; i++) {
    const k = argv[i]
    const v = argv[i + 1]
    switch (k) {
      case '--mc-host': a.mcHost = v; i++; break
      case '--mc-port': a.mcPort = parseInt(v, 10); i++; break
      case '--mc-user': a.mcUser = v; i++; break
      case '--mc-version': a.mcVersion = v; i++; break
      case '--listen-port': a.listenPort = parseInt(v, 10); i++; break
      case '--radius': a.radius = parseInt(v, 10); i++; break
      case '--demo-players': a.demoPlayers = parseInt(v, 10); i++; break
      case '--y-pad': a.yPad = parseInt(v, 10); i++; break
    }
  }
  return a
}

const opts = parseArgs(process.argv)

// ---------------------------------------------------------------------------
// LMCB TCP server: Luanti clients connect here.
// ---------------------------------------------------------------------------
const clients = new Set()

function broadcast (msg) {
  const frame = encode(msg)
  for (const c of clients) {
    if (!c.destroyed) c.write(frame)
  }
}

let bot = null
let botReady = false
const sentColumns = new Set() // "cx,cz" already streamed at least once

const tcpServer = net.createServer((sock) => {
  console.log('[lmcb] luanti client connected', sock.remoteAddress)
  clients.add(sock)
  const dec = new Decoder()

  // Greet the new client with current state.
  sock.write(encode({
    t: 'hello',
    proto: PROTOCOL_VERSION,
    server: `${opts.mcHost}:${opts.mcPort}`,
    version: bot && bot.version ? bot.version : opts.mcVersion || 'unknown',
    username: opts.mcUser,
    ready: botReady
  }))
  if (botReady) {
    sendSpawn(sock)
    // re-stream known columns to the freshly connected client
    sentColumns.clear()
    streamAround(sock)
    sendAllPlayers(sock)
  }

  sock.on('data', (chunk) => {
    for (const msg of dec.push(chunk)) handleFromLuanti(msg)
  })
  sock.on('error', () => {})
  sock.on('close', () => {
    clients.delete(sock)
    console.log('[lmcb] luanti client disconnected')
  })
})

tcpServer.listen(opts.listenPort, () => {
  console.log(`[lmcb] listening on :${opts.listenPort}`)
})

function handleFromLuanti (msg) {
  if (!msg || !msg.t) return
  switch (msg.t) {
    case 'chat':
      if (bot && botReady && typeof msg.message === 'string') {
        bot.chat(msg.message)
      }
      break
    case 'move':
      // Optional: drive the bot from the Luanti player's position.
      if (bot && botReady && typeof msg.x === 'number') {
        // We don't pathfind; just look. Position teleport is restricted on
        // most servers, so we only update orientation for now.
        if (typeof msg.yaw === 'number' && typeof msg.pitch === 'number') {
          bot.look(msg.yaw, msg.pitch, false).catch(() => {})
        }
      }
      break
  }
}

// ---------------------------------------------------------------------------
// World streaming helpers
// ---------------------------------------------------------------------------

function sendSpawn (sockOrNull) {
  if (!bot || !bot.entity) return
  const p = bot.entity.position
  const msg = {
    t: 'spawn',
    x: p.x,
    y: p.y,
    z: p.z,
    yaw: bot.entity.yaw || 0,
    pitch: bot.entity.pitch || 0
  }
  if (sockOrNull) sockOrNull.write(encode(msg))
  else broadcast(msg)
}

// Run-length encode a flat array of small ints into [[count,val],...].
function rle (arr) {
  const out = []
  let cur = arr[0]
  let cnt = 1
  for (let i = 1; i < arr.length; i++) {
    if (arr[i] === cur) cnt++
    else { out.push([cnt, cur]); cur = arr[i]; cnt = 1 }
  }
  out.push([cnt, cur])
  return out
}

// Emit one 16x16x16 section. Returns true if it contained anything non-air.
function emitSection (sockOrNull, x0, y0, z0) {
  const blocks = new Array(4096)
  let nonAir = false
  let idx = 0
  for (let y = 0; y < 16; y++) {
    for (let z = 0; z < 16; z++) {
      for (let x = 0; x < 16; x++) {
        const b = bot.blockAt(new Vec3(x0 + x, y0 + y, z0 + z), false)
        const cat = b ? categoryForBlockName(b.name) : CATEGORIES.AIR
        if (cat !== CATEGORIES.AIR) nonAir = true
        blocks[idx++] = cat
      }
    }
  }
  if (!nonAir) return false
  const msg = { t: 'section', x: x0, y: y0, z: z0, rle: rle(blocks) }
  if (sockOrNull) sockOrNull.write(encode(msg))
  else broadcast(msg)
  return true
}

// Stream all sections in the configured radius/Y-band around the bot.
// If sockOrNull is given, send only to that socket; else broadcast.
//
// The block scan is heavy (thousands of lookups), so we yield to the event
// loop after every column. Otherwise we'd starve mineflayer's packet
// processing (keepalive, chat, entity updates) and effectively go "deaf".
let streaming = false
async function streamAround (sockOrNull) {
  if (!bot || !bot.entity) return
  if (sockOrNull == null && streaming) return // avoid overlapping broadcasts
  if (sockOrNull == null) streaming = true
  try {
    const p = bot.entity.position
    const pcx = Math.floor(p.x / 16)
    const pcz = Math.floor(p.z / 16)
    const yMin = Math.floor((p.y - opts.yPad) / 16) * 16
    const yMax = Math.floor((p.y + opts.yPad) / 16) * 16
    let sections = 0
    for (let cx = pcx - opts.radius; cx <= pcx + opts.radius; cx++) {
      for (let cz = pcz - opts.radius; cz <= pcz + opts.radius; cz++) {
        const key = `${cx},${cz}`
        if (sockOrNull == null && sentColumns.has(key)) continue
        const col = bot.world.getColumn ? bot.world.getColumn(cx, cz) : null
        if (!col) continue // column not loaded yet
        sentColumns.add(key)
        for (let y0 = yMin; y0 <= yMax; y0 += 16) {
          if (emitSection(sockOrNull, cx * 16, y0, cz * 16)) sections++
        }
        // Yield so incoming packets get processed between columns.
        await new Promise((r) => setImmediate(r))
      }
    }
    if (sections) console.log(`[world] streamed ${sections} non-air sections`)
  } finally {
    if (sockOrNull == null) streaming = false
  }
}

// ---------------------------------------------------------------------------
// Player / entity helpers
// ---------------------------------------------------------------------------

function sendPlayer (sockOrNull, id, name, pos, yaw, pitch) {
  const msg = { t: 'player', id, name, x: pos.x, y: pos.y, z: pos.z, yaw: yaw || 0, pitch: pitch || 0 }
  if (sockOrNull) sockOrNull.write(encode(msg))
  else broadcast(msg)
}

// Emit N synthetic players that walk in circles around the bot's spawn. Useful
// for exercising the Luanti client's avatar/nametag rendering without relying
// on the test server broadcasting real player entities.
function startDemoPlayers () {
  const base = bot.entity.position
  let t = 0
  console.log(`[demo] emitting ${opts.demoPlayers} synthetic players`)
  setInterval(() => {
    t += 0.1
    for (let i = 0; i < opts.demoPlayers; i++) {
      // Spread the avatars in a line a few blocks north (+Z) of spawn, with a
      // gentle bob/sway so movement updates are exercised too.
      const x = base.x + (i - (opts.demoPlayers - 1) / 2) * 2
      const z = base.z + 6
      const y = base.y + Math.sin(t + i) * 0.25
      broadcast({ t: 'player', id: 'demo' + i, name: 'DemoPlayer' + (i + 1), x, y, z, yaw: 180, pitch: 0 })
    }
  }, 200)
}

function sendAllPlayers (sockOrNull) {
  if (!bot) return
  // Iterate tracked entities; player entities carry a position once the
  // server sends their spawn packet (real servers do; some test servers
  // only sync the tab list, in which case there is no position to send).
  for (const id in bot.entities) {
    const e = bot.entities[id]
    if (!e || e.type !== 'player') continue
    const name = e.username || (e.player && e.player.username) || `player_${id}`
    if (name === bot.username) continue
    sendPlayer(sockOrNull, e.uuid || id, name, e.position, e.yaw, e.pitch)
  }
}

// ---------------------------------------------------------------------------
// Mineflayer bot wiring
// ---------------------------------------------------------------------------

function startBot () {
  console.log(`[mc] connecting to ${opts.mcHost}:${opts.mcPort} as ${opts.mcUser}`)
  bot = mineflayer.createBot({
    host: opts.mcHost,
    port: opts.mcPort,
    username: opts.mcUser,
    version: opts.mcVersion,
    auth: 'offline',
    hideErrors: false
  })

  bot.on('login', () => console.log(`[mc] logged in, version=${bot.version}`))

  bot.once('spawn', () => {
    botReady = true
    console.log('[mc] spawned at', bot.entity.position)
    broadcast({
      t: 'hello',
      proto: PROTOCOL_VERSION,
      server: `${opts.mcHost}:${opts.mcPort}`,
      version: bot.version,
      username: bot.username,
      ready: true
    })
    sendSpawn(null)
    // give chunks a moment to load, then stream
    setTimeout(() => { sentColumns.clear(); streamAround(null) }, 1500)
    // periodic streaming + player updates
    setInterval(() => streamAround(null), 3000)
    setInterval(() => sendAllPlayers(null), 1000)
    if (opts.demoPlayers > 0)
      startDemoPlayers()
    // heartbeat: keeps us observable and the connection active
    setInterval(() => {
      if (!bot || !bot.entity) return
      const n = Object.values(bot.players).filter((pl) => pl.entity && pl.username !== bot.username).length
      console.log(`[hb] pos=${bot.entity.position.floored()} players=${Object.keys(bot.players).length} visible=${n}`)
      bot.swingArm(undefined, true) // tiny activity to avoid idle kicks
    }, 5000)
  })

  bot.on('death', () => {
    console.log('[mc] bot died, respawning')
  })

  bot.on('move', () => sendSpawn(null))

  bot.on('blockUpdate', (oldB, newB) => {
    if (!newB || !newB.position) return
    const cat = categoryForBlockName(newB.name)
    broadcast({ t: 'block', x: newB.position.x, y: newB.position.y, z: newB.position.z, cat })
  })

  // Chat: handle both modern (chat events) and system messages.
  bot.on('messagestr', (message, position, jsonMsg, sender) => {
    console.log('[chat]', message)
    broadcast({ t: 'chat', from: '', message })
  })

  bot.on('playerJoined', (pl) => {
    if (pl.username === bot.username) return
    console.log('[player] joined', pl.username)
    broadcast({ t: 'chat', from: '', message: `* ${pl.username} joined` })
  })
  bot.on('playerLeft', (pl) => {
    broadcast({ t: 'player_leave', id: pl.uuid || pl.username })
    broadcast({ t: 'chat', from: '', message: `* ${pl.username} left` })
  })

  bot.on('kicked', (reason) => console.log('[mc] kicked:', reason))
  bot.on('error', (err) => console.log('[mc] error:', err.message))
  bot.on('end', (reason) => {
    botReady = false
    console.log('[mc] disconnected:', reason, '- reconnecting in 5s')
    setTimeout(startBot, 5000)
  })
}

startBot()

process.on('SIGINT', () => { console.log('\nbye'); process.exit(0) })
