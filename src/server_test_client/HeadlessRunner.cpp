/**
 * @file HeadlessRunner.cpp
 * @brief Implementation of `vso::server_test_client::runHeadless()` for
 *        scripted and CI testing.
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include "HeadlessRunner.h"

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <fmt/core.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>

namespace vso::server_test_client
{

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

namespace
{

void printList(const ClientModel &model, std::mutex &outMutex);
void printStats(const ClientModel &model, std::mutex &outMutex);
bool processHeadlessCommand(
    const std::string &cmd, std::istringstream &iss, ClientModel &model,
    const std::shared_ptr<vso::server_transport::TcpClientTransport>
               &pTcpTransport,
    std::mutex &outMutex);

} // namespace

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

int runHeadless(ClientModel &model,
                const std::shared_ptr<vso::server_transport::TcpClientTransport>
                    &pTcpTransport)
{
    std::mutex outMutex;

    model.setCallbacks(ClientCallbacks{
        .onStateChanged =
            [&outMutex](ClientState st)
        {
            const std::scoped_lock lock(outMutex);
            fmt::print("EVENT STATE {}\n", clientStateToString(st));
            (void)std::fflush(stdout);
        },
        .onModelUpdated = nullptr,
        .onSnapshotComplete =
            [&outMutex](uint32_t epoch, size_t devs, size_t sess)
        {
            const std::scoped_lock lock(outMutex);
            fmt::print(
                "EVENT SNAPSHOT_COMPLETE epoch={} devices={} sessions={}\n",
                epoch, devs, sess);
            (void)std::fflush(stdout);
        },
        .onProtocolEvent =
            [&outMutex](const ProtocolEvent &evt)
        {
            const std::scoped_lock lock(outMutex);
            fmt::print("EVENT PROTOCOL {} {} {}\n", evt.direction, evt.msgType,
                       evt.detail);
            (void)std::fflush(stdout);
        },
    });

    if (!model.start())
    {
        fmt::print(stderr, "Failed to start server_test_client transport\n");
        return EXIT_FAILURE;
    }

    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream iss(line);
        std::string        cmd;
        if (!(iss >> cmd))
        {
            continue;
        }

        if (!processHeadlessCommand(cmd, iss, model, pTcpTransport, outMutex))
        {
            break;
        }
    }

    model.stop();
    return EXIT_SUCCESS;
}

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

namespace
{

void printList(const ClientModel &model, std::mutex &outMutex)
{
    const auto             snap = model.snapshot();
    const std::scoped_lock lock(outMutex);
    fmt::print("LIST_BEGIN devices={} sessions={}\n", snap.devices.size(),
               snap.sessions.size());
    for (const auto &d : snap.devices)
    {
        fmt::print("DEVICE handle={} name=\"{}\" state={} default={} "
                   "vol={:.4f} muted={} peak={:.4f}\n",
                   d.handle, d.name, deviceStateToString(d.state),
                   d.bIsDefault ? 1 : 0, vsoUq115ToFloat(d.volume),
                   d.bIsMuted ? 1 : 0, vsoUq115ToFloat(d.peak));
    }
    for (const auto &s : snap.sessions)
    {
        fmt::print("SESSION handle={} dev={} pid={} name=\"{}\" state={} "
                   "cap={} vol={:.4f} muted={} peak={:.4f}\n",
                   s.handle, s.deviceHandle, s.processId, s.name,
                   sessionStateToString(s.state),
                   controlCapabilityToString(s.controlCapability),
                   vsoUq115ToFloat(s.volume), s.bIsMuted ? 1 : 0,
                   vsoUq115ToFloat(s.peak));
    }
    fmt::print("LIST_END\n");
    (void)std::fflush(stdout);
}

void printStats(const ClientModel &model, std::mutex &outMutex)
{
    const auto             snap = model.snapshot();
    const std::scoped_lock lock(outMutex);
    fmt::print("STATS state={} epoch={} tx={} rx={} peaks={} acks={} "
               "nacks={} crc_err={} cobs_err={} rtt_ms={}\n",
               clientStateToString(snap.state), snap.stats.sessionEpoch,
               snap.stats.framesTx, snap.stats.framesRx,
               snap.stats.peakBatchesRx, snap.stats.acksReceived,
               snap.stats.nacksReceived, snap.stats.crcErrors,
               snap.stats.cobsErrors, snap.stats.lastRttMs);
    (void)std::fflush(stdout);
}

bool processHeadlessCommand(
    const std::string &cmd, std::istringstream &iss, ClientModel &model,
    const std::shared_ptr<vso::server_transport::TcpClientTransport>
               &pTcpTransport,
    std::mutex &outMutex)
{
    if ((cmd == "quit") || (cmd == "exit"))
    {
        return false;
    }
    if (cmd == "list")
    {
        printList(model, outMutex);
        return true;
    }
    if (cmd == "stats")
    {
        printStats(model, outMutex);
        return true;
    }
    if (cmd == "set-dev-vol")
    {
        uint16_t handle = 0U;
        float    vol    = 0.0F;
        if (iss >> handle >> vol)
        {
            (void)model.setDeviceVolume(handle, vol);
        }
        return true;
    }
    if (cmd == "set-dev-mute")
    {
        uint16_t handle = 0U;
        int      muted  = 0;
        if (iss >> handle >> muted)
        {
            (void)model.setDeviceMute(handle, muted != 0);
        }
        return true;
    }
    if (cmd == "set-sess-vol")
    {
        uint16_t handle = 0U;
        float    vol    = 0.0F;
        if (iss >> handle >> vol)
        {
            (void)model.setSessionVolume(handle, vol);
        }
        return true;
    }
    if (cmd == "set-sess-mute")
    {
        uint16_t handle = 0U;
        int      muted  = 0;
        if (iss >> handle >> muted)
        {
            (void)model.setSessionMute(handle, muted != 0);
        }
        return true;
    }
    if (cmd == "set-peak")
    {
        uint16_t ms = 0U;
        if (iss >> ms)
        {
            (void)model.setPeakPeriod(ms);
        }
        return true;
    }
    if (cmd == "resync")
    {
        (void)model.requestSnapshot();
        return true;
    }
    if (cmd == "rehello")
    {
        (void)model.rehandshake();
        return true;
    }
    if (cmd == "ping")
    {
        (void)model.sendPing();
        return true;
    }
    if ((cmd == "disconnect") && pTcpTransport)
    {
        pTcpTransport->disconnect();
        return true;
    }
    if ((cmd == "reconnect") && pTcpTransport)
    {
        pTcpTransport->reconnect();
        return true;
    }

    const std::scoped_lock lock(outMutex);
    fmt::print("ERR unknown command: {}\n", cmd);
    (void)std::fflush(stdout);
    return true;
}

} // namespace

} // namespace vso::server_test_client
