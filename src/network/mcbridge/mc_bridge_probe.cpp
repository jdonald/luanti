// Luanti
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Standalone C++ client for the LMCB bridge.
//
// This is the C++ verification harness for the Minecraft-bridge feature: it
// exercises exactly the protocol-decode and TCP code that the full Luanti
// client would use, but renders to the console instead of the 3D world. It
// connects to the Node bridge (which is connected to a real Minecraft Java
// server), decodes the world / players / chat, prints a summary, and draws an
// ASCII top-down map of the received terrain.
//
// Build: see src/network/mcbridge/CMakeLists.txt
// Run:   ./mc_bridge_probe [host] [port] [run_seconds]

#include "mc_bridge_protocol.h"
#include "mc_bridge_tcp.h"

#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

using namespace mcbridge;

namespace
{

// A single character per block category for the ASCII map.
char categoryGlyph(Category c)
{
	switch (c) {
	case Category::AIR: return ' ';
	case Category::STONE: return '#';
	case Category::DIRT: return ':';
	case Category::GRASS: return '"';
	case Category::SAND: return '.';
	case Category::WATER: return '~';
	case Category::WOOD: return '|';
	case Category::LEAVES: return '*';
	case Category::GLASS: return 'o';
	case Category::PLANKS: return '=';
	case Category::COBBLE: return '%';
	case Category::GRAVEL: return ',';
	case Category::SNOW: return '+';
	case Category::ICE: return '-';
	case Category::LAVA: return '!';
	case Category::UNKNOWN_SOLID: return '?';
	default: return '?';
	}
}

int64_t nowMs()
{
	using namespace std::chrono;
	return duration_cast<milliseconds>(steady_clock::now().time_since_epoch())
			.count();
}

} // namespace

int main(int argc, char **argv)
{
	const std::string host = argc > 1 ? argv[1] : "127.0.0.1";
	const uint16_t port = (uint16_t)(argc > 2 ? std::atoi(argv[2]) : 30000);
	const int run_seconds = argc > 3 ? std::atoi(argv[3]) : 8;

	TcpClient sock;
	if (!sock.connect(host, port)) {
		std::fprintf(stderr, "[probe] connect failed: %s\n", sock.error().c_str());
		return 1;
	}
	std::printf("[probe] connected to bridge %s:%u\n", host.c_str(), port);

	Decoder dec;

	// Stats
	uint64_t sections = 0;
	uint64_t nonAir = 0;
	uint64_t byCat[(int)Category::COUNT] = {0};
	std::map<std::string, std::string> players; // id -> name
	uint64_t chatCount = 0;

	// Top-down height map: (x,z) -> (topY, category)
	std::map<std::pair<int, int>, std::pair<int, Category>> heightmap;
	int minX = 1 << 30, maxX = -(1 << 30), minZ = 1 << 30, maxZ = -(1 << 30);

	// Vertical cross-section through the spawn Z: (x,y) -> category.
	std::map<std::pair<int, int>, Category> crosssection;
	int sliceZ = 0;
	bool sliceZset = false;
	int csMinY = 1 << 30, csMaxY = -(1 << 30);

	const int64_t start = nowMs();
	bool chatSent = false;
	std::string buf;

	while (nowMs() - start < (int64_t)run_seconds * 1000) {
		buf.clear();
		if (!sock.readTimeout(buf, 200)) {
			std::printf("[probe] disconnected: %s\n", sock.error().c_str());
			break;
		}
		if (!chatSent && nowMs() - start > 2000) {
			sock.sendAll(encodeChat("hello from the C++ probe"));
			chatSent = true;
		}
		if (buf.empty())
			continue;

		for (const Message &m : dec.push(buf.data(), buf.size())) {
			switch (m.type) {
			case Message::Type::Hello:
				std::printf("[probe] hello: server=%s version=%s user=%s ready=%d\n",
						m.server.c_str(), m.version.c_str(),
						m.username.c_str(), (int)m.ready);
				break;
			case Message::Type::Spawn:
				if (!sliceZset) {
					sliceZ = (int)m.z;
					sliceZset = true;
				}
				break;
			case Message::Type::Section: {
				sections++;
				const Section &s = m.section;
				for (int yy = 0; yy < 16; ++yy)
					for (int zz = 0; zz < 16; ++zz)
						for (int xx = 0; xx < 16; ++xx) {
							Category c = s.blocks[(yy * 16 + zz) * 16 + xx];
							if (c == Category::AIR)
								continue;
							nonAir++;
							byCat[(int)c]++;
							int wx = s.x + xx, wy = s.y + yy, wz = s.z + zz;
							auto key = std::make_pair(wx, wz);
							auto it = heightmap.find(key);
							if (it == heightmap.end() || wy > it->second.first)
								heightmap[key] = {wy, c};
							if (wx < minX) minX = wx;
							if (wx > maxX) maxX = wx;
							if (wz < minZ) minZ = wz;
							if (wz > maxZ) maxZ = wz;
							// Record a thin slab around the spawn Z for the
							// vertical cross-section view.
							if (sliceZset && wz >= sliceZ - 1 && wz <= sliceZ + 1) {
								crosssection[{wx, wy}] = c;
								if (wy < csMinY) csMinY = wy;
								if (wy > csMaxY) csMaxY = wy;
							}
						}
				break;
			}
			case Message::Type::Block:
				byCat[(int)m.cat]++;
				break;
			case Message::Type::Player:
				players[m.id] = m.name;
				std::printf("[probe] player %s @ %.1f,%.1f,%.1f\n",
						m.name.c_str(), m.x, m.y, m.z);
				break;
			case Message::Type::PlayerLeave:
				players.erase(m.id);
				break;
			case Message::Type::Chat:
				chatCount++;
				std::printf("[chat] %s%s\n",
						m.from.empty() ? "" : (m.from + ": ").c_str(),
						m.text.c_str());
				break;
			default:
				break;
			}
		}
	}

	// ---- Summary ----
	std::printf("\n===== SUMMARY =====\n");
	std::printf("sections: %llu, non-air blocks: %llu\n",
			(unsigned long long)sections, (unsigned long long)nonAir);
	std::printf("non-air blocks by category:\n");
	for (int i = 0; i < (int)Category::COUNT; ++i) {
		if (i == (int)Category::AIR || byCat[i] == 0)
			continue;
		std::printf("  %-14s %llu\n", categoryName((Category)i),
				(unsigned long long)byCat[i]);
	}
	std::printf("players seen: ");
	if (players.empty())
		std::printf("(none)");
	else
		for (auto &p : players)
			std::printf("%s ", p.second.c_str());
	std::printf("\nchat messages: %llu\n", (unsigned long long)chatCount);

	// ---- ASCII top-down map (downsampled to keep it readable) ----
	if (!heightmap.empty()) {
		const int cols = 64;
		const int rows = 32;
		int spanX = std::max(1, maxX - minX);
		int spanZ = std::max(1, maxZ - minZ);
		std::vector<std::string> grid(rows, std::string(cols, ' '));
		for (auto &kv : heightmap) {
			int wx = kv.first.first, wz = kv.first.second;
			int cx = (wx - minX) * (cols - 1) / spanX;
			int cz = (wz - minZ) * (rows - 1) / spanZ;
			grid[cz][cx] = categoryGlyph(kv.second.second);
		}
		std::printf("\n----- top-down surface map (%d..%d x, %d..%d z) -----\n",
				minX, maxX, minZ, maxZ);
		for (const std::string &line : grid)
			std::printf("%s\n", line.c_str());
		std::printf("legend: #stone :dirt \"grass .sand ~water |wood *leaves "
					"o glass =planks %%cobble ,gravel +snow -ice !lava ?other\n");
	}

	// ---- ASCII vertical cross-section (side view) through spawn Z ----
	if (!crosssection.empty() && csMaxY >= csMinY) {
		int cxMin = 1 << 30, cxMax = -(1 << 30);
		for (auto &kv : crosssection) {
			cxMin = std::min(cxMin, kv.first.first);
			cxMax = std::max(cxMax, kv.first.first);
		}
		// Clamp width so the slice stays readable.
		const int width = std::min(96, cxMax - cxMin + 1);
		std::printf("\n----- vertical cross-section at z=%d (x %d..%d, y %d..%d) "
					"-----\n",
				sliceZ, cxMin, cxMin + width - 1, csMinY, csMaxY);
		for (int y = csMaxY; y >= csMinY; --y) {
			std::string line;
			line.reserve(width);
			for (int x = cxMin; x < cxMin + width; ++x) {
				auto it = crosssection.find({x, y});
				line.push_back(it == crosssection.end() ? ' '
													   : categoryGlyph(it->second));
			}
			std::printf("%s\n", line.c_str());
		}
	}

	const bool ok = sections > 0 && nonAir > 0;
	std::printf("\nRESULT: %s\n", ok ? "PASS (received world data)"
									  : "FAIL (no world data)");
	return ok ? 0 : 2;
}
