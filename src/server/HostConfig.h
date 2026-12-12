/**
 * @file HostConfig.h
 * @ingroup vmxdeck_server
 * @brief Maps `server`'s options onto the `vmxdeck::host_service::ClientHost` it
 *        runs.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "ServerOptions.h"

/* ==== Library Includes ==================================================== */
#include <vmxdeck/host_service/ClientHostTypes.h>

/* ==== Standard Library Includes =========================================== */
#include <functional>
#include <string>

namespace vmxdeck::server
{

/**
 * @brief The client host configuration for @p opts.
 *
 * - `--serial <path>` serves that port; `--serial auto` (or no source
 *   option) serves every VMX Deck device as it is plugged in.
 * - `--tcp <port>` serves TCP clients on `--bind`, up to `--max-clients`.
 *
 * @param opts  Parsed options.
 * @param logFn Sink for the host's log lines; empty for `--quiet`.
 */
vmxdeck::host_service::ClientHostConfig makeClientHostConfig(
    const ServerOptions                     &opts,
    std::function<void(const std::string &)> logFn
);

} // namespace vmxdeck::server
