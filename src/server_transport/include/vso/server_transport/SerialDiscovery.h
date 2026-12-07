/**
 * @file SerialDiscovery.h
 * @ingroup vso_server_transport
 * @brief Cross-platform USB CDC / serial port enumeration and VSO device
 * auto-detection.
 */
#pragma once

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vso::server_transport
{

/** @brief Default USB Vendor ID advertised by the STM32F411CE VSO USB-C CDC
 * firmware (STMicroelectronics). */
inline constexpr uint16_t kVsoUsbVendorId = 0x0483U;

/** @brief Default USB Product ID advertised by the STM32F411CE VSO USB-C CDC
 * firmware (STM32 VCP). */
inline constexpr uint16_t kVsoUsbProductId = 0x5740U;

/** @brief Metadata describing a single host serial / USB CDC port. */
struct SerialPortInfo
{
    std::string port;     /**< OS device path (`COM5`, `/dev/cu.usbmodem...`,
                                `/dev/ttyACM0`). */
    uint16_t    vid = 0U; /**< USB Vendor ID (`0` if unavailable or non-USB). */
    uint16_t pid = 0U; /**< USB Product ID (`0` if unavailable or non-USB). */
    std::string manufacturer; /**< USB Manufacturer string (e.g. `"VMX Serial
                                   Observer"`). */
    std::string product;      /**< USB Product or friendly name (e.g. `"VSO
                                   Audio Controller"`). */
    std::string serialNumber; /**< USB Serial Number string (e.g.
                                   `"VSO-3A1F..."`). */
};

/**
 * @brief Enumerates currently attached host serial / USB CDC ports.
 *
 * Uses native OS APIs with zero external dependencies:
 * - **Windows:** Win32 SetupAPI (`GUID_DEVINTERFACE_COMPORT` + PnP
 * hardware/serial IDs).
 * - **macOS:** IOKit (`IOSerialBSDClient` callout devices + parent USB device
 * descriptors).
 * - **Linux:** sysfs (`/sys/class/tty/` + parent USB attributes).
 *
 * @return List of discovered serial ports sorted by device path.
 */
std::vector<SerialPortInfo> enumerateSerialPorts();

/**
 * @brief Computes a deterministic VSO auto-detection priority score for a
 * serial port.
 *
 * Scoring tiers (higher is preferred; `0` means not a VSO candidate):
 * - `100`: Exact VSO USB-C CDC match (`0483:5740` + `"VSO"`
 * product/manufacturer/serial).
 * - `80`:  VSO product/serial match regardless of VID/PID.
 * - `50`:  Generic STM32 Virtual COM Port (`0483:5740`).
 * - `0`:   Unrelated port or debugger UART (ST-Link, CMSIS-DAP, Bluetooth,
 * debug console) — debugger serial ports are reserved exclusively for firmware
 * debug logs.
 *
 * @param info Port metadata to evaluate.
 * @return Priority score (`0` = ignore).
 */
int scoreVsoSerialPort(const SerialPortInfo &info);

/**
 * @brief Selects the highest-priority VSO candidate from @p ports.
 *
 * Ties are broken lexicographically by `SerialPortInfo::port` for deterministic
 * behavior.
 *
 * @param ports Candidate list (e.g. from @ref enumerateSerialPorts).
 * @return Best matching port, or `std::nullopt` if no candidate has a non-zero
 * score.
 */
std::optional<SerialPortInfo>
findBestVsoSerialPort(const std::vector<SerialPortInfo> &ports);

/**
 * @brief Convenience wrapper that enumerates live host ports and returns the
 * best VSO match.
 */
std::optional<SerialPortInfo> detectVsoSerialPort();

/**
 * @brief Formats a human-readable one-line summary of a discovered serial port.
 */
std::string formatSerialPortInfo(const SerialPortInfo &info);

} // namespace vso::server_transport
