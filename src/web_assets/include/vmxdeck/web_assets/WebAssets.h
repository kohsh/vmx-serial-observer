/**
 * @file WebAssets.h
 * @brief The web mixer page, embedded in the host binary.
 *
 * @defgroup vmxdeck_web_assets Web Assets (C++20)
 * @brief `vmxdeck::web_assets`: the files of the web mixer page
 *        (`src/web_client/page/`) and the web client's WebAssembly module,
 *        compiled into the host so nothing is installed beside it.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/web_service/WebListener.h>

/* ==== Standard Library Includes =========================================== */
#include <optional>
#include <string_view>

namespace vmxdeck::web_assets
{

/**
 * @brief Finds the page file for a request path, for
 *        `vmxdeck::web_service::WebListenerConfig::assets`.
 * @return The file, or nothing for a path that is not part of the page.
 */
std::optional<vmxdeck::web_service::WebAsset>
findWebAsset(std::string_view path);

/**
 * @brief True if the web client's `.wasm` module was built into this host
 *        (the `web` preset was built before it); without it the page only
 *        explains how to add it.
 */
bool hasWebClientModule();

} // namespace vmxdeck::web_assets

/** @} */
