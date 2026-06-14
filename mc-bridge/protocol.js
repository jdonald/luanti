'use strict'

// LMCB (Luanti<->Minecraft Bridge) wire protocol, version 1.
//
// Framing: each message is a 4-byte big-endian unsigned length N followed by
// N bytes of UTF-8 encoded JSON. Every JSON object has a "t" (type) field.
//
// This trivially-parseable framing is the contract with the Luanti C++ client
// (see src/network/mcbridge/mc_bridge_connection.cpp).

const PROTOCOL_VERSION = 1

function encode (obj) {
  const json = Buffer.from(JSON.stringify(obj), 'utf8')
  const header = Buffer.allocUnsafe(4)
  header.writeUInt32BE(json.length, 0)
  return Buffer.concat([header, json])
}

// Stateful frame decoder: feed it chunks, get back complete messages.
class Decoder {
  constructor () {
    this.buf = Buffer.alloc(0)
  }

  push (chunk) {
    this.buf = this.buf.length ? Buffer.concat([this.buf, chunk]) : chunk
    const out = []
    while (this.buf.length >= 4) {
      const len = this.buf.readUInt32BE(0)
      if (this.buf.length < 4 + len) break
      const json = this.buf.subarray(4, 4 + len)
      this.buf = this.buf.subarray(4 + len)
      try {
        out.push(JSON.parse(json.toString('utf8')))
      } catch (e) {
        // skip malformed frame
      }
    }
    return out
  }
}

module.exports = { PROTOCOL_VERSION, encode, Decoder }
