/**
 * @file MixerRows.cpp
 * @brief Interactive mixer row building and selection tracking.
 */

/* ==== Application Includes ================================================ */
#include "MixerRows.h"

/* ==== Library Includes ==================================================== */
#include <vmxdeck/wire_protocol/codec.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cmath>

namespace vmxdeck::server_test_client
{

/* ==== Public Function Implementations ===================================== */

unsigned int
toPercent
(
    vmxDeckUq115_t raw
)
{
    const float value = vmxDeckUq115ToFloat(raw);
    const int   pct   = static_cast<int>(std::lround(value * 100.0F));
    return static_cast<unsigned int>(std::clamp(pct, 0, 100));
}

std::string
truncateLabel
(
    const std::string &text,
    size_t             maxChars
)
{
    if (text.size() <= maxChars)
    {
        return text;
    }
    if (maxChars <= 3U)
    {
        return text.substr(0U, maxChars);
    }
    return text.substr(0U, maxChars - 3U) + "...";
}

std::vector<MixerRow>
buildMixerRows
(
    const ClientSnapshot &snap
)
{
    std::vector<MixerRow> rows;
    rows.reserve(snap.devices.size() + snap.sessions.size());

    std::vector<bool> bSessionPlaced(snap.sessions.size(), false);

    for (const auto &dev : snap.devices)
    {
        MixerRow devRow;
        devRow.bIsDevice    = true;
        devRow.handle       = dev.handle;
        devRow.deviceHandle = dev.handle;
        devRow.name         = dev.name;
        devRow.state        = dev.state;
        devRow.bIsDefault   = dev.bIsDefault;
        devRow.volume       = dev.volume;
        devRow.bIsMuted     = dev.bIsMuted;
        devRow.peak         = dev.peak;
        rows.push_back(std::move(devRow));

        for (size_t i = 0U; i < snap.sessions.size(); ++i)
        {
            const auto &ses = snap.sessions[i];
            if (ses.deviceHandle == dev.handle)
            {
                MixerRow sesRow;
                sesRow.bIsDevice         = false;
                sesRow.handle            = ses.handle;
                sesRow.deviceHandle      = ses.deviceHandle;
                sesRow.processId         = ses.processId;
                sesRow.name              = ses.name;
                sesRow.state             = ses.state;
                sesRow.controlCapability = ses.controlCapability;
                sesRow.bIsSystemSounds   = ses.bIsSystemSounds;
                sesRow.volume            = ses.volume;
                sesRow.bIsMuted          = ses.bIsMuted;
                sesRow.peak              = ses.peak;
                rows.push_back(std::move(sesRow));
                bSessionPlaced[i] = true;
            }
        }
    }

    for (size_t i = 0U; i < snap.sessions.size(); ++i)
    {
        if (!bSessionPlaced[i])
        {
            const auto &ses = snap.sessions[i];
            MixerRow    sesRow;
            sesRow.bIsDevice         = false;
            sesRow.handle            = ses.handle;
            sesRow.deviceHandle      = ses.deviceHandle;
            sesRow.processId         = ses.processId;
            sesRow.name              = ses.name;
            sesRow.state             = ses.state;
            sesRow.controlCapability = ses.controlCapability;
            sesRow.bIsSystemSounds   = ses.bIsSystemSounds;
            sesRow.volume            = ses.volume;
            sesRow.bIsMuted          = ses.bIsMuted;
            sesRow.peak              = ses.peak;
            rows.push_back(std::move(sesRow));
        }
    }

    return rows;
}

size_t
resolveSelection
(
    const std::vector<MixerRow> &rows,
    SelectionKey                &key,
    size_t                       fallbackIndex
)
{
    if (rows.empty())
    {
        key.bValid = false;
        return 0U;
    }

    if (key.bValid)
    {
        for (size_t i = 0U; i < rows.size(); ++i)
        {
            if ((rows[i].bIsDevice == key.bIsDevice) &&
                (rows[i].handle == key.handle))
            {
                return i;
            }
        }
    }

    const size_t clamped = std::min(fallbackIndex, rows.size() - 1U);
    key.bValid           = true;
    key.bIsDevice        = rows[clamped].bIsDevice;
    key.handle           = rows[clamped].handle;
    return clamped;
}

} // namespace vmxdeck::server_test_client
