// Luanti
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Minimal cross-platform (POSIX / Winsock) blocking-connect, non-blocking-read
// TCP client used to talk to the LMCB bridge. Kept tiny and self-contained so
// the bridge code does not depend on Luanti's UDP-oriented socket layer.

#pragma once

#include <cstdint>
#include <string>

namespace mcbridge
{

class TcpClient
{
public:
	TcpClient() = default;
	~TcpClient();

	TcpClient(const TcpClient &) = delete;
	TcpClient &operator=(const TcpClient &) = delete;

	// Resolve and connect. Returns true on success. On failure, error() holds
	// a human-readable reason.
	bool connect(const std::string &host, uint16_t port);

	// Send all bytes. Returns false on error.
	bool sendAll(const std::string &data);

	// Read whatever is currently available (non-blocking) into out (appended).
	// Returns false if the connection was closed or errored.
	bool readAvailable(std::string &out);

	// Block up to timeout_ms for readability, then read available bytes.
	// Returns false on close/error.
	bool readTimeout(std::string &out, int timeout_ms);

	bool isConnected() const { return m_fd >= 0; }
	void close();

	const std::string &error() const { return m_error; }

private:
	int m_fd = -1;
	std::string m_error;
};

} // namespace mcbridge
