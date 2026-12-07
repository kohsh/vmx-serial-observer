/**
 * @file InteractiveRunner.cpp
 * @brief Implementation of `vso::server_test_client::runInteractive()`
 *        rendering live `vso::server_test_client::ClientSnapshot` state.
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include "InteractiveRunner.h"

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <fmt/format.h>
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>
#include <vso/wire_protocol/vmx_serial_if.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace vso::server_test_client
{

/* ========================================================================== */
/* Internal Types                                                             */
/* ========================================================================== */

namespace
{

constexpr std::array<uint16_t, 5> kPeakPeriodsMs = {50U, 125U, 250U, 500U, 0U};

struct MixerRow
{
    bool        bIsDevice    = true;
    uint16_t    handle       = VSO_INVALID_HANDLE;
    uint16_t    deviceHandle = VSO_INVALID_HANDLE;
    uint32_t    processId    = 0U;
    std::string name;
    uint8_t     state             = 0U;
    uint8_t     controlCapability = VSO_CONTROL_FULL;
    bool        bIsDefault        = false;
    bool        bIsSystemSounds   = false;
    vsoUq115_t  volume            = VSO_UQ1_15_ZERO;
    bool        bIsMuted          = false;
    vsoUq115_t  peak              = VSO_UQ1_15_ZERO;
};

struct SelectionKey
{
    bool     bValid    = false;
    bool     bIsDevice = true;
    uint16_t handle    = VSO_INVALID_HANDLE;
};

struct InteractiveState
{
    bool                       bModelStarted = false;
    bool                       bStartFailed  = false;
    SelectionKey               selection;
    size_t                     selectedIndex         = 0U;
    bool                       bManuallyDisconnected = false;
    bool                       bLogFrozen            = false;
    std::vector<ProtocolEvent> frozenEvents;
    std::string                statusMessage =
        "UI ready — arrow keys adjust volume, 'h' simulates MCU reboot";
};

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

unsigned int          toPercent(vsoUq115_t raw);
std::string           truncateLabel(const std::string &text, size_t maxChars);
std::vector<MixerRow> buildMixerRows(const ClientSnapshot &snap);
size_t resolveSelection(const std::vector<MixerRow> &rows, SelectionKey &key,
                        size_t fallbackIndex);
ftxui::Color   stateColor(ClientState state);
ftxui::Color   peakColor(float peak);
ftxui::Color   eventTypeColor(const ProtocolEvent &ev);
ftxui::Element renderHeader(const ClientSnapshot &snap,
                            bool                  bManuallyDisconnected);
ftxui::Element renderMixerRow(const MixerRow &row, bool bSelected);
ftxui::Element renderMixerPanel(const ClientSnapshot        &snap,
                                const std::vector<MixerRow> &rows,
                                size_t                       selectedIndex);
ftxui::Element renderProtocolLogPanel(const ClientSnapshot &snap,
                                      bool                  bLogFrozen);
ftxui::Element renderFooter(const std::string &statusMessage,
                            bool               bHasTcpTransport);
void           adjustSelectedVolume(ClientModel &model, InteractiveState &ui,
                                    int deltaPercent);
void           toggleSelectedMute(ClientModel &model, InteractiveState &ui);
void moveSelection(const ClientModel &model, InteractiveState &ui, int delta);
void cyclePeakPeriod(ClientModel &model, InteractiveState &ui);
void toggleLogFreeze(const ClientModel &model, InteractiveState &ui);
void toggleTcpConnection(
    const std::shared_ptr<vso::server_transport::TcpClientTransport>
                     &pTcpTransport,
    InteractiveState &ui);
bool handleNavigationEvent(const ftxui::Event &event, ClientModel &model,
                           InteractiveState &ui);
bool handleCommandEvent(
    const ftxui::Event &event, ClientModel &model,
    const std::shared_ptr<vso::server_transport::TcpClientTransport>
                     &pTcpTransport,
    InteractiveState &ui);

} // namespace

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

int runInteractive(
    ClientModel &model,
    const std::shared_ptr<vso::server_transport::TcpClientTransport>
        &pTcpTransport)
{
    auto screen = ftxui::ScreenInteractive::Fullscreen();
    screen.ForceHandleCtrlC(false);

    std::atomic<bool> bUiAlive{false};
    const auto        notifyUi = [&screen, &bUiAlive]
    {
        if (bUiAlive.load(std::memory_order_acquire))
        {
            screen.PostEvent(ftxui::Event::Custom);
        }
    };

    ClientCallbacks cbs;
    cbs.onStateChanged = [notifyUi](ClientState)
    {
        notifyUi();
    };
    cbs.onModelUpdated = [notifyUi]
    {
        notifyUi();
    };
    cbs.onSnapshotComplete = [notifyUi](uint32_t, size_t, size_t)
    {
        notifyUi();
    };
    cbs.onProtocolEvent = [notifyUi](const ProtocolEvent &)
    {
        notifyUi();
    };
    model.setCallbacks(std::move(cbs));

    InteractiveState ui;

    const auto requestExit = [&]
    {
        bUiAlive.store(false, std::memory_order_release);
        model.setCallbacks({});
        screen.Exit();
    };

    const auto root = ftxui::Renderer(
        [&]
        {
            if (!ui.bModelStarted)
            {
                ui.bModelStarted = true;
                bUiAlive.store(true, std::memory_order_release);
                if (!model.start())
                {
                    ui.bStartFailed = true;
                    requestExit();
                }
            }

            ClientSnapshot snap = model.snapshot();
            if (ui.bLogFrozen)
            {
                snap.recentEvents = ui.frozenEvents;
            }
            const auto rows = buildMixerRows(snap);
            ui.selectedIndex =
                resolveSelection(rows, ui.selection, ui.selectedIndex);

            return ftxui::vbox({
                renderHeader(snap, ui.bManuallyDisconnected),
                renderMixerPanel(snap, rows, ui.selectedIndex),
                renderProtocolLogPanel(snap, ui.bLogFrozen),
                renderFooter(ui.statusMessage, pTcpTransport != nullptr),
            });
        });

    const auto app = ftxui::CatchEvent(
        root,
        [&](const ftxui::Event &event)
        {
            if (event == ftxui::Event::Custom)
            {
                return true;
            }

            if ((event == ftxui::Event::Character('q')) ||
                (event == ftxui::Event::Character('Q')) ||
                (event == ftxui::Event::Escape) ||
                (event == ftxui::Event::CtrlC))
            {
                requestExit();
                return true;
            }

            if (handleNavigationEvent(event, model, ui))
            {
                return true;
            }

            return handleCommandEvent(event, model, pTcpTransport, ui);
        });

    screen.Loop(app);

    bUiAlive.store(false, std::memory_order_release);
    model.setCallbacks({});
    model.stop();
    return ui.bStartFailed ? EXIT_FAILURE : EXIT_SUCCESS;
}

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

namespace
{

unsigned int toPercent(vsoUq115_t raw)
{
    const float value = vsoUq115ToFloat(raw);
    const int   pct   = static_cast<int>(std::lround(value * 100.0F));
    return static_cast<unsigned int>(std::clamp(pct, 0, 100));
}

std::string truncateLabel(const std::string &text, size_t maxChars)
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

std::vector<MixerRow> buildMixerRows(const ClientSnapshot &snap)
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

size_t resolveSelection(const std::vector<MixerRow> &rows, SelectionKey &key,
                        size_t fallbackIndex)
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

ftxui::Color stateColor(ClientState state)
{
    switch (state)
    {
        case ClientState::Connected: return ftxui::Color::GreenLight;
        case ClientState::Syncing: return ftxui::Color::YellowLight;
        case ClientState::Handshaking: return ftxui::Color::CyanLight;
        case ClientState::Disconnected:
        default: return ftxui::Color::RedLight;
    }
}

ftxui::Color peakColor(float peak)
{
    if (peak >= 0.85F)
    {
        return ftxui::Color::RedLight;
    }
    if (peak >= 0.60F)
    {
        return ftxui::Color::YellowLight;
    }
    return ftxui::Color::GreenLight;
}

ftxui::Color eventTypeColor(const ProtocolEvent &ev)
{
    if (ev.direction == "SYS")
    {
        return ftxui::Color::MagentaLight;
    }
    if (ev.direction == "TX")
    {
        return ftxui::Color::CyanLight;
    }
    if ((ev.msgType == "NACK") || (ev.msgType == "ERROR"))
    {
        return ftxui::Color::RedLight;
    }
    if ((ev.msgType == "SNAPSHOT_BEGIN") || (ev.msgType == "SNAPSHOT_END"))
    {
        return ftxui::Color::YellowLight;
    }
    if ((ev.msgType == "PING") || (ev.msgType == "PONG") ||
        (ev.msgType == "PEAK_BATCH"))
    {
        return ftxui::Color::GrayLight;
    }
    return ftxui::Color::GreenLight;
}

ftxui::Element renderHeader(const ClientSnapshot &snap,
                            bool                  bManuallyDisconnected)
{
    using namespace ftxui;

    const std::string endpointText =
        snap.endpoint.empty() ? std::string("<none>") : snap.endpoint;
    const std::string rttText = (snap.stats.lastRttMs >= 0)
                                    ? fmt::format("{}ms", snap.stats.lastRttMs)
                                    : std::string("--");
    const std::string peakText =
        (snap.stats.activePeakPeriodMs > 0U)
            ? fmt::format("{}ms", snap.stats.activePeakPeriodMs)
            : std::string("OFF");

    const auto badge =
        text(fmt::format(" {} ", clientStateToString(snap.state))) | bold |
        bgcolor(stateColor(snap.state)) | color(Color::Black);

    Elements topRow = {
        text(" VMX Serial Observer ") | bold | color(Color::White),
        text(" "),
        badge,
    };

    if (bManuallyDisconnected)
    {
        topRow.push_back(text(" [PAUSED] ") | bold | color(Color::YellowLight));
    }

    topRow.push_back(
        text(fmt::format("  endpoint={}  epoch={}  peak={}  rtt={}",
                         endpointText, snap.stats.sessionEpoch, peakText,
                         rttText)) |
        color(Color::GrayLight));

    const auto errStyle = [](uint32_t count)
    {
        return (count > 0U) ? (bold | color(Color::RedLight))
                            : color(Color::GrayDark);
    };

    const auto statsRow = hbox({
        text(fmt::format(" TX:{}", snap.stats.framesTx)) |
            color(Color::CyanLight),
        text(fmt::format("  RX:{}", snap.stats.framesRx)) |
            color(Color::GreenLight),
        text(fmt::format("  PEAKS:{}", snap.stats.peakBatchesRx)) |
            color(Color::GrayLight),
        text(fmt::format("  SNAP:{}", snap.stats.snapshotsCompleted)) |
            color(Color::YellowLight),
        text(fmt::format("  ACK:{}", snap.stats.acksReceived)) |
            color(Color::Green),
        text(fmt::format("  NACK:{}", snap.stats.nacksReceived)) |
            errStyle(snap.stats.nacksReceived),
        text(fmt::format("  CRC_ERR:{}", snap.stats.crcErrors)) |
            errStyle(snap.stats.crcErrors),
        text(fmt::format("  COBS_ERR:{}", snap.stats.cobsErrors)) |
            errStyle(snap.stats.cobsErrors),
    });

    return vbox({
               hbox(std::move(topRow)),
               statsRow,
           }) |
           border;
}

ftxui::Element renderMixerRow(const MixerRow &row, bool bSelected)
{
    using namespace ftxui;

    const float        volFloat  = vsoUq115ToFloat(row.volume);
    const float        peakFloat = vsoUq115ToFloat(row.peak);
    const unsigned int volPct    = toPercent(row.volume);
    const unsigned int peakPct   = toPercent(row.peak);

    std::string label;
    if (row.bIsDevice)
    {
        label = fmt::format("[DEV #{:<2}] {}{}", row.handle,
                            truncateLabel(row.name, 24U),
                            row.bIsDefault ? " *" : "");
    }
    else
    {
        const std::string tag = row.bIsSystemSounds ? " [SYS]" : "";
        const std::string cap =
            (row.controlCapability == VSO_CONTROL_UNSUPPORTED) ? " [RO]" : "";
        label = fmt::format("  └─ [SES #{:<2}] {}{}{}", row.handle,
                            truncateLabel(row.name, 20U), tag, cap);
    }

    const auto pointerEl =
        text(bSelected ? "▶ " : "  ") |
        (bSelected ? (bold | color(Color::CyanLight)) : color(Color::GrayDark));

    auto labelColor = row.bIsDevice ? Color::White : Color::GrayLight;
    if (!row.bIsDevice && (row.controlCapability == VSO_CONTROL_UNSUPPORTED))
    {
        labelColor = Color::GrayDark;
    }

    const auto labelEl = text(label) | (row.bIsDevice ? bold : nothing) |
                         color(labelColor) | size(WIDTH, EQUAL, 40);

    const auto muteEl = row.bIsMuted
                            ? (text(" [MUTE] ") | bold | color(Color::RedLight))
                            : (text(" [ ON ] ") | color(Color::Green));

    const auto volGaugeColor =
        row.bIsMuted ? Color::GrayDark : Color::CyanLight;
    const auto volSection = hbox({
        text("Vol ") | color(Color::GrayLight),
        gauge(volFloat) | color(volGaugeColor) | size(WIDTH, EQUAL, 16),
        text(fmt::format(" {:3}% (0x{:04X}) ", volPct, row.volume)) |
            color(Color::GrayLight),
    });

    const auto peakSection = hbox({
        text("Peak ") | color(Color::GrayLight),
        gauge(peakFloat) | color(peakColor(peakFloat)) | size(WIDTH, EQUAL, 12),
        text(fmt::format(" {:3}%", peakPct)) | color(Color::GrayLight),
    });

    auto line = hbox({
        pointerEl,
        labelEl,
        muteEl,
        volSection,
        peakSection,
        filler(),
    });

    if (bSelected)
    {
        return line | inverted | focus;
    }
    return line;
}

ftxui::Element renderMixerPanel(const ClientSnapshot        &snap,
                                const std::vector<MixerRow> &rows,
                                size_t                       selectedIndex)
{
    using namespace ftxui;

    const std::string title =
        fmt::format(" Audio Mixer ({} devices, {} sessions) ",
                    snap.devices.size(), snap.sessions.size());

    Element body;
    if (rows.empty())
    {
        std::string msg = "No audio devices reported.";
        if (snap.state == ClientState::Disconnected)
        {
            msg = "Disconnected — waiting for server connection...";
        }
        else if (snap.state == ClientState::Handshaking)
        {
            msg = "Handshaking with server (HELLO)...";
        }
        else if (snap.state == ClientState::Syncing)
        {
            msg = "Syncing initial snapshot from server...";
        }
        body = center(text(msg) | color(Color::GrayLight));
    }
    else
    {
        Elements rowElements;
        rowElements.reserve(rows.size());
        for (size_t i = 0U; i < rows.size(); ++i)
        {
            rowElements.push_back(renderMixerRow(rows[i], i == selectedIndex));
        }
        body = vbox(std::move(rowElements)) | yframe;
    }

    return window(text(title) | bold | color(Color::CyanLight), body) | flex;
}

ftxui::Element renderProtocolLogPanel(const ClientSnapshot &snap,
                                      bool                  bLogFrozen)
{
    using namespace ftxui;

    const std::string title =
        fmt::format(" Live Serial Protocol Feed ({} events){} ",
                    snap.recentEvents.size(), bLogFrozen ? " [PAUSED]" : "");

    Element body;
    if (snap.recentEvents.empty())
    {
        body = center(text("No protocol frames observed yet...") |
                      color(Color::GrayDark));
    }
    else
    {
        Elements lines;
        lines.reserve(snap.recentEvents.size());
        for (size_t i = 0U; i < snap.recentEvents.size(); ++i)
        {
            const auto &ev      = snap.recentEvents[i];
            const bool  bIsLast = (i + 1U == snap.recentEvents.size());
            Color       dirClr  = Color::MagentaLight;
            if (ev.direction == "TX")
            {
                dirClr = Color::CyanLight;
            }
            else if (ev.direction == "RX")
            {
                dirClr = Color::GreenLight;
            }
            const auto lineEl = hbox({
                text(ev.timestamp + " ") | color(Color::GrayDark),
                text(fmt::format("{:<3} ", ev.direction)) | bold |
                    color(dirClr),
                text(fmt::format("{:<18} ", ev.msgType)) |
                    color(eventTypeColor(ev)),
                text(ev.detail) | color(Color::White),
            });

            if (bIsLast && !bLogFrozen)
            {
                lines.push_back(lineEl | focus);
            }
            else
            {
                lines.push_back(lineEl);
            }
        }
        body = vbox(std::move(lines)) | yframe;
    }

    return window(text(title) | bold | color(Color::YellowLight), body) |
           size(HEIGHT, LESS_THAN, 16) | size(HEIGHT, GREATER_THAN, 7);
}

ftxui::Element renderFooter(const std::string &statusMessage,
                            bool               bHasTcpTransport)
{
    using namespace ftxui;

    const std::string line1 =
        " ↑/↓(j/k): Select  ←/→(-/+): Vol ±5%  [/]: Vol ±1%  m/Space: Mute  "
        "q: Quit";
    const std::string line2 =
        bHasTcpTransport
            ? " r: Resync  h: Re-handshake  p: Ping  t: Peak rate  c: "
              "Drop/Reconnect  l: Pause log"
            : " r: Resync  h: Re-handshake  p: Ping  t: Peak rate  l: Pause "
              "log";

    Elements rows;
    if (!statusMessage.empty())
    {
        rows.push_back(text(" > " + statusMessage) | color(Color::CyanLight));
    }
    rows.push_back(text(line1) | color(Color::GrayLight));
    rows.push_back(text(line2) | color(Color::GrayDark));
    return vbox(std::move(rows));
}

void adjustSelectedVolume(ClientModel &model, InteractiveState &ui,
                          int deltaPercent)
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
        truncateLabel(target.name, 20U), newPct);
}

void toggleSelectedMute(ClientModel &model, InteractiveState &ui)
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
        truncateLabel(target.name, 20U), bNewMute ? "MUTED" : "UNMUTED");
}

void moveSelection(const ClientModel &model, InteractiveState &ui, int delta)
{
    const ClientSnapshot snap = model.snapshot();
    const auto           rows = buildMixerRows(snap);
    if (rows.empty())
    {
        return;
    }
    const size_t current =
        resolveSelection(rows, ui.selection, ui.selectedIndex);
    const int next         = std::clamp(static_cast<int>(current) + delta, 0,
                                        static_cast<int>(rows.size()) - 1);
    ui.selectedIndex       = static_cast<size_t>(next);
    ui.selection.bValid    = true;
    ui.selection.bIsDevice = rows[ui.selectedIndex].bIsDevice;
    ui.selection.handle    = rows[ui.selectedIndex].handle;
}

void cyclePeakPeriod(ClientModel &model, InteractiveState &ui)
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
    const bool bOk = model.setPeakPeriod(nextPeriod);
    ui.statusMessage =
        bOk ? fmt::format("Sent SET_PEAK_PERIOD -> {}ms{}", nextPeriod,
                          (nextPeriod == 0U) ? " (disabled)" : "")
            : "Failed to send SET_PEAK_PERIOD";
}

void toggleLogFreeze(const ClientModel &model, InteractiveState &ui)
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

void toggleTcpConnection(
    const std::shared_ptr<vso::server_transport::TcpClientTransport>
                     &pTcpTransport,
    InteractiveState &ui)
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

bool handleNavigationEvent(const ftxui::Event &event, ClientModel &model,
                           InteractiveState &ui)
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

bool handleCommandEvent(
    const ftxui::Event &event, ClientModel &model,
    const std::shared_ptr<vso::server_transport::TcpClientTransport>
                     &pTcpTransport,
    InteractiveState &ui)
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

} // namespace

} // namespace vso::server_test_client
