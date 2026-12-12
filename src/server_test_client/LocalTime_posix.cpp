/**
 * @file LocalTime_posix.cpp
 * @brief POSIX `localtime_r` wrapper.
 */

/* ==== Application Includes ================================================ */
#include "LocalTime.h"

namespace vmxdeck::server_test_client
{

/* ==== Public Function Implementations ===================================== */

std::tm
toLocalTime
(
    std::time_t time
)
{
    std::tm tmBuf{};
    (void)localtime_r(&time, &tmBuf);
    return tmBuf;
}

} // namespace vmxdeck::server_test_client
