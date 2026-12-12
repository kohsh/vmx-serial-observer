/**
 * @file LocalTime.h
 * @ingroup vmxdeck_server_test_client
 * @brief Thread-safe local-time conversion.
 *
 * CMake compiles `LocalTime_posix.cpp` (`localtime_r`) or
 * `LocalTime_windows.cpp` (`localtime_s`).
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <ctime>

namespace vmxdeck::server_test_client
{

/** @brief Converts @p time to broken-down local time without shared state. */
std::tm toLocalTime(std::time_t time);

} // namespace vmxdeck::server_test_client
