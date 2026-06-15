// Luanti
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Engine-side glue for the Minecraft Java Edition bridge.
//
// McBridgeClient connects (over TCP) to the Node "LMCB" bridge, which talks the
// real Minecraft protocol to the server via PrismarineJS. It registers a small
// set of node definitions, then translates the bridge's world / chat messages
// into the live Luanti client world so they render in the normal 3D view.
//
// See doc/mc_bridge.md for the overall design.

#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include "irrlichttypes.h"
#include "mapnode.h" // content_t

namespace mcbridge
{
class TcpClient;
class Decoder;
struct Message;
struct Section;
enum class Category : uint8_t;
}

class Client;
class NodeDefManager;

class McBridgeClient
{
public:
	McBridgeClient();
	~McBridgeClient();

	McBridgeClient(const McBridgeClient &) = delete;
	McBridgeClient &operator=(const McBridgeClient &) = delete;

	// Connect to the bridge. Returns false and fills `error` on failure.
	bool connect(const std::string &host, u16 port, std::string &error);

	bool isConnected() const;

	// Register the bridge's block-category nodes into the client's node
	// definition manager. Must be called before Client::afterContentReceived().
	void registerNodes(NodeDefManager *nodedef);

	// Pump the socket and apply any received world/chat data to the client.
	void step(Client *client, float dtime);

	// Forward a locally-typed chat line to the Minecraft server.
	void sendChat(const std::wstring &message);

private:
	void applyMessage(Client *client, const mcbridge::Message &msg);
	void applySection(Client *client, const mcbridge::Section &sec);
	void applyPlayer(Client *client, const mcbridge::Message &msg);

	std::unique_ptr<mcbridge::TcpClient> m_sock;
	std::unique_ptr<mcbridge::Decoder> m_decoder;

	// Category id -> registered Luanti content id.
	content_t m_content[16];
	bool m_nodes_registered = false;

	// Minecraft player id -> Luanti active-object id (other players' avatars).
	std::unordered_map<std::string, u16> m_players;
	u16 m_next_obj_id = 1;
};
