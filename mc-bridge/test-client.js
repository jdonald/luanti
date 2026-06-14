'use strict'

// Stand-in for the Luanti C++ client: connects to the bridge's LMCB port,
// decodes messages, and prints a summary. Used to verify the bridge works
// end-to-end (Luanti side is exercised separately by the C++ test harness).
//
// Usage: node test-client.js [host] [port] [runMs]

const net = require('net')
const { encode, Decoder } = require('./protocol')
const { CATEGORIES } = require('./blockmap')

const host = process.argv[2] || '127.0.0.1'
const port = parseInt(process.argv[3] || '30000', 10)
const runMs = parseInt(process.argv[4] || '8000', 10)

const catName = Object.fromEntries(Object.entries(CATEGORIES).map(([k, v]) => [v, k]))

const stats = { sections: 0, blocks: 0, byCat: {}, players: new Map(), chat: 0 }

const sock = net.connect(port, host, () => {
  console.log(`[test] connected to bridge ${host}:${port}`)
  setTimeout(() => sock.write(encode({ t: 'chat', message: 'hello from luanti test client' })), 2000)
})

const dec = new Decoder()
sock.on('data', (chunk) => {
  for (const m of dec.push(chunk)) onMsg(m)
})

function onMsg (m) {
  switch (m.t) {
    case 'hello':
      console.log(`[test] hello: server=${m.server} version=${m.version} user=${m.username} ready=${m.ready}`)
      break
    case 'spawn':
      console.log(`[test] spawn @ ${m.x.toFixed(1)},${m.y.toFixed(1)},${m.z.toFixed(1)}`)
      break
    case 'section': {
      stats.sections++
      for (const [count, cat] of m.rle) {
        stats.blocks += count
        if (cat !== CATEGORIES.AIR) stats.byCat[cat] = (stats.byCat[cat] || 0) + count
      }
      break
    }
    case 'block':
      stats.byCat[m.cat] = (stats.byCat[m.cat] || 0) + 1
      break
    case 'player':
      stats.players.set(m.id, m.name)
      break
    case 'player_leave':
      stats.players.delete(m.id)
      break
    case 'chat':
      stats.chat++
      console.log(`[chat] ${m.from ? m.from + ': ' : ''}${m.message}`)
      break
  }
}

sock.on('error', (e) => { console.error('[test] error', e.message); process.exit(1) })

setTimeout(() => {
  console.log('\n===== SUMMARY =====')
  console.log('sections:', stats.sections, 'blocks scanned:', stats.blocks)
  console.log('non-air blocks by category:')
  for (const cat of Object.keys(stats.byCat).sort((a, b) => stats.byCat[b] - stats.byCat[a])) {
    console.log(`  ${catName[cat] || cat}: ${stats.byCat[cat]}`)
  }
  console.log('players seen:', [...stats.players.values()].join(', ') || '(none)')
  console.log('chat messages:', stats.chat)
  const ok = stats.sections > 0 && Object.keys(stats.byCat).length > 0
  console.log(ok ? '\nRESULT: PASS (received world data)' : '\nRESULT: FAIL (no world data)')
  process.exit(ok ? 0 : 2)
}, runMs)
