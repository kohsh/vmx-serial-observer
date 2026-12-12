/**
 * @file InteractiveView.cpp
 * @brief FTXUI rendering for the interactive `server_test_client`.
 */

/* ==== Application Includes ================================================ */
#include "InteractiveView.h"

/* ==== Library Includes ==================================================== */
#include <fmt/format.h>
#include <vmxdeck/wire_protocol/codec.h>
#include <vmxdeck/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace vmxdeck::server_test_client
{

/* ==== Forward Declarations ================================================ */

namespace
{

ftxui::Color   stateColor(ClientState state);
ftxui::Color   peakColor(float peak);
ftxui::Color   eventTypeColor(const ProtocolEvent &ev);
ftxui::Element renderMixerRow(const MixerRow &row, bool bSelected);

} // namespace

/* ==== Public Function Implementations ===================================== */

ftxui::Element
renderHeader
(
    const ClientSnapshot &snap,
    bool                  bManuallyDisconnected
)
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
        text(" VMX Deck ") | bold | color(Color::White),
        text(" "),
        badge,
    };

    if (bManuallyDisconnected)
    {
        topRow.push_back(text(" [PAUSED] ") | bold | color(Color::YellowLight));
    }

    topRow.push_back(
        text(
            fmt::format(
                "  endpoint={}  epoch={}  peak={}  rtt={}", endpointText,
                snap.stats.sessionEpoch, peakText, rttText
            )
        ) |
        color(Color::GrayLight)
    );

    const auto errStyle = [](uint32_t count)
    {
        return (count > 0U) ? (bold | color(Color::RedLight))
                            : color(Color::GrayDark);
    };

    const auto statsRow = hbox(
        {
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
        }
    );

    return vbox(
               {
                   hbox(std::move(topRow)),
                   statsRow,
               }
           ) |
           border;
}

ftxui::Element
renderMixerPanel
(
    const ClientSnapshot        &snap,
    const std::vector<MixerRow> &rows,
    size_t                       selectedIndex
)
{
    using namespace ftxui;

    const std::string title = fmt::format(
        " Audio Mixer ({} devices, {} sessions) ", snap.devices.size(),
        snap.sessions.size()
    );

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

ftxui::Element
renderProtocolLogPanel
(
    const ClientSnapshot &snap,
    bool                  bLogFrozen
)
{
    using namespace ftxui;

    const std::string title = fmt::format(
        " Live Serial Protocol Feed ({} events){} ", snap.recentEvents.size(),
        bLogFrozen ? " [PAUSED]" : ""
    );

    Element body;
    if (snap.recentEvents.empty())
    {
        body = center(
            text("No protocol frames observed yet...") | color(Color::GrayDark)
        );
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
            const auto lineEl = hbox(
                {
                    text(ev.timestamp + " ") | color(Color::GrayDark),
                    text(fmt::format("{:<3} ", ev.direction)) | bold |
                        color(dirClr),
                    text(fmt::format("{:<18} ", ev.msgType)) |
                        color(eventTypeColor(ev)),
                    text(ev.detail) | color(Color::White),
                }
            );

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

ftxui::Element
renderFooter
(
    const std::string &statusMessage,
    bool               bHasTcpTransport
)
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

/* ==== Static Function Implementations ===================================== */

namespace
{

ftxui::Color
stateColor
(
    ClientState state
)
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

ftxui::Color
peakColor
(
    float peak
)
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

ftxui::Color
eventTypeColor
(
    const ProtocolEvent &ev
)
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

ftxui::Element
renderMixerRow
(
    const MixerRow &row,
    bool            bSelected
)
{
    using namespace ftxui;

    const float        volFloat  = vmxDeckUq115ToFloat(row.volume);
    const float        peakFloat = vmxDeckUq115ToFloat(row.peak);
    const unsigned int volPct    = toPercent(row.volume);
    const unsigned int peakPct   = toPercent(row.peak);

    std::string label;
    if (row.bIsDevice)
    {
        label = fmt::format(
            "[DEV #{:<2}] {}{}", row.handle, truncateLabel(row.name, 24U),
            row.bIsDefault ? " *" : ""
        );
    }
    else
    {
        const std::string tag = row.bIsSystemSounds ? " [SYS]" : "";
        const std::string cap =
            (row.controlCapability == VMXDECK_CONTROL_UNSUPPORTED) ? " [RO]"
                                                                   : "";
        label = fmt::format(
            "  └─ [SES #{:<2}] {}{}{}", row.handle,
            truncateLabel(row.name, 20U), tag, cap
        );
    }

    const auto pointerEl =
        text(bSelected ? "▶ " : "  ") |
        (bSelected ? (bold | color(Color::CyanLight)) : color(Color::GrayDark));

    auto labelColor = row.bIsDevice ? Color::White : Color::GrayLight;
    if (!row.bIsDevice &&
        (row.controlCapability == VMXDECK_CONTROL_UNSUPPORTED))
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
    const auto volSection = hbox(
        {
            text("Vol ") | color(Color::GrayLight),
            gauge(volFloat) | color(volGaugeColor) | size(WIDTH, EQUAL, 16),
            text(fmt::format(" {:3}% (0x{:04X}) ", volPct, row.volume)) |
                color(Color::GrayLight),
        }
    );

    const auto peakSection = hbox(
        {
            text("Peak ") | color(Color::GrayLight),
            gauge(peakFloat) | color(peakColor(peakFloat)) |
                size(WIDTH, EQUAL, 12),
            text(fmt::format(" {:3}%", peakPct)) | color(Color::GrayLight),
        }
    );

    auto line = hbox(
        {
            pointerEl,
            labelEl,
            muteEl,
            volSection,
            peakSection,
            filler(),
        }
    );

    if (bSelected)
    {
        return line | inverted | focus;
    }
    return line;
}

} // namespace

} // namespace vmxdeck::server_test_client
