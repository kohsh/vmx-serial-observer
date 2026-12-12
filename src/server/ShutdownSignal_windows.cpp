/**
 * @file ShutdownSignal_windows.cpp
 * @brief Windows shutdown flag driven by SIGINT, SIGTERM and console control
 *        events.
 */

/* ==== Application Includes ================================================ */
#include "ShutdownSignal.h"

/* ==== System Includes ===================================================== */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <csignal>

namespace vmxdeck::server
{

/* ==== Forward Declarations ================================================ */

namespace
{

std::atomic<bool> bShutdownRequested{false};

void        handleSignal(int sig);
BOOL WINAPI handleConsoleCtrl(DWORD ctrlType);

} // namespace

/* ==== Public Function Implementations ===================================== */

void
installShutdownHandlers()
{
    bShutdownRequested.store(false, std::memory_order_release);
    (void)std::signal(SIGINT, handleSignal);
    (void)std::signal(SIGTERM, handleSignal);
    (void)::SetConsoleCtrlHandler(handleConsoleCtrl, TRUE);
}

void
removeShutdownHandlers()
{
    (void)::SetConsoleCtrlHandler(handleConsoleCtrl, FALSE);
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

BOOL WINAPI
handleConsoleCtrl
(
    DWORD ctrlType
)
{
    switch (ctrlType)
    {
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
        case CTRL_CLOSE_EVENT:
        case CTRL_LOGOFF_EVENT:
        case CTRL_SHUTDOWN_EVENT:
            bShutdownRequested.store(true, std::memory_order_release);
            return TRUE;
        default: return FALSE;
    }
}

} // namespace

} // namespace vmxdeck::server
