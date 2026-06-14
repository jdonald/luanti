// Luanti
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// LMCB ("Luanti <-> Minecraft Bridge") protocol decoder.
//
// This is the C++ counterpart of mc-bridge/protocol.js. It decodes the simple
// length-prefixed JSON stream produced by the Node bridge (which speaks the
// real Minecraft Java protocol to the server via PrismarineJS) into plain
// C++ structs that the Luanti client can consume.
//
// Framing: 4-byte big-endian unsigned length N, then N bytes of UTF-8 JSON.
//
// Intentionally free of Luanti engine dependencies (only the bundled jsoncpp
// + the standard library) so it can be unit-tested and used by the standalone
// probe tool as well as wired into the full client.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mcbridge
{

// Block categories. These integer values are a hard contract with
// mc-bridge/blockmap.js -- keep the two in sync.
enum class Category : uint8_t
{
	AIR = 0,
	STONE = 1,
	DIRT = 2,
	GRASS = 3,
	SAND = 4,
	WATER = 5,
	WOOD = 6,
	LEAVES = 7,
	GLASS = 8,
	PLANKS = 9,
	COBBLE = 10,
	GRAVEL = 11,
	SNOW = 12,
	ICE = 13,
	LAVA = 14,
	UNKNOWN_SOLID = 15,
	COUNT
};

const char *categoryName(Category c);

struct PlayerInfo
{
	std::string id;
	std::string name;
	double x = 0, y = 0, z = 0;
	float yaw = 0, pitch = 0;
};

// A decoded 16x16x16 section. blocks is laid out as index = (y*16 + z)*16 + x,
// matching the bridge. (x,y,z) is the world-space corner of the section.
struct Section
{
	int x = 0, y = 0, z = 0;
	std::vector<Category> blocks; // always 4096 entries
};

struct Message
{
	enum class Type
	{
		Unknown,
		Hello,
		Spawn,
		Section,
		Block,
		Player,
		PlayerLeave,
		Chat
	};

	Type type = Type::Unknown;

	// Hello
	std::string server;
	std::string version;
	std::string username;
	bool ready = false;
	int proto = 0;

	// Spawn / Block / Player share coordinate fields
	double x = 0, y = 0, z = 0;
	float yaw = 0, pitch = 0;

	// Block
	Category cat = Category::AIR;

	// Section
	Section section;

	// Player / PlayerLeave
	std::string id;
	std::string name;

	// Chat
	std::string from;
	std::string text;
};

// Stateful frame decoder. Feed it raw socket bytes; collect complete messages.
class Decoder
{
public:
	// Append received bytes and return any fully-decoded messages.
	std::vector<Message> push(const char *data, size_t len);

private:
	std::string m_buf;
};

// Encode a client -> bridge frame. Returns the bytes to write to the socket.
std::string encodeChat(const std::string &message);
std::string encodeMove(double x, double y, double z, float yaw, float pitch);

} // namespace mcbridge
