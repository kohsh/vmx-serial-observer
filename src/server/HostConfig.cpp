/**
 * @file HostConfig.cpp
 * @ingroup vso_server
 * @brief Maps `server`'s options onto the `vso::host_service::ClientHost` it
 *        runs.
 */

/* ==== Application Includes ================================================ */
#include "HostConfig.h"

/* ==== Library Includes ==================================================== */
#include <vso/web_assets/WebAssets.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <utility>

namespace vso::server
{

/* ==== Public Function Implementations ===================================== */

vso::host_service::ClientHostConfig
makeClientHostConfig
(
    const ServerOptions                     &opts,
    std::function<void(const std::string &)> logFn
)
{
    vso::host_service::ClientHostConfig cfg;
    cfg.serial.bEnabled    = opts.bServeSerial;
    cfg.serial.port        = opts.serialPort;
    cfg.serial.baudRate    = opts.baudRate;
    cfg.tcp.bEnabled       = opts.bServeTcp;
    cfg.tcp.bindHost       = opts.bindAddr;
    cfg.tcp.port           = opts.tcpPort;
    cfg.tcp.maxConnections = opts.maxClients;
    cfg.web.bEnabled       = opts.bServeWeb;
    cfg.web.bindHost       = opts.webBindAddr;
    cfg.web.port           = opts.webPort;
    cfg.web.maxConnections = opts.maxClients;
    cfg.web.assets         = vso::web_assets::findWebAsset;
    cfg.defaultPeakPeriod =
        std::chrono::milliseconds(opts.peakSamplingPeriodMs);
    cfg.heartbeatTimeout = std::chrono::milliseconds(opts.heartbeatTimeoutMs);
    cfg.logCallback      = std::move(logFn);
    return cfg;
}

} // namespace vso::server
