/**
 * @file BridgeSocket.h
 * @ingroup vmxdeck_client_front_panel_sim
 * @brief Minimal blocking TCP socket operations used by `RenodeBridgeClient`
 *        (private to `vmxdeck::client_front_panel_sim`).
 *
 * CMake compiles `BridgeSocket_posix.cpp` (BSD sockets) or
 * `BridgeSocket_windows.cpp` (Winsock).
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <cstdint>
#include <string>

namespace vmxdeck::client_front_panel_sim::bridge_socket
{

/** @brief Platform socket (`int` fd or `SOCKET`) widened to a portable type. */
using SocketHandle = std::intptr_t;

/** @brief Value of a `SocketHandle` that refers to no socket. */
constexpr SocketHandle kInvalidSocket = -1;

/** @brief Initialises the platform socket library once (Winsock); no-op on
 *         POSIX. */
void initSocketLibrary();

/** @brief Creates an IPv4 TCP socket; `kInvalidSocket` on failure. */
SocketHandle openTcpSocket();

/**
 * @brief Connects @p sock to the IPv4 literal @p host on @p port.
 * @return False if @p host is not an IPv4 literal or the connect fails.
 */
bool connectTcp(SocketHandle sock, const std::string &host, uint16_t port);

/** @brief Disables Nagle's algorithm (best effort). */
void setNoDelay(SocketHandle sock);

/**
 * @brief Waits up to @p timeoutMs for @p sock to become readable.
 * @return Negative on error, 0 on timeout, positive when readable.
 */
int waitReadable(SocketHandle sock, int timeoutMs);

/**
 * @brief Receives up to @p len bytes into @p pBuf.
 * @return Bytes received, 0 on orderly peer close, negative on error.
 */
std::ptrdiff_t receiveSome(SocketHandle sock, uint8_t *pBuf, size_t len);

/** @brief Sends all @p len bytes of @p pBuf. False on error. */
bool sendAll(SocketHandle sock, const uint8_t *pBuf, size_t len);

/** @brief Shuts down both directions (wakes a blocked reader); ignores
 *         `kInvalidSocket`. */
void shutdownSocket(SocketHandle sock);

/** @brief Closes @p sock; ignores `kInvalidSocket`. */
void closeSocket(SocketHandle sock);

} // namespace vmxdeck::client_front_panel_sim::bridge_socket
