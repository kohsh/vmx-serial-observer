/**
 * @file ShutdownSignal_posix.cpp
 * @brief POSIX shutdown flag driven by SIGINT, SIGTERM and SIGHUP.
 */

/* ==== Application Includes ================================================ */
#include "ShutdownSignal.h"

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <csignal>

namespace vmxdeck::server
{

/* ==== Forward Declarations ================================================ */

namespace
{

std::atomic<bool> bShutdownRequested{false};

void handleSignal(int sig);

} // namespace

/* ==== Public Function Implementations ===================================== */

void
installShutdownHandlers()
{
    bShutdownRequested.store(false, std::memory_order_release);
    (void)std::signal(SIGINT, handleSignal);
    (void)std::signal(SIGTERM, handleSignal);
    (void)std::signal(SIGHUP, handleSignal);
}

void
removeShutdownHandlers()
{
}

bool
isShutdownRequested()
{
    return bShutdownRequested.load(std::memory_order_acquire);
}

/* ==== Static Function Implementations ===================================== */

namespace
{

void
handleSignal
(
    int /*sig*/
)
{
    bShutdownRequested.store(true, std::memory_order_release);
}

} // namespace

} // namespace vmxdeck::server
