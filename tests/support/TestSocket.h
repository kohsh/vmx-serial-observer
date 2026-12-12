/**
 * @file TestSocket.h
 * @brief Test utility: a minimal blocking loopback TCP socket for mock peers.
 *
 * CMake compiles `TestSocket_posix.cpp` (BSD sockets) or
 * `TestSocket_windows.cpp` (Winsock, initialised on first use).
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <span>

namespace vmxdeck::test_support
{

/** @brief Move-only owner of one TCP socket (listener or connection). */
class TestSocket
{
  public:
    /**
     * @brief Listens on 127.0.0.1 with an ephemeral port.
     * @param port Receives the bound port.
     * @return A listening socket, or an invalid one on failure.
     */
    static TestSocket listenLoopback(uint16_t &port);

    TestSocket() = default;
    ~TestSocket();

    TestSocket(TestSocket &&other) noexcept;
    TestSocket &operator=(TestSocket &&other) noexcept;
    TestSocket(const TestSocket &)            = delete;
    TestSocket &operator=(const TestSocket &) = delete;

    /** @brief True if this object owns an open socket. */
    [[nodiscard]] bool isValid() const;

    /** @brief Blocks for one incoming connection on a listening socket. */
    [[nodiscard]] TestSocket accept() const;

    /** @brief Sends all of @p data. False on error or peer close. */
    [[nodiscard]] bool sendAll(std::span<const uint8_t> data) const;

    /** @brief Receives exactly `buf.size()` bytes. False on error or EOF. */
    [[nodiscard]] bool recvExact(std::span<uint8_t> buf) const;

    /** @brief Closes the socket (safe to call twice). */
    void close();

  private:
    /** @brief Platform handle (`int` fd or `SOCKET`), widened; -1 = none. */
    explicit TestSocket(std::intptr_t handle);

    std::intptr_t m_handle = -1;
};

} // namespace vmxdeck::test_support
