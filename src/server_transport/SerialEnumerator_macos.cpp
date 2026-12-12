/**
 * @file SerialEnumerator_macos.cpp
 * @brief macOS serial port enumeration via IOKit (`IOSerialBSDClient` callout devices + parent USB device descriptors).
 */

/* ==== Application Includes ================================================ */
#include "SerialEnumerator.h"

/* ==== System Includes ===================================================== */
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/serial/IOSerialKeys.h>
#include <IOKit/usb/IOUSBLib.h>

/* ==== Standard Library Includes =========================================== */
#include <string>
#include <utility>

namespace vmxdeck::server_transport
{

/* ==== Forward Declarations ================================================ */

namespace
{

std::string cfStringToStdString(CFTypeRef pRef);
bool        cfNumberToUint16(CFTypeRef pRef, uint16_t &outVal);
std::string ioRegistryStringProp(io_registry_entry_t entry, CFStringRef pKey);
bool        ioRegistryUint16Prop(
    io_registry_entry_t entry,
    CFStringRef         pKey,
    uint16_t           &outVal
);
void populateUsbPropsFromParentChain(
    io_registry_entry_t service,
    SerialPortInfo     &info
);
void enumerateSerialPortsApple(std::vector<SerialPortInfo> &ports);

} // namespace

/* ==== Public Function Implementations ===================================== */

std::vector<SerialPortInfo>
enumeratePlatformSerialPorts()
{
    std::vector<SerialPortInfo> ports;
    enumerateSerialPortsApple(ports);
    return ports;
}

/* ==== Static Function Implementations ===================================== */

namespace
{

std::string
cfStringToStdString
(
    CFTypeRef pRef
)
{
    if (pRef == nullptr || CFGetTypeID(pRef) != CFStringGetTypeID())
    {
        return {};
    }
    const auto *const pCfStr = static_cast<CFStringRef>(pRef);
    const CFIndex     len    = CFStringGetLength(pCfStr);
    const CFIndex     maxSize =
        CFStringGetMaximumSizeForEncoding(len, kCFStringEncodingUTF8) + 1;
    std::string out(static_cast<size_t>(maxSize), '\0');
    if (CFStringGetCString(
            pCfStr, out.data(), maxSize, kCFStringEncodingUTF8
        ) == 0U)
    {
        return {};
    }
    out.resize(std::char_traits<char>::length(out.c_str()));
    return out;
}

bool
cfNumberToUint16
(
    CFTypeRef pRef,
    uint16_t &outVal
)
{
    if (pRef == nullptr || CFGetTypeID(pRef) != CFNumberGetTypeID())
    {
        return false;
    }
    int32_t val = 0;
    if (CFNumberGetValue(
            static_cast<CFNumberRef>(pRef), kCFNumberSInt32Type, &val
        ) == 0U)
    {
        return false;
    }
    outVal = static_cast<uint16_t>(static_cast<uint32_t>(val) & 0xFFFFU);
    return true;
}

std::string
ioRegistryStringProp
(
    io_registry_entry_t entry,
    CFStringRef         pKey
)
{
    CFTypeRef pProp =
        IORegistryEntryCreateCFProperty(entry, pKey, kCFAllocatorDefault, 0);
    if (pProp == nullptr)
    {
        return {};
    }
    std::string res = cfStringToStdString(pProp);
    CFRelease(pProp);
    return res;
}

bool
ioRegistryUint16Prop
(
    io_registry_entry_t entry,
    CFStringRef         pKey,
    uint16_t           &outVal
)
{
    CFTypeRef pProp =
        IORegistryEntryCreateCFProperty(entry, pKey, kCFAllocatorDefault, 0);
    if (pProp == nullptr)
    {
        return false;
    }
    const bool bOk = cfNumberToUint16(pProp, outVal);
    CFRelease(pProp);
    return bOk;
}

void
populateUsbPropsFromParentChain
(
    io_registry_entry_t service,
    SerialPortInfo     &info
)
{
    // Walk up the IORegistry parent chain to locate USB device descriptors.
    // Note: IOUSBHostInterface may expose idVendor/idProduct without string
    // descriptors, so keep walking until we also collect product/serial strings
    // from IOUSBHostDevice.
    io_registry_entry_t current = service;
    IOObjectRetain(current);
    for (int depth = 0; depth < 14; ++depth)
    {
        uint16_t vid = 0U;
        uint16_t pid = 0U;
        if (info.vid == 0U &&
            ioRegistryUint16Prop(current, CFSTR(kUSBVendorID), vid))
        {
            info.vid = vid;
        }
        if (info.pid == 0U &&
            ioRegistryUint16Prop(current, CFSTR(kUSBProductID), pid))
        {
            info.pid = pid;
        }
        if (info.manufacturer.empty())
        {
            info.manufacturer =
                ioRegistryStringProp(current, CFSTR("USB Vendor Name"));
        }
        if (info.product.empty())
        {
            info.product =
                ioRegistryStringProp(current, CFSTR("USB Product Name"));
        }
        if (info.serialNumber.empty())
        {
            info.serialNumber =
                ioRegistryStringProp(current, CFSTR("USB Serial Number"));
        }
        if (info.vid != 0U && info.pid != 0U &&
            (!info.product.empty() || !info.serialNumber.empty()))
        {
            break;
        }

        io_registry_entry_t parent = 0;
        if (IORegistryEntryGetParentEntry(current, kIOServicePlane, &parent) !=
                KERN_SUCCESS ||
            parent == 0)
        {
            break;
        }
        IOObjectRelease(current);
        current = parent;
    }
    IOObjectRelease(current);
}

void
enumerateSerialPortsApple
(
    std::vector<SerialPortInfo> &ports
)
{
    CFMutableDictionaryRef pMatching =
        IOServiceMatching(kIOSerialBSDServiceValue);
    if (pMatching == nullptr)
    {
        return;
    }

    io_iterator_t iter = 0;
    if (IOServiceGetMatchingServices(MACH_PORT_NULL, pMatching, &iter) !=
        KERN_SUCCESS)
    {
        return;
    }

    io_object_t service = 0;
    while ((service = IOIteratorNext(iter)) != 0)
    {
        SerialPortInfo info;
        info.port = ioRegistryStringProp(service, CFSTR(kIOCalloutDeviceKey));

        if (!info.port.empty())
        {
            populateUsbPropsFromParentChain(service, info);
            ports.push_back(std::move(info));
        }

        IOObjectRelease(service);
    }

    IOObjectRelease(iter);
}

} // namespace

} // namespace vmxdeck::server_transport
