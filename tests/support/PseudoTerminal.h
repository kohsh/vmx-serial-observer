/**
 * @file PseudoTerminal.h
 * @brief Test utility: a raw pseudo-terminal pair standing in for a serial
 *        device.
 *
 * CMake compiles `PseudoTerminal_macos.cpp` on macOS and
 * `PseudoTerminal_unsupported.cpp` elsewhere. Tests check `isSupported()` and
 * `GTEST_SKIP()` when it is false.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vmxdeck::test_support
{

/**
 * @brief Owns a raw (no line discipline) PTY master/slave pair. The slave
 *        path can be opened as a serial port; the test drives the master.
 */
class PseudoTerminal
{
  public:
    /** @brief True if this platform has a PTY implementation. */
    static bool isSupported();

    PseudoTerminal() = default;
    ~PseudoTerminal();

    PseudoTerminal(const PseudoTerminal &)            = delete;
    PseudoTerminal &operator=(const PseudoTerminal &) = delete;

    /** @brief Opens the pair in raw mode. False if unsupported or failed. */
    bool open();

    /** @brief Filesystem path of the slave side (empty until `open()`). */
    [[nodiscard]] const std::string &slavePath() const;

    /** @brief Closes this object's slave descriptor (the port stays usable). */
    void closeSlave();

    /** @brief Closes the master, which looks like a cable unplug to the peer. */
    void closeMaster();

    /** @brief Writes all of @p data to the master. */
    [[nodiscard]] bool writeMaster(std::span<const uint8_t> data) const;

    /**
     * @brief Reads from the master until @p targetSize bytes arrive or
     *        @p timeout passes, and returns what was read.
     */
    [[nodiscard]] std::vector<uint8_t>
    readMaster(size_t targetSize, std::chrono::milliseconds timeout) const;

  private:
    // [[maybe_unused]]: the unsupported-platform stub never touches the fds.
    [[maybe_unused]] int m_masterFd = -1;
    [[maybe_unused]] int m_slaveFd  = -1;
    std::string          m_slavePath;
};

} // namespace vmxdeck::test_support
