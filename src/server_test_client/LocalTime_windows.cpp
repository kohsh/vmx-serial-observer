/**
 * @file LocalTime_windows.cpp
 * @brief Windows `localtime_s` wrapper.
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
    (void)localtime_s(&tmBuf, &time);
    return tmBuf;
}

} // namespace vmxdeck::server_test_client
