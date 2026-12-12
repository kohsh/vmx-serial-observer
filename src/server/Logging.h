/**
 * @file Logging.h
 * @ingroup vmxdeck_server
 * @brief Timestamped stderr diagnostics for `server` and the vmx log bridge.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmx/Log.h>

/* ==== Standard Library Includes =========================================== */
#include <mutex>
#include <string>

namespace vmxdeck::server
{

/**
 * @brief Installs nothing itself, but clears the global vmx log handler when
 *        destroyed, so no handler outlives the state it captured.
 */
class ScopedLogGuard
{
  public:
    ScopedLogGuard() = default;
    ~ScopedLogGuard();

    ScopedLogGuard(const ScopedLogGuard &)            = delete;
    ScopedLogGuard &operator=(const ScopedLogGuard &) = delete;
};

/** @brief Local wall-clock time as `HH:MM:SS.mmm`. */
std::string currentTimestamp();

/** @brief Short tag for @p level (`DEBUG`, `INFO`, `WARN`, `ERROR`). */
const char *logLevelToString(vmx::LogLevel level);

/**
 * @brief Prints `[timestamp][server] line` to stderr while holding
 *        @p logMutex, then flushes.
 */
void logServerLine(std::mutex &logMutex, const std::string &line);

/**
 * @brief Routes vmx library logs to stderr as `[timestamp][vmx:LEVEL][comp]`,
 *        serialized by @p logMutex. DEBUG lines are dropped unless
 *        @p bVerbose. @p logMutex must outlive the matching `ScopedLogGuard`.
 */
void installVmxLogHandler(std::mutex &logMutex, bool bVerbose);

} // namespace vmxdeck::server
