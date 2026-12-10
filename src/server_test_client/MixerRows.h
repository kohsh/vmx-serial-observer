/**
 * @file MixerRows.h
 * @ingroup vso_server_test_client
 * @brief Flattened device/session rows and selection tracking for the
 *        interactive `server_test_client` mixer panel.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vso/server_test_client/ClientModel.h>
#include <vso/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vso::server_test_client
{

/** @brief One device or session line in the interactive mixer panel. */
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

/** @brief Identity of the selected row, stable across snapshot rebuilds. */
struct SelectionKey
{
    bool     bValid    = false;
    bool     bIsDevice = true;
    uint16_t handle    = VSO_INVALID_HANDLE;
};

/** @brief `vsoUq115_t` volume or peak as a whole percentage, clamped 0..100. */
unsigned int toPercent(vsoUq115_t raw);

/** @brief @p text cut to @p maxChars, ending in `...` when truncated. */
std::string truncateLabel(const std::string &text, size_t maxChars);

/** @brief Each device followed by its sessions, in snapshot order. */
std::vector<MixerRow> buildMixerRows(const ClientSnapshot &snap);

/**
 * @brief Index of the row matching @p key, falling back to @p fallbackIndex
 *        (clamped) and updating @p key when the selected row disappeared.
 */
size_t resolveSelection(
    const std::vector<MixerRow> &rows,
    SelectionKey                &key,
    size_t                       fallbackIndex
);

} // namespace vso::server_test_client
