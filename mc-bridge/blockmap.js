'use strict'

// Maps a Minecraft block (by its registry name) to one of a small set of
// "categories" understood by the Luanti side. The Luanti client registers one
// node definition per category (see src/network/mcbridge/mc_content.cpp).
//
// Keep this list in sync with mc_content.cpp: the integer ids are the wire
// protocol contract between the bridge and the Luanti client.

const CATEGORIES = {
  AIR: 0,
  STONE: 1,
  DIRT: 2,
  GRASS: 3,
  SAND: 4,
  WATER: 5,
  WOOD: 6,
  LEAVES: 7,
  GLASS: 8,
  PLANKS: 9,
  COBBLE: 10,
  GRAVEL: 11,
  SNOW: 12,
  ICE: 13,
  LAVA: 14,
  // Fallback for anything solid we don't specifically recognise.
  UNKNOWN_SOLID: 15
}

// Substring rules, evaluated in order. First match wins.
const RULES = [
  [/^air$|cave_air|void_air/, CATEGORIES.AIR],
  // Non-full-cube / decorative blocks: render as air so we don't draw ugly
  // floating solid cubes for grass tufts, flowers, rails, redstone, etc.
  [/sapling|propagule|short_grass|tall_grass|^fern$|large_fern|dead_bush|seagrass|kelp|_grass$|bush$/, CATEGORIES.AIR],
  [/dandelion|poppy|orchid|allium|bluet|tulip|daisy|cornflower|wither_rose|lily|torchflower|flower$|lilac|peony|rose_bush|sunflower|pitcher/, CATEGORIES.AIR],
  [/mushroom$|fungus|sprouts|roots$|nylium|spore_blossom|hanging_roots/, CATEGORIES.AIR],
  [/_rail$|^rail$|redstone|repeater|comparator|lever|button|pressure_plate|tripwire|_torch|^torch$|lantern|candle|sign$|_sign|banner|_door$|_trapdoor|_fence|_wall$|_pane$|_bars$|ladder|vine|scaffolding|chain$|^web$|cobweb|carpet|snow_layer|_pot$|flower_pot|skull|head$|_bed$/, CATEGORIES.AIR],
  [/wheat|carrots|potatoes|beetroots|_stem$|melon$|pumpkin|sugar_cane|cactus|bamboo$|cocoa|berries|sweet_berry|cave_vines|amethyst_cluster|budding|pointed_dripstone|sculk_vein|glow_lichen|lichen/, CATEGORIES.AIR],
  [/grass_block|podzol|mycelium/, CATEGORIES.GRASS],
  [/dirt|farmland|coarse_dirt|rooted_dirt|mud$/, CATEGORIES.DIRT],
  [/sand$|sandstone|red_sand/, CATEGORIES.SAND],
  [/gravel/, CATEGORIES.GRAVEL],
  [/water|kelp|seagrass|bubble_column/, CATEGORIES.WATER],
  [/lava/, CATEGORIES.LAVA],
  [/_planks|bookshelf|crafting_table|barrel|chest/, CATEGORIES.PLANKS],
  [/_log|_wood|stem|hyphae/, CATEGORIES.WOOD],
  [/leaves|wart_block|vine|moss/, CATEGORIES.LEAVES],
  [/glass/, CATEGORIES.GLASS],
  [/cobblestone|cobbled/, CATEGORIES.COBBLE],
  [/snow/, CATEGORIES.SNOW],
  [/^ice$|packed_ice|blue_ice|frosted_ice/, CATEGORIES.ICE],
  [/stone|deepslate|granite|diorite|andesite|tuff|basalt|ore$|bedrock|netherrack|obsidian|terracotta|concrete|brick/, CATEGORIES.STONE]
]

function categoryForBlockName (name) {
  if (!name) return CATEGORIES.AIR
  for (const [re, cat] of RULES) {
    if (re.test(name)) return cat
  }
  return CATEGORIES.UNKNOWN_SOLID
}

module.exports = { CATEGORIES, categoryForBlockName }
