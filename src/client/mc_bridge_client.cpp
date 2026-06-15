// Luanti
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "mc_bridge_client.h"

#include "client.h"
#include "clientenvironment.h"
#include "content_cao.h"
#include "localplayer.h"
#include "nodedef.h"
#include "object_properties.h"
#include "activeobject.h"
#include "map.h"
#include "mapsector.h"
#include "mapblock.h"
#include "chatmessage.h"
#include "constants.h"
#include "log.h"
#include "util/serialize.h"
#include "util/string.h"
#include "util/pointabilities.h"

#include <sstream>

#include "../network/mcbridge/mc_bridge_protocol.h"
#include "../network/mcbridge/mc_bridge_tcp.h"

#include <cmath>

namespace
{
// Solid colour (CSS hex without '#') per block category, indexed by the
// mcbridge::Category integer values. Rendered with the engine's built-in
// "[fill" texture generator, so no media/assets are needed.
struct CatDef
{
	const char *name;
	const char *hex;
};

const CatDef CAT_DEFS[16] = {
	{"mcbridge:air", nullptr},       // 0 AIR (special)
	{"mcbridge:stone", "8a8a8a"},    // 1
	{"mcbridge:dirt", "79553a"},     // 2
	{"mcbridge:grass", "5fa83a"},    // 3 (top colour; sides use dirt)
	{"mcbridge:sand", "e3dca0"},     // 4
	{"mcbridge:water", "3a6ff0"},    // 5
	{"mcbridge:wood", "6e5430"},     // 6
	{"mcbridge:leaves", "3f8f2f"},   // 7
	{"mcbridge:glass", "bfe0ff"},    // 8
	{"mcbridge:planks", "b3884f"},   // 9
	{"mcbridge:cobble", "707070"},   // 10
	{"mcbridge:gravel", "8f8579"},   // 11
	{"mcbridge:snow", "ffffff"},     // 12
	{"mcbridge:ice", "a9d6ff"},      // 13
	{"mcbridge:lava", "e2560d"},     // 14
	{"mcbridge:unknown", "d000d0"},  // 15
};
}

McBridgeClient::McBridgeClient()
{
	for (auto &c : m_content)
		c = CONTENT_IGNORE;
}

McBridgeClient::~McBridgeClient() = default;

bool McBridgeClient::connect(const std::string &host, u16 port, std::string &error)
{
	m_sock = std::make_unique<mcbridge::TcpClient>();
	m_decoder = std::make_unique<mcbridge::Decoder>();
	if (!m_sock->connect(host, port)) {
		error = m_sock->error();
		m_sock.reset();
		return false;
	}
	infostream << "McBridgeClient: connected to bridge " << host << ":" << port
			<< std::endl;
	return true;
}

bool McBridgeClient::isConnected() const
{
	return m_sock && m_sock->isConnected();
}

void McBridgeClient::registerNodes(NodeDefManager *nodedef)
{
	if (m_nodes_registered)
		return;

	// Air
	{
		ContentFeatures f;
		f.name = CAT_DEFS[0].name;
		f.drawtype = NDT_AIRLIKE;
		f.param_type = CPT_LIGHT;
		f.light_propagates = true;
		f.sunlight_propagates = true;
		f.walkable = false;
		f.pointable = PointabilityType::POINTABLE_NOT;
		f.buildable_to = true;
		f.floodable = true;
		f.setDefaultAlphaMode();
		m_content[0] = nodedef->set(f.name, f);
	}

	for (int i = 1; i < 16; ++i) {
		ContentFeatures f;
		f.name = CAT_DEFS[i].name;
		const std::string tex = std::string("[fill:16x16:#") + CAT_DEFS[i].hex;

		if (i == 8) // glass
			f.drawtype = NDT_GLASSLIKE;
		else
			f.drawtype = NDT_NORMAL;

		for (int t = 0; t < 6; ++t)
			f.tiledef[t].name = tex;

		// Grass: green top, dirt-coloured sides/bottom for a recognisable look.
		if (i == 3) {
			const std::string side = "[fill:16x16:#79553a";
			// Tile order: 0=+Y(top) 1=-Y(bottom) 2=+X 3=-X 4=+Z 5=-Z
			f.tiledef[1].name = side;
			for (int t = 2; t < 6; ++t)
				f.tiledef[t].name = side;
		}

		f.setDefaultAlphaMode();
		m_content[i] = nodedef->set(f.name, f);
	}

	m_nodes_registered = true;
	infostream << "McBridgeClient: registered " << 16 << " node categories"
			<< std::endl;
}

void McBridgeClient::step(Client *client, float dtime)
{
	if (!m_sock || !m_sock->isConnected())
		return;

	std::string buf;
	if (!m_sock->readAvailable(buf)) {
		warningstream << "McBridgeClient: bridge connection closed: "
				<< m_sock->error() << std::endl;
		m_sock->close();
		return;
	}
	if (buf.empty())
		return;

	for (const mcbridge::Message &m : m_decoder->push(buf.data(), buf.size()))
		applyMessage(client, m);
}

void McBridgeClient::applyMessage(Client *client, const mcbridge::Message &msg)
{
	using Type = mcbridge::Message::Type;
	switch (msg.type) {
	case Type::Hello:
		infostream << "McBridgeClient: bridge hello, server=" << msg.server
				<< " version=" << msg.version << std::endl;
		// Freeze a bright daytime so the (server-unlit) world is visible.
		client->getEnv().setTimeOfDay(12000);
		client->getEnv().setTimeOfDaySpeed(0.0f);
		break;
	case Type::Spawn: {
		LocalPlayer *player = client->getEnv().getLocalPlayer();
		if (player)
			player->setPosition(v3f(msg.x, msg.y, msg.z) * BS);
		break;
	}
	case Type::Section:
		applySection(client, msg.section);
		break;
	case Type::Block: {
		v3s16 p((s16)std::floor(msg.x), (s16)std::floor(msg.y),
				(s16)std::floor(msg.z));
		content_t c = m_content[(int)msg.cat & 15];
		client->addNode(p, MapNode(c, 0xff, 0), false);
		break;
	}
	case Type::Chat:
		client->pushToChatQueue(new ChatMessage(utf8_to_wide(msg.text)));
		break;
	case Type::Player:
		applyPlayer(client, msg);
		break;
	case Type::PlayerLeave: {
		auto it = m_players.find(msg.id);
		if (it != m_players.end()) {
			client->getEnv().removeActiveObject(it->second);
			m_players.erase(it);
		}
		break;
	}
	default:
		break;
	}
}

void McBridgeClient::applySection(Client *client, const mcbridge::Section &sec)
{
	if (sec.blocks.size() != 4096)
		return;

	// One Minecraft 16^3 section maps exactly to one Luanti MapBlock.
	v3s16 bp(sec.x >> 4, sec.y >> 4, sec.z >> 4);

	Map &map = client->getEnv().getMap();
	MapSector *sector = map.emergeSector(v2s16(bp.X, bp.Z));
	MapBlock *block = sector->getBlockNoCreateNoEx(bp.Y);
	if (!block)
		block = sector->createBlankBlock(bp.Y);

	for (s16 y = 0; y < 16; ++y)
		for (s16 z = 0; z < 16; ++z)
			for (s16 x = 0; x < 16; ++x) {
				mcbridge::Category cat = sec.blocks[(y * 16 + z) * 16 + x];
				content_t c = m_content[(int)cat & 15];
				// param1 = 0xff -> full day+night light so faces touching our
				// (CPT_LIGHT) air nodes are rendered lit without server lighting.
				block->setNodeNoCheck(x, y, z, MapNode(c, 0xff, 0));
			}

	client->addUpdateMeshTaskWithEdge(bp, false);
}

namespace
{
// Other players are drawn as an upright node-shaped block with a nametag. The
// node-mesh visual reuses the same rendering path as the world nodes. The
// visual is centred on the object, so we lift it half its height to make it
// stand on the reported (feet) position.
const float AVATAR_H = 1.8f;

v3f avatarPos(const mcbridge::Message &m)
{
	return v3f(m.x, m.y + AVATAR_H * 0.5f, m.z) * BS;
}

std::string buildPropertyPacket(const std::string &name, content_t node_content)
{
	ObjectProperties prop;
	prop.visual = OBJECTVISUAL_NODE;
	prop.node = MapNode(node_content, 0xff, 0);
	prop.visual_size = v3f(0.8f, AVATAR_H, 0.8f);
	prop.nametag = name;
	prop.nametag_color = video::SColor(255, 255, 255, 255);
	prop.collisionbox = aabb3f(-0.4f, -AVATAR_H * 0.5f, -0.4f,
			0.4f, AVATAR_H * 0.5f, 0.4f);
	prop.makes_footstep_sound = false;
	prop.is_visible = true;
	prop.glow = 14; // fully lit regardless of surrounding map light

	std::ostringstream os(std::ios::binary);
	writeU8(os, AO_CMD_SET_PROPERTIES);
	prop.serialize(os);
	return os.str();
}

// An (empty) attachment command. The client only computes object visibility
// (m_is_visible) when it processes AO_CMD_ATTACH_TO, so this is required for
// the avatar to be drawn at all.
std::string buildAttachPacket()
{
	std::ostringstream os(std::ios::binary);
	writeU8(os, AO_CMD_ATTACH_TO);
	writeS16(os, 0);              // parent id (not attached)
	os << serializeString16("");  // bone
	writeV3F32(os, v3f(0, 0, 0)); // position
	writeV3F32(os, v3f(0, 0, 0)); // rotation
	writeU8(os, 0);              // force_visible
	return os.str();
}

std::string buildInitData(u16 id, const std::string &name, const v3f &pos,
		float yaw, content_t node_content)
{
	std::ostringstream os(std::ios::binary);
	writeU8(os, 1);                       // version
	os << serializeString16(name);        // name
	writeU8(os, 1);                       // is_player
	writeU16(os, id);                     // id
	writeV3F32(os, pos);                  // position (BS units)
	writeV3F32(os, v3f(0, yaw, 0));       // rotation (degrees)
	writeU16(os, 20);                     // hp
	writeU8(os, 2);                       // two messages follow
	os << serializeString32(buildPropertyPacket(name, node_content));
	os << serializeString32(buildAttachPacket());
	return os.str();
}

std::string buildPositionUpdate(const v3f &pos, float yaw)
{
	std::ostringstream os(std::ios::binary);
	writeU8(os, AO_CMD_UPDATE_POSITION);
	writeV3F32(os, pos);            // position
	writeV3F32(os, v3f(0, 0, 0));   // velocity
	writeV3F32(os, v3f(0, 0, 0));   // acceleration
	writeV3F32(os, v3f(0, yaw, 0)); // rotation
	writeU8(os, 1);                 // do_interpolate
	writeU8(os, 0);                 // is_end_position
	writeF32(os, 0.2f);             // update_interval (bridge sends ~1/s)
	return os.str();
}
}

void McBridgeClient::applyPlayer(Client *client, const mcbridge::Message &msg)
{
	// Avatars create scene nodes and nametags, which need the camera. It only
	// exists once the client is fully in-game, so ignore player updates until
	// then; the bridge re-sends player state continuously, so nothing is lost.
	if (!client->getCamera())
		return;

	const v3f pos = avatarPos(msg);
	auto it = m_players.find(msg.id);
	if (it == m_players.end()) {
		// New avatar, drawn as the distinctive "unknown" (magenta) block.
		const u16 id = m_next_obj_id++;
		std::unique_ptr<ClientActiveObject> cao =
				std::make_unique<GenericCAO>(client, &client->getEnv());
		cao->setId(id);
		cao->initialize(buildInitData(id, msg.name, pos, msg.yaw,
				m_content[15]));
		const u16 new_id = client->getEnv().addActiveObject(std::move(cao));
		if (new_id)
			m_players[msg.id] = new_id;
	} else {
		// Move existing avatar.
		client->getEnv().processActiveObjectMessage(
				it->second, buildPositionUpdate(pos, msg.yaw));
	}
}

void McBridgeClient::sendChat(const std::wstring &message)
{
	if (m_sock && m_sock->isConnected())
		m_sock->sendAll(mcbridge::encodeChat(wide_to_utf8(message)));
}
