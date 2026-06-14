// Luanti
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "mc_bridge_protocol.h"

#include <json/json.h>
#include <algorithm>
#include <memory>
#include <sstream>

namespace mcbridge
{

const char *categoryName(Category c)
{
	switch (c) {
	case Category::AIR: return "air";
	case Category::STONE: return "stone";
	case Category::DIRT: return "dirt";
	case Category::GRASS: return "grass";
	case Category::SAND: return "sand";
	case Category::WATER: return "water";
	case Category::WOOD: return "wood";
	case Category::LEAVES: return "leaves";
	case Category::GLASS: return "glass";
	case Category::PLANKS: return "planks";
	case Category::COBBLE: return "cobble";
	case Category::GRAVEL: return "gravel";
	case Category::SNOW: return "snow";
	case Category::ICE: return "ice";
	case Category::LAVA: return "lava";
	case Category::UNKNOWN_SOLID: return "unknown_solid";
	default: return "?";
	}
}

static Category toCategory(int v)
{
	if (v < 0 || v >= static_cast<int>(Category::COUNT))
		return Category::UNKNOWN_SOLID;
	return static_cast<Category>(v);
}

static bool parseJson(const char *data, size_t len, Json::Value &out)
{
	Json::CharReaderBuilder builder;
	std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
	std::string errs;
	return reader->parse(data, data + len, &out, &errs);
}

static Message parseMessage(const Json::Value &v)
{
	Message m;
	const std::string t = v.get("t", "").asString();

	if (t == "hello") {
		m.type = Message::Type::Hello;
		m.server = v.get("server", "").asString();
		m.version = v.get("version", "").asString();
		m.username = v.get("username", "").asString();
		m.ready = v.get("ready", false).asBool();
		m.proto = v.get("proto", 0).asInt();
	} else if (t == "spawn") {
		m.type = Message::Type::Spawn;
		m.x = v.get("x", 0).asDouble();
		m.y = v.get("y", 0).asDouble();
		m.z = v.get("z", 0).asDouble();
		m.yaw = v.get("yaw", 0).asFloat();
		m.pitch = v.get("pitch", 0).asFloat();
	} else if (t == "section") {
		m.type = Message::Type::Section;
		m.section.x = v.get("x", 0).asInt();
		m.section.y = v.get("y", 0).asInt();
		m.section.z = v.get("z", 0).asInt();
		m.section.blocks.reserve(4096);
		// "rle" is an array of [count, category] pairs.
		const Json::Value &rle = v["rle"];
		for (const auto &pair : rle) {
			if (pair.size() < 2)
				continue;
			int count = pair[0].asInt();
			Category cat = toCategory(pair[1].asInt());
			for (int i = 0; i < count && m.section.blocks.size() < 4096; ++i)
				m.section.blocks.push_back(cat);
		}
		// Pad/truncate defensively to exactly 4096.
		m.section.blocks.resize(4096, Category::AIR);
	} else if (t == "block") {
		m.type = Message::Type::Block;
		m.x = v.get("x", 0).asDouble();
		m.y = v.get("y", 0).asDouble();
		m.z = v.get("z", 0).asDouble();
		m.cat = toCategory(v.get("cat", 0).asInt());
	} else if (t == "player") {
		m.type = Message::Type::Player;
		m.id = v.get("id", "").asString();
		m.name = v.get("name", "").asString();
		m.x = v.get("x", 0).asDouble();
		m.y = v.get("y", 0).asDouble();
		m.z = v.get("z", 0).asDouble();
		m.yaw = v.get("yaw", 0).asFloat();
		m.pitch = v.get("pitch", 0).asFloat();
	} else if (t == "player_leave") {
		m.type = Message::Type::PlayerLeave;
		m.id = v.get("id", "").asString();
	} else if (t == "chat") {
		m.type = Message::Type::Chat;
		m.from = v.get("from", "").asString();
		m.text = v.get("message", "").asString();
	}
	return m;
}

std::vector<Message> Decoder::push(const char *data, size_t len)
{
	std::vector<Message> out;
	m_buf.append(data, len);

	size_t pos = 0;
	while (m_buf.size() - pos >= 4) {
		const unsigned char *p =
				reinterpret_cast<const unsigned char *>(m_buf.data() + pos);
		uint32_t flen = (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
				(uint32_t(p[2]) << 8) | uint32_t(p[3]);
		if (m_buf.size() - pos < 4 + flen)
			break; // wait for more bytes

		Json::Value v;
		if (parseJson(m_buf.data() + pos + 4, flen, v)) {
			Message m = parseMessage(v);
			if (m.type != Message::Type::Unknown)
				out.push_back(std::move(m));
		}
		pos += 4 + flen;
	}
	if (pos > 0)
		m_buf.erase(0, pos);
	return out;
}

static std::string frame(const Json::Value &v)
{
	Json::StreamWriterBuilder builder;
	builder["indentation"] = "";
	const std::string json = Json::writeString(builder, v);
	std::string out;
	out.resize(4 + json.size());
	uint32_t n = static_cast<uint32_t>(json.size());
	out[0] = static_cast<char>((n >> 24) & 0xff);
	out[1] = static_cast<char>((n >> 16) & 0xff);
	out[2] = static_cast<char>((n >> 8) & 0xff);
	out[3] = static_cast<char>(n & 0xff);
	std::copy(json.begin(), json.end(), out.begin() + 4);
	return out;
}

std::string encodeChat(const std::string &message)
{
	Json::Value v;
	v["t"] = "chat";
	v["message"] = message;
	return frame(v);
}

std::string encodeMove(double x, double y, double z, float yaw, float pitch)
{
	Json::Value v;
	v["t"] = "move";
	v["x"] = x;
	v["y"] = y;
	v["z"] = z;
	v["yaw"] = yaw;
	v["pitch"] = pitch;
	return frame(v);
}

} // namespace mcbridge
