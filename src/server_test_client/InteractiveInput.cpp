/**
 * @file InteractiveInput.cpp
 * @brief Key handling for the interactive `server_test_client`.
 */

/* ==== Application Includes ================================================ */
#include "InteractiveInput.h"

#include "MixerRows.h"

/* ==== Library Includes ==================================================== */
#include <fmt/format.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vmxdeck::server_test_client
{

/* ==== Forward Declarations ================================================ */

namespace
{

constexpr std::array<uint16_t, 5> kPeakPeriodsMs = {50U, 125U, 250U, 500U, 0U};

void adjustSelectedVolume(
    ClientModel      &model,
    InteractiveState &ui,
    int               deltaPercent
);
void toggleSelectedMute(ClientModel &model, InteractiveState &ui);
void moveSelection(const ClientModel &model, InteractiveState &ui, int delta);
void cyclePeakPeriod(ClientModel &model, InteractiveState &ui);
void toggleLogFreeze(const ClientModel &model, InteractiveState &ui);
void toggleTcpConnection(
    const std::shared_ptr<vmxdeck::server_transport::TcpClientTransport>
                     &pTcpTransport,
    InteractiveState &ui
);

} // namespace

/* ==== Public Function Implementations ===================================== */

bool
handleNavigationEvent
(
    const ftxui::Event &event,
    ClientModel        &model,
    InteractiveState   &ui
)
{
    if ((event == ftxui::Event::ArrowUp) ||
        (event == ftxui::Event::Character('k')))
    {
        moveSelection(model, ui, -1);
        return true;
    }

    if ((event == ftxui::Event::ArrowDown) ||
        (event == ftxui::Event::Character('j')))
    {
        moveSelection(model, ui, +1);
        return true;
    }

    if ((event == ftxui::Event::ArrowLeft) ||
        (event == ftxui::Event::Character('-')))
    {
        adjustSelectedVolume(model, ui, -5);
        return true;
    }

    if ((event == ftxui::Event::ArrowRight) ||
        (event == ftxui::Event::Character('+')) ||
        (event == ftxui::Event::Character('=')))
    {
        adjustSelectedVolume(model, ui, +5);
        return true;
    }

    if (event == ftxui::Event::Character('['))
    {
        adjustSelectedVolume(model, ui, -1);
        return true;
    }

    if (event == ftxui::Event::Character(']'))
    {
        adjustSelectedVolume(model, ui, +1);
        return true;
    }

    if ((event == ftxui::Event::Character('m')) ||
        (event == ftxui::Event::Character('M')) ||
        (event == ftxui::Event::Character(' ')))
    {
        toggleSelectedMute(model, ui);
        return true;
    }

    return false;
}

bool
handleCommandEvent
(
    const ftxui::Event &event,
    ClientModel        &model,
    const std::shared_ptr<vmxdeck::server_transport::TcpClientTransport>
                     &pTcpTransport,
    InteractiveState &ui
)
{
    if ((event == ftxui::Event::Character('r')) ||
        (event == ftxui::Event::Character('R')))
    {
        const bool bOk   = model.requestSnapshot();
        ui.statusMessage = bOk ? "Requested full snapshot (REQUEST_SNAPSHOT)"
                               : "Cannot request snapshot (not connected)";
        return true;
    }

    if ((event == ftxui::Event::Character('h')) ||
        (event == ftxui::Event::Character('H')))
    {
        const bool bOk   = model.rehandshake();
        ui.statusMessage = bOk ? "Sent HELLO (simulated client reboot / resync)"
                               : "Failed to send HELLO";
        return true;
    }

    if ((event == ftxui::Event::Character('p')) ||
        (event == ftxui::Event::Character('P')))
    {
        const bool bOk   = model.sendPing();
        ui.statusMessage = bOk ? "Sent heartbeat PING" : "Failed to send PING";
        return true;
    }

    if ((event == ftxui::Event::Character('t')) ||
        (event == ftxui::Event::Character('T')))
    {
        cyclePeakPeriod(model, ui);
        return true;
    }

    if ((event == ftxui::Event::Character('l')) ||
        (event == ftxui::Event::Character('L')))
    {
        toggleLogFreeze(model, ui);
        return true;
    }

    if ((event == ftxui::Event::Character('c')) ||
        (event == ftxui::Event::Character('C')))
    {
        toggleTcpConnection(pTcpTransport, ui);
        return true;
    }

    return false;
}

/* ==== Static Function Implementations ===================================== */

namespace
{

void
adjustSelectedVolume
(
    ClientModel      &model,
    InteractiveState &ui,
    int               deltaPercent
)
{
    const ClientSnapshot snap = model.snapshot();
    const auto           rows = buildMixerRows(snap);
    if (rows.empty())
    {
        ui.statusMessage = "No device or session selected";
        return;
    }
    const size_t idx = resolveSelection(rows, ui.selection, ui.selectedIndex);
    const MixerRow &target = rows[idx];
    const int       curPct = static_cast<int>(toPercent(target.volume));
    const int       newPct = std::clamp(curPct + deltaPercent, 0, 100);
    const float     newVol = static_cast<float>(newPct) / 100.0F;

    bool bSent = false;
    if (target.bIsDevice)
    {
        bSent = model.setDeviceVolume(target.handle, newVol);
    }
    else
    {
        bSent = model.setSessionVolume(target.handle, newVol);
    }

    ui.statusMessage = fmt::format(
        "{} {} #{} '{}' volume -> {}%", bSent ? "Sent" : "Failed to send",
        target.bIsDevice ? "DEV" : "SES", target.handle,
        truncateLabel(target.name, 20U), newPct
    );
}

void
toggleSelectedMute
(
    ClientModel      &model,
    InteractiveState &ui
)
{
    const ClientSnapshot snap = model.snapshot();
    const auto           rows = buildMixerRows(snap);
    if (rows.empty())
    {
        ui.statusMessage = "No device or session selected";
        return;
    }
    const size_t idx = resolveSelection(rows, ui.selection, ui.selectedIndex);
    const MixerRow &target   = rows[idx];
    const bool      bNewMute = !target.bIsMuted;

    bool bSent = false;
    if (target.bIsDevice)
    {
        bSent = model.setDeviceMute(target.handle, bNewMute);
    }
    else
    {
        bSent = model.setSessionMute(target.handle, bNewMute);
    }

    ui.statusMessage = fmt::format(
        "{} {} #{} '{}' mute -> {}", bSent ? "Sent" : "Failed to send",
        target.bIsDevice ? "DEV" : "SES", target.handle,
        truncateLabel(target.name, 20U), bNewMute ? "MUTED" : "UNMUTED"
    );
}

void
moveSelection
(
    const ClientModel &model,
    InteractiveState  &ui,
    int                delta
)
{
    const ClientSnapshot snap = model.snapshot();
    const auto           rows = buildMixerRows(snap);
    if (rows.empty())
    {
        return;
    }
    const size_t current =
        resolveSelection(rows, ui.selection, ui.selectedIndex);
    const int next = std::clamp(
        static_cast<int>(current) + delta, 0, static_cast<int>(rows.size()) - 1
    );
    ui.selectedIndex       = static_cast<size_t>(next);
    ui.selection.bValid    = true;
    ui.selection.bIsDevice = rows[ui.selectedIndex].bIsDevice;
    ui.selection.handle    = rows[ui.selectedIndex].handle;
}

void
cyclePeakPeriod
(
    ClientModel      &model,
    InteractiveState &ui
)
{
    const ClientSnapshot snap       = model.snapshot();
    const uint16_t       curPeriod  = snap.stats.activePeakPeriodMs;
    uint16_t             nextPeriod = kPeakPeriodsMs[0];
    for (size_t i = 0U; i < kPeakPeriodsMs.size(); ++i)
    {
        if (kPeakPeriodsMs[i] == curPeriod)
        {
            nextPeriod = kPeakPeriodsMs[(i + 1U) % kPeakPeriodsMs.size()];
            break;
        }
    }
    const bool bOk   = model.setPeakPeriod(nextPeriod);
    ui.statusMessage = bOk ? fmt::format(
                                 "Sent SET_PEAK_PERIOD -> {}ms{}", nextPeriod,
                                 (nextPeriod == 0U) ? " (disabled)" : ""
                             )
                           : "Failed to send SET_PEAK_PERIOD";
}

void
toggleLogFreeze
(
    const ClientModel &model,
    InteractiveState  &ui
)
{
    ui.bLogFrozen = !ui.bLogFrozen;
    if (ui.bLogFrozen)
    {
        ui.frozenEvents = model.snapshot().recentEvents;
        ui.statusMessage =
            "Protocol log paused (press 'l' to resume live tail)";
    }
    else
    {
        ui.frozenEvents.clear();
        ui.statusMessage = "Protocol log resumed";
    }
}

void
toggleTcpConnection
(
    const std::shared_ptr<vmxdeck::server_transport::TcpClientTransport>
                     &pTcpTransport,
    InteractiveState &ui
)
{
    if (!pTcpTransport)
    {
        ui.statusMessage = "Drop/Reconnect is only available in --tcp mode";
        return;
    }
    if (!ui.bManuallyDisconnected)
    {
        pTcpTransport->disconnect();
        ui.bManuallyDisconnected = true;
        ui.statusMessage =
            "Manually dropped TCP connection (press 'c' to reconnect)";
    }
    else
    {
        pTcpTransport->reconnect();
        ui.bManuallyDisconnected = false;
        ui.statusMessage         = "Reconnecting TCP transport...";
    }
}

} // namespace

} // namespace vmxdeck::server_test_client
