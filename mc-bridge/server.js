'use strict'

// Minimal Minecraft Java Edition test server using flying-squid (PrismarineJS).
// This stands in for a real Spigot/Paper/Vanilla server while developing the
// bridge. Usage: node server.js [version] [port]

const squid = require('flying-squid')

const version = process.argv[2] || '1.21.4'
const port = parseInt(process.argv[3] || '25565', 10)

console.log(`[server] starting flying-squid version=${version} port=${port}`)

const server = squid.createMCServer({
  motd: 'Luanti<->MC bridge testbed',
  port,
  'max-players': 10,
  'online-mode': false,
  gameMode: 1,
  difficulty: 1,
  worldFolder: null,
  generation: {
    name: 'diamond_square',
    options: { worldHeight: 80 }
  },
  kickTimeout: 30000,
  plugins: {},
  modpe: false,
  'view-distance': 4,
  'player-list-text': { header: 'testbed', footer: 'bridge' },
  'everybody-op': true,
  version
})

server.on('listening', () => console.log('[server] listening'))
server.on('error', (e) => console.error('[server] error', e))
