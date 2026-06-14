'use strict'

// Demo helper: connects to the test Minecraft server as a builder bot and
// places a small tree, pond, glass and sand near spawn, so the bridge has some
// variety (wood, leaves, water, glass, sand) to stream to a Luanti client.
//
// Requires "everybody-op" on the server (server.js enables it) so /setblock
// works. Usage: node place.js [host] [port] [version]

const mineflayer = require('mineflayer')

const host = process.argv[2] || '127.0.0.1'
const port = parseInt(process.argv[3] || '25565', 10)
const version = process.argv[4] || '1.21.4'

const bot = mineflayer.createBot({ host, port, username: 'Builder', auth: 'offline', version })

bot.once('spawn', async () => {
  const p = bot.entity.position
  const bx = Math.floor(p.x)
  const by = Math.floor(p.y)
  const bz = Math.floor(p.z)
  const cmds = []
  // a small tree
  for (let y = 0; y < 4; y++) cmds.push(`/setblock ${bx + 2} ${by + y} ${bz} oak_log`)
  for (let dx = -1; dx <= 1; dx++) for (let dz = -1; dz <= 1; dz++) cmds.push(`/setblock ${bx + 2 + dx} ${by + 4} ${bz + dz} oak_leaves`)
  // a little pond
  for (let dx = 0; dx < 3; dx++) for (let dz = 0; dz < 3; dz++) cmds.push(`/setblock ${bx - 3 - dx} ${by - 1} ${bz + dz} water`)
  cmds.push(`/setblock ${bx + 4} ${by} ${bz} glass`)
  cmds.push(`/setblock ${bx + 5} ${by} ${bz} sand`)
  for (const c of cmds) { bot.chat(c); await new Promise((r) => setTimeout(r, 40)) }
  console.log('placed', cmds.length, 'blocks near', bx, by, bz)
  setTimeout(() => process.exit(0), 1500)
})

bot.on('error', (e) => console.log('err', e.message))
