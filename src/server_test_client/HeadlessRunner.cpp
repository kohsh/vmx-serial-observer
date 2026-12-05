/**
 * @file HeadlessRunner.cpp
 * @brief Implementation of `vso::server_test_client::runHeadless()` for scripted and CI testing.
 */
#include "HeadlessRunner.h"

#include <fmt/core.h>

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>

namespace vso::server_test_client
{

int
runHeadless(
    ClientModel                                        &model,
    std::shared_ptr<vso::server_transport::TcpClientTransport> tcpTransport)
{
    std::mutex outMutex;

    model.setCallbacks(ClientCallbacks{
        .onStateChanged = [&outMutex](ClientState st)
        {
            std::lock_guard<std::mutex> lock(outMutex);
            fmt::print("EVENT STATE {}\n", clientStateToString(st));
            std::fflush(stdout);
        },
        .onModelUpdated = nullptr,
        .onSnapshotComplete = [&outMutex](uint32_t epoch, size_t devs, size_t sess)
        {
            std::lock_guard<std::mutex> lock(outMutex);
            fmt::print("EVENT SNAPSHOT_COMPLETE epoch={} devices={} sessions={}\n", epoch, devs, sess);
            std::fflush(stdout);
        },
        .onProtocolEvent = [&outMutex](const ProtocolEvent &evt)
        {
            std::lock_guard<std::mutex> lock(outMutex);
            fmt::print("EVENT PROTOCOL {} {} {}\n", evt.direction, evt.msgType, evt.detail);
            std::fflush(stdout);
        }});

    if (!model.start())
    {
        fmt::print(stderr, "Failed to start server_test_client transport\n");
        return EXIT_FAILURE;
    }

    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream iss(line);
        std::string cmd;
        if (!(iss >> cmd))
        {
            continue;
        }

        if ((cmd == "quit") || (cmd == "exit"))
        {
            break;
        }
        else if (cmd == "list")
        {
            const auto snap = model.snapshot();
            std::lock_guard<std::mutex> lock(outMutex);
            fmt::print("LIST_BEGIN devices={} sessions={}\n", snap.devices.size(), snap.sessions.size());
            for (const auto &d : snap.devices)
            {
                fmt::print(
                    "DEVICE handle={} name=\"{}\" state={} default={} vol={:.4f} muted={} peak={:.4f}\n",
                    d.handle,
                    d.name,
                    deviceStateToString(d.state),
                    d.isDefault ? 1 : 0,
                    vso_uq1_15_to_float(d.volume),
                    d.isMuted ? 1 : 0,
                    vso_uq1_15_to_float(d.peak));
            }
            for (const auto &s : snap.sessions)
            {
                fmt::print(
                    "SESSION handle={} dev={} pid={} name=\"{}\" state={} cap={} vol={:.4f} muted={} peak={:.4f}\n",
                    s.handle,
                    s.deviceHandle,
                    s.processId,
                    s.name,
                    sessionStateToString(s.state),
                    controlCapabilityToString(s.controlCapability),
                    vso_uq1_15_to_float(s.volume),
                    s.isMuted ? 1 : 0,
                    vso_uq1_15_to_float(s.peak));
            }
            fmt::print("LIST_END\n");
            std::fflush(stdout);
        }
        else if (cmd == "stats")
        {
            const auto snap = model.snapshot();
            std::lock_guard<std::mutex> lock(outMutex);
            fmt::print(
                "STATS state={} epoch={} tx={} rx={} peaks={} acks={} nacks={} crc_err={} cobs_err={} rtt_ms={}\n",
                clientStateToString(snap.state),
                snap.stats.sessionEpoch,
                snap.stats.framesTx,
                snap.stats.framesRx,
                snap.stats.peakBatchesRx,
                snap.stats.acksReceived,
                snap.stats.nacksReceived,
                snap.stats.crcErrors,
                snap.stats.cobsErrors,
                snap.stats.lastRttMs);
            std::fflush(stdout);
        }
        else if (cmd == "set-dev-vol")
        {
            uint16_t handle = 0u;
            float    vol    = 0.0f;
            if (iss >> handle >> vol)
            {
                (void)model.setDeviceVolume(handle, vol);
            }
        }
        else if (cmd == "set-dev-mute")
        {
            uint16_t handle = 0u;
            int      muted  = 0;
            if (iss >> handle >> muted)
            {
                (void)model.setDeviceMute(handle, muted != 0);
            }
        }
        else if (cmd == "set-sess-vol")
        {
            uint16_t handle = 0u;
            float    vol    = 0.0f;
            if (iss >> handle >> vol)
            {
                (void)model.setSessionVolume(handle, vol);
            }
        }
        else if (cmd == "set-sess-mute")
        {
            uint16_t handle = 0u;
            int      muted  = 0;
            if (iss >> handle >> muted)
            {
                (void)model.setSessionMute(handle, muted != 0);
            }
        }
        else if (cmd == "set-peak")
        {
            uint16_t ms = 0u;
            if (iss >> ms)
            {
                (void)model.setPeakPeriod(ms);
            }
        }
        else if (cmd == "resync")
        {
            (void)model.requestSnapshot();
        }
        else if (cmd == "rehello")
        {
            (void)model.rehandshake();
        }
        else if (cmd == "ping")
        {
            (void)model.sendPing();
        }
        else if (cmd == "disconnect" && tcpTransport)
        {
            tcpTransport->disconnect();
        }
        else if (cmd == "reconnect" && tcpTransport)
        {
            tcpTransport->reconnect();
        }
        else
        {
            std::lock_guard<std::mutex> lock(outMutex);
            fmt::print("ERR unknown command: {}\n", cmd);
            std::fflush(stdout);
        }
    }

    model.stop();
    return EXIT_SUCCESS;
}

} // namespace vso::server_test_client
