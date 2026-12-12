/**
 * @file ServerWireGoldenTest.cpp
 * @brief Golden test pinning the exact wire stream `vmxdeck::server::VmxBridge` +
 *        `vmxdeck::server::ServerSession` send for a scripted mixer scenario.
 *
 * The server refactor (shared mixer host, one bridge per client) must not
 * change a single byte the server sends. This test drives a scripted
 * `FakeVolumeMixer` scenario through a real session and compares every frame
 * the client receives against a recorded transcript.
 *
 * Each step's frames are compared as a sorted set, with the header sequence
 * number zeroed, because a command's ACK and the update it causes are sent
 * from different threads and may arrive in either order. Peak batches are
 * compared as their sorted entries, since sampling may split one step's peaks
 * across several batches.
 */

/* ==== Application Includes ================================================ */
#include "FakeVmx.h"
#include "MockWireClient.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/mixer_host/MixerHost.h>
#include <vmxdeck/server/ServerSession.h>
#include <vmxdeck/server/VmxBridge.h>
#include <vmxdeck/server_transport/InMemoryTransport.h>
#include <vmxdeck/wire_protocol/codec.h>
#include <vmxdeck/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using vmxdeck::server::ServerSession;
using vmxdeck::server::ServerSessionConfig;
using vmxdeck::server::VmxBridge;
using vmxdeck::server_transport::InMemoryTransport;
using vmxdeck::testing::FakeAudioDevice;
using vmxdeck::testing::FakeAudioSession;
using vmxdeck::testing::FakeVolumeMixer;
using vmxdeck::testing::MockWireClient;

/* ==== Internal Types ====================================================== */

/** @brief Handles the server assigned, looked up by name from a snapshot. */
struct Handles
{
    uint16_t speakers   = VMXDECK_INVALID_HANDLE;
    uint16_t headphones = VMXDECK_INVALID_HANDLE;
    uint16_t music      = VMXDECK_INVALID_HANDLE;
    uint16_t restricted = VMXDECK_INVALID_HANDLE;
};

/* ==== Forward Declarations ================================================ */

std::string              frameLine(vmxDeckMessage_t msg);
std::vector<std::string> transcriptLines(
    const std::string                   &step,
    const std::vector<vmxDeckMessage_t> &msgs
);
Handles handlesFrom(const std::vector<vmxDeckMessage_t> &msgs);
size_t  peakEntryCount(const std::vector<vmxDeckMessage_t> &msgs);
vmxDeckMessage_t
setVolumeCmd(uint8_t type, uint16_t handle, vmxDeckUq115_t volume);
vmxDeckMessage_t setMuteCmd(uint8_t type, uint16_t handle, bool bMuted);

/* ==== Static Function Implementations ===================================== */

/**
 * @brief Hex of one message's encoded frame, with its sequence number zeroed.
 */
std::string
frameLine
(
    vmxDeckMessage_t msg
)
{
    msg.header.seq = 0U;
    std::array<uint8_t, VMXDECK_MAX_ENCODED_FRAME_SIZE> frame{};
    size_t                                              frameLen = 0U;
    EXPECT_EQ(
        vmxDeckEncodeMessage(&msg, frame.data(), frame.size(), &frameLen),
        VMXDECK_STATUS_OK
    );
    std::string out;
    out.reserve(frameLen * 2U);
    for (size_t i = 0U; i < frameLen; ++i)
    {
        std::array<char, 3> hex{};
        (void)std::snprintf(hex.data(), hex.size(), "%02x", frame.at(i));
        out += hex.data();
    }
    return out;
}

/**
 * @brief One step's transcript: sorted frames, then sorted peak entries.
 */
std::vector<std::string>
transcriptLines
(
    const std::string                   &step,
    const std::vector<vmxDeckMessage_t> &msgs
)
{
    std::vector<std::string> frames;
    std::vector<std::string> peaks;
    for (const auto &msg : msgs)
    {
        if (msg.header.msgType != VMXDECK_MSG_PEAK_BATCH)
        {
            frames.push_back(step + " " + frameLine(msg));
            continue;
        }
        for (uint8_t i = 0U; i < msg.body.peakBatch.count; ++i)
        {
            const std::span<const vmxDeckPeakEntry_t> entries(
                msg.body.peakBatch.entries
            );
            const auto &entry = entries[i];
            peaks.push_back(
                step + " peak kind=" + std::to_string(entry.kind) +
                " handle=" + std::to_string(entry.handle) +
                " level=" + std::to_string(entry.peak)
            );
        }
    }
    std::ranges::sort(frames);
    std::ranges::sort(peaks);
    frames.insert(frames.end(), peaks.begin(), peaks.end());
    return frames;
}

Handles
handlesFrom
(
    const std::vector<vmxDeckMessage_t> &msgs
)
{
    Handles handles;
    for (const auto &msg : msgs)
    {
        if (msg.header.msgType == VMXDECK_MSG_DEVICE_ADDED)
        {
            const std::string name(msg.body.deviceAdded.name);
            if (name == "Speakers")
            {
                handles.speakers = msg.body.deviceAdded.deviceHandle;
            }
            else if (name == "Headphones")
            {
                handles.headphones = msg.body.deviceAdded.deviceHandle;
            }
        }
        else if (msg.header.msgType == VMXDECK_MSG_SESSION_ADDED)
        {
            const std::string name(msg.body.sessionAdded.name);
            if (name == "Music")
            {
                handles.music = msg.body.sessionAdded.sessionHandle;
            }
            else if (name == "Restricted")
            {
                handles.restricted = msg.body.sessionAdded.sessionHandle;
            }
        }
    }
    return handles;
}

size_t
peakEntryCount
(
    const std::vector<vmxDeckMessage_t> &msgs
)
{
    size_t count = 0U;
    for (const auto &msg : msgs)
    {
        if (msg.header.msgType == VMXDECK_MSG_PEAK_BATCH)
        {
            count += msg.body.peakBatch.count;
        }
    }
    return count;
}

vmxDeckMessage_t
setVolumeCmd
(
    uint8_t        type,
    uint16_t       handle,
    vmxDeckUq115_t volume
)
{
    vmxDeckMessage_t cmd{};
    cmd.header.msgType        = type;
    cmd.body.setVolume.handle = handle;
    cmd.body.setVolume.volume = volume;
    return cmd;
}

vmxDeckMessage_t
setMuteCmd
(
    uint8_t  type,
    uint16_t handle,
    bool     bMuted
)
{
    vmxDeckMessage_t cmd{};
    cmd.header.msgType        = type;
    cmd.body.setMute.handle   = handle;
    cmd.body.setMute.bIsMuted = bMuted ? 1U : 0U;
    return cmd;
}

/**
 * @brief Transcript recorded from the server before the multi-client
 *        refactor. Regenerate only for an intended wire change: the failure
 *        message prints the new transcript.
 */
// clang-format off
constexpr auto kGoldenTranscript = std::to_array<std::string_view>({
    "hello 03010201020c040b01280201010101010101037b7000",
    "hello 030106010208020101010202020303c3e800",
    "hello 0301070102040201010103c24f00",
    "hello 030110010210020103010102400c08537065616b6572732f4a00",
    "hello 03011001021202040201011080010a4865616470686f6e6573bee200",
    "hello 030120010214020202010392100103010201024009054d7573696375bb00",
    "hello 0301200102150205020403d20701030102010c2001064368726f6d6545b300",
    "hello 0301200102190203020103b315010201010102800e0a52657374726963746564843100",
    "device-volume 0301120102050201020804206f1800",
    "device-name 03011201020b02040c0107486561647365748c3400",
    "session-mute 03012201020402020510017c1700",
    "session-name 030122010210020211010c4d7573696320506c61796572d52700",
    "session-state 0301220102040205050202231300",
    "cmd-readonly-volume 03010901020306023204990900",
    "cmd-session-volume 03010801020303033203fe3900",
    "cmd-session-volume 030122010205020202080460e21300",
    "cmd-device-mute 030108010203030431033de900",
    "cmd-device-mute 0301120102040204021003c6d400",
    "cmd-session-mute 030108010203030533036fb800",
    "cmd-session-mute 03012201020402020210035d0700",
    "cmd-unknown-handle 03010901020306063003dcc300",
    "cmd-backend-failure 030109010203060730052a9400",
    "session-added 030120010213020602010309030103010203cd4c080447616d6535dc00",
    "session-removed 030121010202020303411800",
    "device-added 03011001020c02070201033373080448444d49580900",
    "device-added 03012001021402080207037803010301020102800905566964656f33a600",
    "device-removed 030111010202020703088d00",
    "device-removed 030121010202020803bbc400",
    "ping 0301040102040704030201d0f100",
    "set-peak-period 03010801020303093403995400",
    "peaks peak kind=0 handle=1 level=16384",
    "peaks peak kind=1 handle=2 level=8192",
    "request-snapshot 030106010208020201010202020303b62000",
    "request-snapshot 03010701020402020101031ed400",
    "request-snapshot 03011001020f020402010102800b07486561647365745db800",
    "request-snapshot 030110010210020103010102200c08537065616b65727380a400",
    "request-snapshot 030120010213020602010309030103010203cd4c080447616d6535dc00",
    "request-snapshot 0301200102150205020403d20701030202010c2001064368726f6d65e07c00",
    "request-snapshot 03012001021b0202020103921001030102010260100c4d7573696320506c61796572ac2600",
    "second-hello 03010201020c040b01640202010101010101036a2d00",
    "second-hello 030106010208020301010202020303656700",
    "second-hello 0301070102040203010103aaa200",
    "second-hello 03011001020f020402010102800b07486561647365745db800",
    "second-hello 030110010210020103010102200c08537065616b65727380a400",
    "second-hello 030120010213020602010309030103010203cd4c080447616d6535dc00",
    "second-hello 0301200102150205020403d20701030202010c2001064368726f6d65e07c00",
    "second-hello 03012001021b0202020103921001030102010260100c4d7573696320506c61796572ac2600",
});
// clang-format on

} // namespace

/* ==== Tests =============================================================== */

TEST(
    ServerWireGoldenTest,
    ScriptedScenarioMatchesRecordedWireStream
)
{
    using Capability = vmx::AudioSession::ControlCapability;

    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    const auto pSpeakers =
        std::make_shared<FakeAudioDevice>("Speakers", true, 0.5F, false);
    const auto pHeadphones =
        std::make_shared<FakeAudioDevice>("Headphones", false, 1.0F, true);
    const auto pMusic = std::make_shared<FakeAudioSession>(
        "Music", 4242U, 0.5F, false, Capability::Full
    );
    const auto pRestricted = std::make_shared<FakeAudioSession>(
        "Restricted", 5555U, 1.0F, false, Capability::Unsupported
    );
    const auto pChrome =
        std::make_shared<FakeAudioSession>("Chrome", 2002U, 0.25F, true);
    pSpeakers->addFakeSession("s1", pMusic);
    pSpeakers->addFakeSession("s2", pRestricted);
    pHeadphones->addFakeSession("s3", pChrome);
    pMixer->addFakeDevice("d1", pSpeakers);
    pMixer->addFakeDevice("d2", pHeadphones);

    auto [pServerTransport, pClientTransport] = InMemoryTransport::createPair();
    ServerSessionConfig cfg;
    cfg.defaultPeakPeriod = 40ms;
    cfg.heartbeatTimeout  = 0ms;
    ServerSession session(
        pServerTransport,
        std::make_shared<VmxBridge>(
            std::make_shared<vmxdeck::mixer_host::MixerHost>(pMixer)
        ),
        cfg
    );
    MockWireClient client(pClientTransport);
    ASSERT_TRUE(session.start());
    ASSERT_TRUE(client.start());

    std::vector<std::string>      transcript;
    std::vector<vmxDeckMessage_t> lastStep;
    // One step: act, wait until `done` holds, let stragglers arrive, record.
    const auto step = [&](const std::string &name, auto &&done, auto &&act)
    {
        act();
        EXPECT_TRUE(client.waitUntil(done)) << "step " << name << " timed out";
        std::this_thread::sleep_for(50ms);
        lastStep         = client.takeMessages();
        const auto lines = transcriptLines(name, lastStep);
        transcript.insert(transcript.end(), lines.begin(), lines.end());
    };
    const auto has = [](uint8_t type)
    {
        return [type](const std::vector<vmxDeckMessage_t> &msgs)
        {
            return std::ranges::any_of(
                msgs, [type](const vmxDeckMessage_t &msg)
                { return msg.header.msgType == type; }
            );
        };
    };
    const auto hasBoth = [&has](uint8_t first, uint8_t second)
    {
        return
            [hasFirst  = has(first),
             hasSecond = has(second)](const std::vector<vmxDeckMessage_t> &msgs)
        {
            return hasFirst(msgs) && hasSecond(msgs);
        };
    };

    step(
        "hello", has(VMXDECK_MSG_SNAPSHOT_END),
        [&] { (void)client.sendHello(); }
    );
    const Handles h = handlesFrom(lastStep);
    ASSERT_NE(h.music, VMXDECK_INVALID_HANDLE);
    ASSERT_NE(h.restricted, VMXDECK_INVALID_HANDLE);
    ASSERT_NE(h.headphones, VMXDECK_INVALID_HANDLE);

    // Mixer-side changes.
    step(
        "device-volume", has(VMXDECK_MSG_DEVICE_UPDATED),
        [&] { pSpeakers->emitVolume(0.25F); }
    );
    step(
        "device-name", has(VMXDECK_MSG_DEVICE_UPDATED),
        [&] { pHeadphones->emitName("Headset"); }
    );
    step(
        "session-mute", has(VMXDECK_MSG_SESSION_UPDATED),
        [&] { pMusic->emitMute(true); }
    );
    step(
        "session-name", has(VMXDECK_MSG_SESSION_UPDATED),
        [&] { pMusic->emitName("Music Player"); }
    );
    step(
        "session-state", has(VMXDECK_MSG_SESSION_UPDATED),
        [&] { pChrome->emitState(vmx::AudioSession::State::Inactive); }
    );

    // Client commands.
    step(
        "cmd-readonly-volume", has(VMXDECK_MSG_NACK),
        [&]
        {
            (void)client.send(setVolumeCmd(
                VMXDECK_MSG_SET_SESSION_VOLUME, h.restricted, 0x4000U
            ));
        }
    );
    step(
        "cmd-session-volume",
        hasBoth(VMXDECK_MSG_ACK, VMXDECK_MSG_SESSION_UPDATED),
        [&]
        {
            (void)client.send(
                setVolumeCmd(VMXDECK_MSG_SET_SESSION_VOLUME, h.music, 0x6000U)
            );
        }
    );
    step(
        "cmd-device-mute", hasBoth(VMXDECK_MSG_ACK, VMXDECK_MSG_DEVICE_UPDATED),
        [&]
        {
            (void)client.send(
                setMuteCmd(VMXDECK_MSG_SET_DEVICE_MUTE, h.headphones, false)
            );
        }
    );
    step(
        "cmd-session-mute",
        hasBoth(VMXDECK_MSG_ACK, VMXDECK_MSG_SESSION_UPDATED),
        [&]
        {
            (void)client.send(
                setMuteCmd(VMXDECK_MSG_SET_SESSION_MUTE, h.music, false)
            );
        }
    );
    step(
        "cmd-unknown-handle", has(VMXDECK_MSG_NACK),
        [&]
        {
            (void)client.send(
                setVolumeCmd(VMXDECK_MSG_SET_DEVICE_VOLUME, 0x7777U, 0x2000U)
            );
        }
    );
    pSpeakers->setFailBackend(true);
    step(
        "cmd-backend-failure", has(VMXDECK_MSG_NACK),
        [&]
        {
            (void)client.send(
                setVolumeCmd(VMXDECK_MSG_SET_DEVICE_VOLUME, h.speakers, 0x2000U)
            );
        }
    );
    pSpeakers->setFailBackend(false);

    // Topology changes.
    step(
        "session-added", has(VMXDECK_MSG_SESSION_ADDED),
        [&]
        {
            pSpeakers->addFakeSession(
                "s4",
                std::make_shared<FakeAudioSession>("Game", 777U, 0.6F, false)
            );
        }
    );
    step(
        "session-removed", has(VMXDECK_MSG_SESSION_REMOVED),
        [&] { pSpeakers->removeFakeSession("s2"); }
    );
    step(
        "device-added",
        hasBoth(VMXDECK_MSG_DEVICE_ADDED, VMXDECK_MSG_SESSION_ADDED),
        [&]
        {
            const auto pHdmi =
                std::make_shared<FakeAudioDevice>("HDMI", false, 0.9F, false);
            pHdmi->addFakeSession(
                "s5",
                std::make_shared<FakeAudioSession>("Video", 888U, 1.0F, false)
            );
            pMixer->addFakeDevice("d3", pHdmi);
        }
    );
    step(
        "device-removed", has(VMXDECK_MSG_DEVICE_REMOVED),
        [&] { pMixer->removeFakeDevice("d3"); }
    );

    // Link-level messages and peaks.
    step(
        "ping", has(VMXDECK_MSG_PONG),
        [&]
        {
            vmxDeckMessage_t ping{};
            ping.header.msgType            = VMXDECK_MSG_PING;
            ping.body.pingPong.timestampMs = 0x01020304U;
            (void)client.send(ping);
        }
    );
    step(
        "set-peak-period", has(VMXDECK_MSG_ACK),
        [&]
        {
            vmxDeckMessage_t cmd{};
            cmd.header.msgType              = VMXDECK_MSG_SET_PEAK_PERIOD;
            cmd.body.setPeakPeriod.periodMs = 20U;
            (void)client.send(cmd);
        }
    );
    step(
        "peaks", [](const std::vector<vmxDeckMessage_t> &msgs)
        { return peakEntryCount(msgs) >= 2U; },
        [&]
        {
            pSpeakers->emitPeak(0.5F);
            pMusic->emitPeak(0.25F);
        }
    );
    step(
        "request-snapshot", has(VMXDECK_MSG_SNAPSHOT_END),
        [&]
        {
            vmxDeckMessage_t req{};
            req.header.msgType = VMXDECK_MSG_REQUEST_SNAPSHOT;
            (void)client.send(req);
        }
    );
    step(
        "second-hello", has(VMXDECK_MSG_SNAPSHOT_END),
        [&] { (void)client.sendHello(100U); }
    );

    session.stop();
    client.stop();

    if (!std::ranges::equal(transcript, kGoldenTranscript))
    {
        std::string actual;
        for (const auto &line : transcript)
        {
            actual += "    \"" + line + "\",\n";
        }
        ADD_FAILURE() << "Wire stream differs from the recorded transcript ("
                      << transcript.size() << " lines vs "
                      << kGoldenTranscript.size() << "). Actual:\n"
                      << actual;
    }
}
