/**
 * @file InteractiveRunner.cpp
 * @brief Implementation of `vso::server_test_client::runInteractive()` rendering live `vso::server_test_client::ClientSnapshot` state.
 */
#include "InteractiveRunner.h"

#include <vso/wire_protocol/vmx_serial_if.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include <fmt/format.h>
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

namespace vso::server_test_client
{

namespace
{

struct MixerRow
{
    bool         isDevice          = true;
    uint16_t     handle            = VSO_INVALID_HANDLE;
    uint16_t     deviceHandle      = VSO_INVALID_HANDLE;
    uint32_t     processId         = 0u;
    std::string  name;
    uint8_t      state             = 0u;
    uint8_t      controlCapability = VSO_CONTROL_FULL;
    bool         isDefault         = false;
    bool         isSystemSounds    = false;
    vso_uq1_15_t volume            = VSO_UQ1_15_ZERO;
    bool         isMuted           = false;
    vso_uq1_15_t peak              = VSO_UQ1_15_ZERO;
};

struct SelectionKey
{
    bool     valid    = false;
    bool     isDevice = true;
    uint16_t handle   = VSO_INVALID_HANDLE;
};

unsigned int
toPercent(vso_uq1_15_t raw)
{
    const float value = vso_uq1_15_to_float(raw);
    const int   pct   = static_cast<int>(std::lround(value * 100.0f));
    return static_cast<unsigned int>(std::clamp(pct, 0, 100));
}

std::string
truncateLabel(const std::string &text, size_t maxChars)
{
    if (text.size() <= maxChars)
    {
        return text;
    }
    if (maxChars <= 3u)
    {
        return text.substr(0u, maxChars);
    }
    return text.substr(0u, maxChars - 3u) + "...";
}

std::vector<MixerRow>
buildMixerRows(const ClientSnapshot &snap)
{
    std::vector<MixerRow> rows;
    rows.reserve(snap.devices.size() + snap.sessions.size());

    std::vector<bool> sessionPlaced(snap.sessions.size(), false);

    for (const auto &dev : snap.devices)
    {
        MixerRow devRow;
        devRow.isDevice     = true;
        devRow.handle       = dev.handle;
        devRow.deviceHandle = dev.handle;
        devRow.name         = dev.name;
        devRow.state        = dev.state;
        devRow.isDefault    = dev.isDefault;
        devRow.volume       = dev.volume;
        devRow.isMuted      = dev.isMuted;
        devRow.peak         = dev.peak;
        rows.push_back(std::move(devRow));

        for (size_t i = 0u; i < snap.sessions.size(); ++i)
        {
            const auto &ses = snap.sessions[i];
            if (ses.deviceHandle == dev.handle)
            {
                MixerRow sesRow;
                sesRow.isDevice          = false;
                sesRow.handle            = ses.handle;
                sesRow.deviceHandle      = ses.deviceHandle;
                sesRow.processId         = ses.processId;
                sesRow.name              = ses.name;
                sesRow.state             = ses.state;
                sesRow.controlCapability = ses.controlCapability;
                sesRow.isSystemSounds    = ses.isSystemSounds;
                sesRow.volume            = ses.volume;
                sesRow.isMuted           = ses.isMuted;
                sesRow.peak              = ses.peak;
                rows.push_back(std::move(sesRow));
                sessionPlaced[i] = true;
            }
        }
    }

    for (size_t i = 0u; i < snap.sessions.size(); ++i)
    {
        if (!sessionPlaced[i])
        {
            const auto &ses = snap.sessions[i];
            MixerRow    sesRow;
            sesRow.isDevice          = false;
            sesRow.handle            = ses.handle;
            sesRow.deviceHandle      = ses.deviceHandle;
            sesRow.processId         = ses.processId;
            sesRow.name              = ses.name;
            sesRow.state             = ses.state;
            sesRow.controlCapability = ses.controlCapability;
            sesRow.isSystemSounds    = ses.isSystemSounds;
            sesRow.volume            = ses.volume;
            sesRow.isMuted           = ses.isMuted;
            sesRow.peak              = ses.peak;
            rows.push_back(std::move(sesRow));
        }
    }

    return rows;
}

size_t
resolveSelection(const std::vector<MixerRow> &rows, SelectionKey &key, size_t fallbackIndex)
{
    if (rows.empty())
    {
        key.valid = false;
        return 0u;
    }

    if (key.valid)
    {
        for (size_t i = 0u; i < rows.size(); ++i)
        {
            if ((rows[i].isDevice == key.isDevice) && (rows[i].handle == key.handle))
            {
                return i;
            }
        }
    }

    const size_t clamped = std::min(fallbackIndex, rows.size() - 1u);
    key.valid            = true;
    key.isDevice         = rows[clamped].isDevice;
    key.handle           = rows[clamped].handle;
    return clamped;
}

ftxui::Color
stateColor(ClientState state)
{
    switch (state)
    {
        case ClientState::Connected:
            return ftxui::Color::GreenLight;
        case ClientState::Syncing:
            return ftxui::Color::YellowLight;
        case ClientState::Handshaking:
            return ftxui::Color::CyanLight;
        case ClientState::Disconnected:
        default:
            return ftxui::Color::RedLight;
    }
}

ftxui::Color
peakColor(float peak)
{
    if (peak >= 0.85f)
    {
        return ftxui::Color::RedLight;
    }
    if (peak >= 0.60f)
    {
        return ftxui::Color::YellowLight;
    }
    return ftxui::Color::GreenLight;
}

ftxui::Color
eventTypeColor(const ProtocolEvent &ev)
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
    if ((ev.msgType == "PING") || (ev.msgType == "PONG") || (ev.msgType == "PEAK_BATCH"))
    {
        return ftxui::Color::GrayLight;
    }
    return ftxui::Color::GreenLight;
}

ftxui::Element
renderHeader(const ClientSnapshot &snap, bool manuallyDisconnected)
{
    using namespace ftxui;

    const std::string endpointText = snap.endpoint.empty() ? std::string("<none>") : snap.endpoint;
    const std::string rttText =
        (snap.stats.lastRttMs >= 0) ? fmt::format("{}ms", snap.stats.lastRttMs) : std::string("--");
    const std::string peakText =
        (snap.stats.activePeakPeriodMs > 0u) ? fmt::format("{}ms", snap.stats.activePeakPeriodMs) : std::string("OFF");

    auto badge = text(fmt::format(" {} ", clientStateToString(snap.state))) | bold |
                 bgcolor(stateColor(snap.state)) | color(Color::Black);

    Elements topRow = {
        text(" VMX Serial Observer ") | bold | color(Color::White),
        text(" "),
        badge,
    };

    if (manuallyDisconnected)
    {
        topRow.push_back(text(" [PAUSED] ") | bold | color(Color::YellowLight));
    }

    topRow.push_back(text(fmt::format("  endpoint={}  epoch={}  peak={}  rtt={}",
                                      endpointText,
                                      snap.stats.sessionEpoch,
                                      peakText,
                                      rttText)) |
                     color(Color::GrayLight));

    auto errStyle = [](uint32_t count) {
        return (count > 0u) ? (bold | color(Color::RedLight)) : color(Color::GrayDark);
    };

    auto statsRow = hbox({
        text(fmt::format(" TX:{}", snap.stats.framesTx)) | color(Color::CyanLight),
        text(fmt::format("  RX:{}", snap.stats.framesRx)) | color(Color::GreenLight),
        text(fmt::format("  PEAKS:{}", snap.stats.peakBatchesRx)) | color(Color::GrayLight),
        text(fmt::format("  SNAP:{}", snap.stats.snapshotsCompleted)) | color(Color::YellowLight),
        text(fmt::format("  ACK:{}", snap.stats.acksReceived)) | color(Color::Green),
        text(fmt::format("  NACK:{}", snap.stats.nacksReceived)) | errStyle(snap.stats.nacksReceived),
        text(fmt::format("  CRC_ERR:{}", snap.stats.crcErrors)) | errStyle(snap.stats.crcErrors),
        text(fmt::format("  COBS_ERR:{}", snap.stats.cobsErrors)) | errStyle(snap.stats.cobsErrors),
    });

    return vbox({
               hbox(std::move(topRow)),
               statsRow,
           }) |
           border;
}

ftxui::Element
renderMixerRow(const MixerRow &row, bool selected)
{
    using namespace ftxui;

    const float        volFloat  = vso_uq1_15_to_float(row.volume);
    const float        peakFloat = vso_uq1_15_to_float(row.peak);
    const unsigned int volPct    = toPercent(row.volume);
    const unsigned int peakPct   = toPercent(row.peak);

    std::string label;
    if (row.isDevice)
    {
        label = fmt::format(
            "[DEV #{:<2}] {}{}",
            row.handle,
            truncateLabel(row.name, 24u),
            row.isDefault ? " *" : "");
    }
    else
    {
        const std::string tag = row.isSystemSounds ? " [SYS]" : "";
        const std::string cap =
            (row.controlCapability == VSO_CONTROL_UNSUPPORTED) ? " [RO]" : "";
        label = fmt::format(
            "  └─ [SES #{:<2}] {}{}{}",
            row.handle,
            truncateLabel(row.name, 20u),
            tag,
            cap);
    }

    auto pointerEl = text(selected ? "▶ " : "  ") |
                     (selected ? (bold | color(Color::CyanLight)) : color(Color::GrayDark));

    auto labelColor = row.isDevice ? Color::White : Color::GrayLight;
    if (!row.isDevice && (row.controlCapability == VSO_CONTROL_UNSUPPORTED))
    {
        labelColor = Color::GrayDark;
    }

    auto labelEl = text(label) | (row.isDevice ? bold : nothing) | color(labelColor) |
                   size(WIDTH, EQUAL, 40);

    auto muteEl = row.isMuted
                      ? (text(" [MUTE] ") | bold | color(Color::RedLight))
                      : (text(" [ ON ] ") | color(Color::Green));

    auto volGaugeColor = row.isMuted ? Color::GrayDark : Color::CyanLight;
    auto volSection    = hbox({
        text("Vol ") | color(Color::GrayLight),
        gauge(volFloat) | color(volGaugeColor) | size(WIDTH, EQUAL, 16),
        text(fmt::format(" {:3}% (0x{:04X}) ", volPct, row.volume)) | color(Color::GrayLight),
    });

    auto peakSection = hbox({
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

    if (selected)
    {
        return line | inverted | focus;
    }
    return line;
}

ftxui::Element
renderMixerPanel(
    const ClientSnapshot        &snap,
    const std::vector<MixerRow> &rows,
    size_t                       selectedIndex)
{
    using namespace ftxui;

    const std::string title = fmt::format(
        " Audio Mixer ({} devices, {} sessions) ",
        snap.devices.size(),
        snap.sessions.size());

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
        for (size_t i = 0u; i < rows.size(); ++i)
        {
            rowElements.push_back(renderMixerRow(rows[i], i == selectedIndex));
        }
        body = vbox(std::move(rowElements)) | yframe;
    }

    return window(text(title) | bold | color(Color::CyanLight), body) | flex;
}

ftxui::Element
renderProtocolLogPanel(const ClientSnapshot &snap, bool logFrozen)
{
    using namespace ftxui;

    const std::string title = fmt::format(
        " Live Serial Protocol Feed ({} events){} ",
        snap.recentEvents.size(),
        logFrozen ? " [PAUSED]" : "");

    Element body;
    if (snap.recentEvents.empty())
    {
        body = center(text("No protocol frames observed yet...") | color(Color::GrayDark));
    }
    else
    {
        Elements lines;
        lines.reserve(snap.recentEvents.size());
        for (size_t i = 0u; i < snap.recentEvents.size(); ++i)
        {
            const auto &ev      = snap.recentEvents[i];
            const bool  isLast  = (i + 1u == snap.recentEvents.size());
            auto        dirClr  = (ev.direction == "TX")
                                      ? Color::CyanLight
                                      : ((ev.direction == "RX") ? Color::GreenLight : Color::MagentaLight);
            auto        lineEl  = hbox({
                text(ev.timestamp + " ") | color(Color::GrayDark),
                text(fmt::format("{:<3} ", ev.direction)) | bold | color(dirClr),
                text(fmt::format("{:<18} ", ev.msgType)) | color(eventTypeColor(ev)),
                text(ev.detail) | color(Color::White),
            });

            if (isLast && !logFrozen)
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

ftxui::Element
renderFooter(const std::string &statusMessage, bool hasTcpTransport)
{
    using namespace ftxui;

    const std::string line1 =
        " ↑/↓(j/k): Select  ←/→(-/+): Vol ±5%  [/]: Vol ±1%  m/Space: Mute  q: Quit";
    const std::string line2 =
        hasTcpTransport
            ? " r: Resync  h: Re-handshake  p: Ping  t: Peak rate  c: Drop/Reconnect  l: Pause log"
            : " r: Resync  h: Re-handshake  p: Ping  t: Peak rate  l: Pause log";

    Elements rows;
    if (!statusMessage.empty())
    {
        rows.push_back(text(" > " + statusMessage) | color(Color::CyanLight));
    }
    rows.push_back(text(line1) | color(Color::GrayLight));
    rows.push_back(text(line2) | color(Color::GrayDark));
    return vbox(std::move(rows));
}

} // namespace

int
runInteractive(
    ClientModel                                        &model,
    std::shared_ptr<vso::server_transport::TcpClientTransport> tcpTransport)
{
    auto screen = ftxui::ScreenInteractive::Fullscreen();
    screen.ForceHandleCtrlC(false);

    std::atomic<bool> uiAlive{false};
    auto              notifyUi = [&screen, &uiAlive]() {
        if (uiAlive.load(std::memory_order_acquire))
        {
            screen.PostEvent(ftxui::Event::Custom);
        }
    };

    ClientCallbacks cbs;
    cbs.onStateChanged     = [notifyUi](ClientState) { notifyUi(); };
    cbs.onModelUpdated     = [notifyUi]() { notifyUi(); };
    cbs.onSnapshotComplete = [notifyUi](uint32_t, size_t, size_t) { notifyUi(); };
    cbs.onProtocolEvent    = [notifyUi](const ProtocolEvent &) { notifyUi(); };
    model.setCallbacks(std::move(cbs));

    bool                       modelStarted         = false;
    bool                       startFailed          = false;
    SelectionKey               selection;
    size_t                     selectedIndex        = 0u;
    bool                       manuallyDisconnected = false;
    bool                       logFrozen            = false;
    std::vector<ProtocolEvent> frozenEvents;
    std::string                statusMessage = "UI ready — arrow keys adjust volume, 'h' simulates MCU reboot";

    auto requestExit = [&]() {
        uiAlive.store(false, std::memory_order_release);
        model.setCallbacks({});
        screen.Exit();
    };

    static constexpr std::array<uint16_t, 5> kPeakPeriodsMs = {50u, 125u, 250u, 500u, 0u};

    auto adjustSelectedVolume = [&](int deltaPercent) {
        const ClientSnapshot snap = model.snapshot();
        const auto           rows = buildMixerRows(snap);
        if (rows.empty())
        {
            statusMessage = "No device or session selected";
            return;
        }
        const size_t    idx    = resolveSelection(rows, selection, selectedIndex);
        const MixerRow &target = rows[idx];
        const int       curPct = static_cast<int>(toPercent(target.volume));
        const int       newPct = std::clamp(curPct + deltaPercent, 0, 100);
        const float     newVol = static_cast<float>(newPct) / 100.0f;

        bool sent = false;
        if (target.isDevice)
        {
            sent = model.setDeviceVolume(target.handle, newVol);
        }
        else
        {
            sent = model.setSessionVolume(target.handle, newVol);
        }

        statusMessage = fmt::format(
            "{} {} #{} '{}' volume -> {}%",
            sent ? "Sent" : "Failed to send",
            target.isDevice ? "DEV" : "SES",
            target.handle,
            truncateLabel(target.name, 20u),
            newPct);
    };

    auto toggleSelectedMute = [&]() {
        const ClientSnapshot snap = model.snapshot();
        const auto           rows = buildMixerRows(snap);
        if (rows.empty())
        {
            statusMessage = "No device or session selected";
            return;
        }
        const size_t    idx     = resolveSelection(rows, selection, selectedIndex);
        const MixerRow &target  = rows[idx];
        const bool      newMute = !target.isMuted;

        bool sent = false;
        if (target.isDevice)
        {
            sent = model.setDeviceMute(target.handle, newMute);
        }
        else
        {
            sent = model.setSessionMute(target.handle, newMute);
        }

        statusMessage = fmt::format(
            "{} {} #{} '{}' mute -> {}",
            sent ? "Sent" : "Failed to send",
            target.isDevice ? "DEV" : "SES",
            target.handle,
            truncateLabel(target.name, 20u),
            newMute ? "MUTED" : "UNMUTED");
    };

    auto moveSelection = [&](int delta) {
        const ClientSnapshot snap = model.snapshot();
        const auto           rows = buildMixerRows(snap);
        if (rows.empty())
        {
            return;
        }
        const size_t current = resolveSelection(rows, selection, selectedIndex);
        const int    next    = std::clamp(
            static_cast<int>(current) + delta,
            0,
            static_cast<int>(rows.size()) - 1);
        selectedIndex      = static_cast<size_t>(next);
        selection.valid    = true;
        selection.isDevice = rows[selectedIndex].isDevice;
        selection.handle   = rows[selectedIndex].handle;
    };

    auto root = ftxui::Renderer([&] {
        if (!modelStarted)
        {
            modelStarted = true;
            uiAlive.store(true, std::memory_order_release);
            if (!model.start())
            {
                startFailed = true;
                requestExit();
            }
        }

        ClientSnapshot snap = model.snapshot();
        if (logFrozen)
        {
            snap.recentEvents = frozenEvents;
        }
        const auto rows = buildMixerRows(snap);
        selectedIndex   = resolveSelection(rows, selection, selectedIndex);

        return ftxui::vbox({
            renderHeader(snap, manuallyDisconnected),
            renderMixerPanel(snap, rows, selectedIndex),
            renderProtocolLogPanel(snap, logFrozen),
            renderFooter(statusMessage, tcpTransport != nullptr),
        });
    });

    auto app = ftxui::CatchEvent(root, [&](ftxui::Event event) {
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

        if ((event == ftxui::Event::ArrowUp) || (event == ftxui::Event::Character('k')))
        {
            moveSelection(-1);
            return true;
        }

        if ((event == ftxui::Event::ArrowDown) || (event == ftxui::Event::Character('j')))
        {
            moveSelection(+1);
            return true;
        }

        if ((event == ftxui::Event::ArrowLeft) || (event == ftxui::Event::Character('-')))
        {
            adjustSelectedVolume(-5);
            return true;
        }

        if ((event == ftxui::Event::ArrowRight) || (event == ftxui::Event::Character('+')) ||
            (event == ftxui::Event::Character('=')))
        {
            adjustSelectedVolume(+5);
            return true;
        }

        if (event == ftxui::Event::Character('['))
        {
            adjustSelectedVolume(-1);
            return true;
        }

        if (event == ftxui::Event::Character(']'))
        {
            adjustSelectedVolume(+1);
            return true;
        }

        if ((event == ftxui::Event::Character('m')) ||
            (event == ftxui::Event::Character('M')) ||
            (event == ftxui::Event::Character(' ')))
        {
            toggleSelectedMute();
            return true;
        }

        if ((event == ftxui::Event::Character('r')) || (event == ftxui::Event::Character('R')))
        {
            const bool ok = model.requestSnapshot();
            statusMessage = ok ? "Requested full snapshot (REQUEST_SNAPSHOT)" : "Cannot request snapshot (not connected)";
            return true;
        }

        if ((event == ftxui::Event::Character('h')) || (event == ftxui::Event::Character('H')))
        {
            const bool ok = model.rehandshake();
            statusMessage = ok ? "Sent HELLO (simulated client reboot / resync)" : "Failed to send HELLO";
            return true;
        }

        if ((event == ftxui::Event::Character('p')) || (event == ftxui::Event::Character('P')))
        {
            const bool ok = model.sendPing();
            statusMessage = ok ? "Sent heartbeat PING" : "Failed to send PING";
            return true;
        }

        if ((event == ftxui::Event::Character('t')) || (event == ftxui::Event::Character('T')))
        {
            const ClientSnapshot snap      = model.snapshot();
            const uint16_t       curPeriod = snap.stats.activePeakPeriodMs;
            uint16_t             nextPeriod = kPeakPeriodsMs[0];
            for (size_t i = 0u; i < kPeakPeriodsMs.size(); ++i)
            {
                if (kPeakPeriodsMs[i] == curPeriod)
                {
                    nextPeriod = kPeakPeriodsMs[(i + 1u) % kPeakPeriodsMs.size()];
                    break;
                }
            }
            const bool ok = model.setPeakPeriod(nextPeriod);
            statusMessage = ok
                                ? fmt::format("Sent SET_PEAK_PERIOD -> {}ms{}", nextPeriod, (nextPeriod == 0u) ? " (disabled)" : "")
                                : "Failed to send SET_PEAK_PERIOD";
            return true;
        }

        if ((event == ftxui::Event::Character('l')) || (event == ftxui::Event::Character('L')))
        {
            logFrozen = !logFrozen;
            if (logFrozen)
            {
                frozenEvents  = model.snapshot().recentEvents;
                statusMessage = "Protocol log paused (press 'l' to resume live tail)";
            }
            else
            {
                frozenEvents.clear();
                statusMessage = "Protocol log resumed";
            }
            return true;
        }

        if ((event == ftxui::Event::Character('c')) || (event == ftxui::Event::Character('C')))
        {
            if (!tcpTransport)
            {
                statusMessage = "Drop/Reconnect is only available in --tcp mode";
                return true;
            }
            if (!manuallyDisconnected)
            {
                tcpTransport->disconnect();
                manuallyDisconnected = true;
                statusMessage        = "Manually dropped TCP connection (press 'c' to reconnect)";
            }
            else
            {
                tcpTransport->reconnect();
                manuallyDisconnected = false;
                statusMessage        = "Reconnecting TCP transport...";
            }
            return true;
        }

        return false;
    });

    screen.Loop(app);

    uiAlive.store(false, std::memory_order_release);
    model.setCallbacks({});
    model.stop();
    return startFailed ? EXIT_FAILURE : EXIT_SUCCESS;
}

} // namespace vso::server_test_client
