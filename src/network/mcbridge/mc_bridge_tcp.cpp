// Luanti
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "mc_bridge_tcp.h"

#include <cstring>
#include <cstdint>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef int socklen_t;
#define MC_INVALID_SOCKET INVALID_SOCKET
#define mc_closesocket closesocket
#define mc_sockerrno WSAGetLastError()
#else
#include <sys/socket.h>
#include <sys/types.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/select.h>
#define MC_INVALID_SOCKET (-1)
#define mc_closesocket ::close
#define mc_sockerrno errno
#endif

namespace mcbridge
{

#ifdef _WIN32
// Reference-counted Winsock init so we don't depend on Luanti's socket layer.
namespace
{
struct WinsockGuard
{
	WinsockGuard()
	{
		WSADATA d;
		WSAStartup(MAKEWORD(2, 2), &d);
	}
	~WinsockGuard() { WSACleanup(); }
};
void ensureWinsock()
{
	static WinsockGuard g;
}
}
#endif

TcpClient::~TcpClient()
{
	close();
}

bool TcpClient::connect(const std::string &host, uint16_t port)
{
#ifdef _WIN32
	ensureWinsock();
#endif
	close();
	m_error.clear();

	struct addrinfo hints;
	std::memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;

	const std::string portstr = std::to_string(port);
	struct addrinfo *res = nullptr;
	if (getaddrinfo(host.c_str(), portstr.c_str(), &hints, &res) != 0 || !res) {
		m_error = "DNS resolution failed for " + host;
		return false;
	}

	int fd = MC_INVALID_SOCKET;
	for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
		fd = (int)::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (fd == MC_INVALID_SOCKET)
			continue;
		if (::connect(fd, ai->ai_addr, (socklen_t)ai->ai_addrlen) == 0)
			break;
		mc_closesocket(fd);
		fd = MC_INVALID_SOCKET;
	}
	freeaddrinfo(res);

	if (fd == MC_INVALID_SOCKET) {
		m_error = "connect() failed";
		return false;
	}

	// Switch the socket to non-blocking for reads.
#ifdef _WIN32
	u_long nb = 1;
	ioctlsocket(fd, FIONBIO, &nb);
#else
	int flags = fcntl(fd, F_GETFL, 0);
	fcntl(fd, F_SETFL, flags | O_NONBLOCK);
#endif

	m_fd = fd;
	return true;
}

bool TcpClient::sendAll(const std::string &data)
{
	if (m_fd < 0)
		return false;
	size_t sent = 0;
	while (sent < data.size()) {
#ifdef _WIN32
		int n = ::send(m_fd, data.data() + sent, (int)(data.size() - sent), 0);
#else
		ssize_t n = ::send(m_fd, data.data() + sent, data.size() - sent, 0);
#endif
		if (n > 0) {
			sent += (size_t)n;
			continue;
		}
#ifdef _WIN32
		if (n < 0 && WSAGetLastError() == WSAEWOULDBLOCK)
			continue;
#else
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
			continue;
#endif
		m_error = "send() failed";
		return false;
	}
	return true;
}

bool TcpClient::readAvailable(std::string &out)
{
	if (m_fd < 0)
		return false;
	char buf[8192];
	for (;;) {
#ifdef _WIN32
		int n = ::recv(m_fd, buf, (int)sizeof(buf), 0);
#else
		ssize_t n = ::recv(m_fd, buf, sizeof(buf), 0);
#endif
		if (n > 0) {
			out.append(buf, (size_t)n);
			continue;
		}
		if (n == 0) {
			m_error = "connection closed";
			return false; // peer closed
		}
#ifdef _WIN32
		if (WSAGetLastError() == WSAEWOULDBLOCK)
			return true;
#else
		if (errno == EAGAIN || errno == EWOULDBLOCK)
			return true;
		if (errno == EINTR)
			continue;
#endif
		m_error = "recv() failed";
		return false;
	}
}

bool TcpClient::readTimeout(std::string &out, int timeout_ms)
{
	if (m_fd < 0)
		return false;
	fd_set rfds;
	FD_ZERO(&rfds);
	FD_SET(m_fd, &rfds);
	struct timeval tv;
	tv.tv_sec = timeout_ms / 1000;
	tv.tv_usec = (timeout_ms % 1000) * 1000;
	int r = ::select(m_fd + 1, &rfds, nullptr, nullptr, &tv);
	if (r < 0) {
#ifndef _WIN32
		if (errno == EINTR)
			return true;
#endif
		m_error = "select() failed";
		return false;
	}
	if (r == 0)
		return true; // timeout, nothing to read
	return readAvailable(out);
}

void TcpClient::close()
{
	if (m_fd >= 0) {
		mc_closesocket(m_fd);
		m_fd = -1;
	}
}

} // namespace mcbridge
