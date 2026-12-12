/**
 * @file WebAssets.cpp
 * @ingroup vmxdeck_web_assets
 * @brief The web mixer page, embedded in the host binary.
 */

/* ==== Library Includes ==================================================== */
#include <vmxdeck/web_assets/WebAssets.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstddef>

namespace vmxdeck::web_assets
{

/* ==== Internal Types ====================================================== */

namespace
{

/** @brief One embedded file. */
struct EmbeddedFile
{
    const char          *pPath;        /**< URL path, e.g. `/index.html`. */
    const char          *pContentType; /**< MIME type. */
    const unsigned char *pData;        /**< Bytes (plus a trailing NUL). */
    size_t               size;         /**< Byte count. */
};

// kEmbeddedFiles, generated at build time.
#include "web_assets_data.inc"

constexpr std::string_view kWasmPath = "/vmxdeck_web_client.wasm";

} // namespace

/* ==== Public Function Implementations ===================================== */

std::optional<vmxdeck::web_service::WebAsset>
findWebAsset
(
    std::string_view path
)
{
    for (const EmbeddedFile &file : kEmbeddedFiles)
    {
        if (path == file.pPath)
        {
            return vmxdeck::web_service::WebAsset{
                .body = std::string_view(
                    reinterpret_cast<const char *>(file.pData), file.size
                ),
                .contentType = file.pContentType,
            };
        }
    }
    return std::nullopt;
}

bool
hasWebClientModule()
{
    return findWebAsset(kWasmPath).has_value();
}

} // namespace vmxdeck::web_assets
