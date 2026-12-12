/**
 * @file SerialDiscovery.cpp
 * @brief Platform-independent serial port discovery: sorting, name-based
 * scoring and formatting. Enumeration lives in `SerialEnumerator_*.cpp`.
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/server_transport/SerialDiscovery.h>

#include "SerialEnumerator.h"

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cctype>
#include <cstdio>

namespace vmxdeck::server_transport
{

/* ==== Forward Declarations ================================================ */

namespace
{

std::string toLowerCopy(const std::string &in);
bool
containsCaseInsensitive(const std::string &haystack, const std::string &needle);
bool
startsWithCaseInsensitive(const std::string &str, const std::string &prefix);

} // namespace

/* ==== Public Function Implementations ===================================== */

std::vector<SerialPortInfo>
enumerateSerialPorts()
{
    std::vector<SerialPortInfo> ports = enumeratePlatformSerialPorts();

    std::ranges::sort(
        ports, [](const SerialPortInfo &lhs, const SerialPortInfo &rhs)
        { return lhs.port < rhs.port; }
    );
    return ports;
}

int
scoreSerialPort
(
    const SerialPortInfo      &info,
    const SerialMatchCriteria &criteria
)
{
    if (info.port.empty())
    {
        return 0;
    }

    constexpr int kSerialPrefixWeight = 45;
    constexpr int kProductWeight      = 35;
    constexpr int kManufacturerWeight = 20;

    int score = 0;
    if (!criteria.serialPrefix.empty() &&
        startsWithCaseInsensitive(info.serialNumber, criteria.serialPrefix))
    {
        score += kSerialPrefixWeight;
    }
    if (!criteria.product.empty() &&
        containsCaseInsensitive(info.product, criteria.product))
    {
        score += kProductWeight;
    }
    if (!criteria.manufacturer.empty() &&
        containsCaseInsensitive(info.manufacturer, criteria.manufacturer))
    {
        score += kManufacturerWeight;
    }
    return score;
}

std::optional<SerialPortInfo>
findBestSerialPort
(
    const std::vector<SerialPortInfo> &ports,
    const SerialMatchCriteria         &criteria
)
{
    int                           bestScore = 0;
    std::optional<SerialPortInfo> best;

    for (const auto &info : ports)
    {
        const int score = scoreSerialPort(info, criteria);
        if (score <= 0)
        {
            continue;
        }
        if (!best.has_value() || score > bestScore ||
            (score == bestScore && info.port < best->port))
        {
            bestScore = score;
            best      = info;
        }
    }

    return best;
}

std::optional<SerialPortInfo>
detectSerialPort
(
    const SerialMatchCriteria &criteria
)
{
    return findBestSerialPort(enumerateSerialPorts(), criteria);
}

std::string
formatSerialPortInfo
(
    const SerialPortInfo &info
)
{
    char vidPid[32]{};
    if (info.vid != 0U || info.pid != 0U)
    {
        std::snprintf(vidPid, sizeof(vidPid), "%04X:%04X", info.vid, info.pid);
    }
    else
    {
        std::snprintf(vidPid, sizeof(vidPid), "non-USB");
    }

    std::string out = info.port + " [" + vidPid + "]";
    if (!info.product.empty())
    {
        out += " \"" + info.product + "\"";
    }
    if (!info.serialNumber.empty())
    {
        out += " sn=" + info.serialNumber;
    }
    return out;
}

/* ==== Static Function Implementations ===================================== */

namespace
{

std::string
toLowerCopy
(
    const std::string &in
)
{
    std::string out;
    out.reserve(in.size());
    for (const unsigned char ch : in)
    {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

bool
containsCaseInsensitive
(
    const std::string &haystack,
    const std::string &needle
)
{
    if (needle.empty())
    {
        return false;
    }
    return toLowerCopy(haystack).find(toLowerCopy(needle)) != std::string::npos;
}

bool
startsWithCaseInsensitive
(
    const std::string &str,
    const std::string &prefix
)
{
    if (str.size() < prefix.size())
    {
        return false;
    }
    for (size_t i = 0U; i < prefix.size(); ++i)
    {
        if (std::tolower(static_cast<unsigned char>(str[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i])))
        {
            return false;
        }
    }
    return true;
}

} // namespace

} // namespace vmxdeck::server_transport
