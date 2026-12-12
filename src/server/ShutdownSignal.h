/**
 * @file ShutdownSignal.h
 * @ingroup vmxdeck_server
 * @brief Process-wide "please shut down" flag raised by OS termination
 *        signals.
 *
 * CMake compiles exactly one implementation: `ShutdownSignal_posix.cpp`
 * (SIGINT / SIGTERM / SIGHUP) or `ShutdownSignal_windows.cpp` (SIGINT /
 * SIGTERM plus console Ctrl+C, Ctrl+Break, close, logoff and shutdown events).
 */
#pragma once

namespace vmxdeck::server
{

/** @brief Clears the flag and installs the platform's termination handlers. */
void installShutdownHandlers();

/** @brief Removes handlers that need explicit removal (Windows console). */
void removeShutdownHandlers();

/** @brief True once a termination signal has been received. Thread-safe. */
bool isShutdownRequested();

} // namespace vmxdeck::server
