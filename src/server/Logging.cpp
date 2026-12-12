/**
 * @file Logging.cpp
 * @brief Timestamped stderr diagnostics for `server`.
 */

/* ==== Application Includes ================================================ */
#include "Logging.h"

#include "LocalTime.h"

/* ==== Library Includes ==================================================== */
#include <fmt/core.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdio>
#include <ctime>

namespace vmxdeck::server
{

/* ==== Public Function Implementations ===================================== */

ScopedLogGuard::~ScopedLogGuard()
{
    try
    {
        vmx::setLogHandler(nullptr);
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // Destructor must never propagate exceptions.
    }
}

std::string
currentTimestamp()
{
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms  = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::tm tmBuf = toLocalTime(system_clock::to_time_t(now));
    char          buf[32]{};
    (void)std::snprintf(
        buf, sizeof(buf), "%02d:%02d:%02d.%03d", tmBuf.tm_hour, tmBuf.tm_min,
        tmBuf.tm_sec, static_cast<int>(ms.count())
    );
    return buf;
}

const char *
logLevelToString
(
    vmx::LogLevel level
)
{
    switch (level)
    {
        case vmx::LogLevel::Debug: return "DEBUG";
        case vmx::LogLevel::Info: return "INFO";
        case vmx::LogLevel::Warning: return "WARN";
        case vmx::LogLevel::Error: return "ERROR";
        default: return "LOG";
    }
}

void
logServerLine
(
    std::mutex        &logMutex,
    const std::string &line
)
{
    const std::scoped_lock lock(logMutex);
    fmt::print(stderr, "[{}][server] {}\n", currentTimestamp(), line);
    (void)std::fflush(stderr);
}

void
installVmxLogHandler
(
    std::mutex &logMutex,
    bool        bVerbose
)
{
    vmx::setLogHandler(
        [&logMutex, bVerbose](
            vmx::LogLevel level, const std::string &component,
            const std::string &message
        )
        {
            if (!bVerbose && (level == vmx::LogLevel::Debug))
            {
                return;
            }
            const std::scoped_lock lock(logMutex);
            fmt::print(
                stderr, "[{}][vmx:{}][{}] {}\n", currentTimestamp(),
                logLevelToString(level), component, message
            );
            (void)std::fflush(stderr);
        }
    );
}

} // namespace vmxdeck::server
