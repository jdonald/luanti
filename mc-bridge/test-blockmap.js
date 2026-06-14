'use strict'

// Deterministic unit test for the block category mapping. Verifies the
// major blocks called out in the task (air, water, dirt, wood, leaves,
// grass block) plus a representative spread, and that real 1.21.x block
// names all resolve without throwing.

const assert = require('assert')
const { categoryForBlockName, CATEGORIES } = require('./blockmap')

const cases = {
  air: CATEGORIES.AIR,
  cave_air: CATEGORIES.AIR,
  grass_block: CATEGORIES.GRASS,
  dirt: CATEGORIES.DIRT,
  coarse_dirt: CATEGORIES.DIRT,
  podzol: CATEGORIES.GRASS,
  stone: CATEGORIES.STONE,
  deepslate: CATEGORIES.STONE,
  cobblestone: CATEGORIES.COBBLE,
  diamond_ore: CATEGORIES.STONE,
  bedrock: CATEGORIES.STONE,
  sand: CATEGORIES.SAND,
  red_sand: CATEGORIES.SAND,
  sandstone: CATEGORIES.SAND,
  gravel: CATEGORIES.GRAVEL,
  water: CATEGORIES.WATER,
  lava: CATEGORIES.LAVA,
  oak_log: CATEGORIES.WOOD,
  spruce_log: CATEGORIES.WOOD,
  stripped_birch_wood: CATEGORIES.WOOD,
  oak_leaves: CATEGORIES.LEAVES,
  azalea_leaves: CATEGORIES.LEAVES,
  oak_planks: CATEGORIES.PLANKS,
  crafting_table: CATEGORIES.PLANKS,
  glass: CATEGORIES.GLASS,
  white_stained_glass: CATEGORIES.GLASS,
  snow_block: CATEGORIES.SNOW,
  ice: CATEGORIES.ICE,
  packed_ice: CATEGORIES.ICE,
  // decorative / non-cube blocks should be air so we don't draw solid cubes
  short_grass: CATEGORIES.AIR,
  poppy: CATEGORIES.AIR,
  oak_sapling: CATEGORIES.AIR,
  rail: CATEGORIES.AIR,
  redstone_wire: CATEGORIES.AIR,
  torch: CATEGORIES.AIR,
  // unrecognised solid -> generic solid
  obsidian: CATEGORIES.STONE,
  iron_block: CATEGORIES.UNKNOWN_SOLID
}

let failed = 0
for (const [name, expected] of Object.entries(cases)) {
  const got = categoryForBlockName(name)
  if (got !== expected) {
    console.error(`FAIL ${name}: expected ${expected} got ${got}`)
    failed++
  }
}

// Every real block name in a recent version must resolve without throwing.
let scanned = 0
try {
  const mcData = require('minecraft-data')('1.21.4')
  for (const b of mcData.blocksArray) {
    assert.strictEqual(typeof categoryForBlockName(b.name), 'number')
    scanned++
  }
} catch (e) {
  console.error('minecraft-data scan error:', e.message)
  failed++
}

console.log(`checked ${Object.keys(cases).length} named cases, scanned ${scanned} real blocks`)
if (failed) {
  console.error(`\nRESULT: FAIL (${failed} failures)`)
  process.exit(1)
}
console.log('\nRESULT: PASS')
