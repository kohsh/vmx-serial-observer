/**
 * @file SerialDiscovery.cpp
 * @brief Cross-platform USB CDC / serial port discovery (Windows SetupAPI, macOS IOKit, Linux sysfs).
 */
#include <vso/server_transport/SerialDiscovery.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <setupapi.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/serial/IOSerialKeys.h>
#include <IOKit/usb/IOUSBLib.h>
#elif defined(__linux__)
#include <filesystem>
#include <fstream>
#endif

namespace vso::server_transport
{

namespace
{

std::string toLowerCopy(const std::string &in)
{
    std::string out;
    out.reserve(in.size());
    for (unsigned char c : in)
    {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

bool containsCaseInsensitive(const std::string &haystack, const std::string &needle)
{
    if (needle.empty())
    {
        return false;
    }
    return toLowerCopy(haystack).find(toLowerCopy(needle)) != std::string::npos;
}

bool startsWithCaseInsensitive(const std::string &str, const std::string &prefix)
{
    if (str.size() < prefix.size())
    {
        return false;
    }
    for (size_t i = 0u; i < prefix.size(); ++i)
    {
        if (std::tolower(static_cast<unsigned char>(str[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i])))
        {
            return false;
        }
    }
    return true;
}

bool isStLinkCdcPid(uint16_t pid)
{
    return pid == 0x374Bu || pid == 0x374Eu || pid == 0x374Fu || pid == 0x3752u || pid == 0x3753u || pid == 0x3754u;
}

#if defined(_WIN32)

std::string wideToUtf8(const std::wstring &ws)
{
    if (ws.empty())
    {
        return {};
    }
    const int needed = ::WideCharToMultiByte(
        CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0)
    {
        return {};
    }
    std::string out(static_cast<size_t>(needed), '\0');
    (void)::WideCharToMultiByte(
        CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

bool parseHexUint16AfterTag(const std::string &text, const std::string &tag, uint16_t &outVal)
{
    const std::string upper = [&]()
    {
        std::string s = text;
        for (char &c : s)
        {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        return s;
    }();

    const size_t pos = upper.find(tag);
    if (pos == std::string::npos || (pos + tag.size() + 4u) > upper.size())
    {
        return false;
    }

    uint16_t acc = 0u;
    for (size_t i = 0u; i < 4u; ++i)
    {
        const char ch = upper[pos + tag.size() + i];
        uint16_t   nib = 0u;
        if (ch >= '0' && ch <= '9')
        {
            nib = static_cast<uint16_t>(ch - '0');
        }
        else if (ch >= 'A' && ch <= 'F')
        {
            nib = static_cast<uint16_t>(10 + (ch - 'A'));
        }
        else
        {
            return false;
        }
        acc = static_cast<uint16_t>((acc << 4) | nib);
    }
    outVal = acc;
    return true;
}

std::string querySetupRegistryString(HDEVINFO devInfo, SP_DEVINFO_DATA &devData, DWORD prop)
{
    DWORD regType = 0u;
    DWORD needed  = 0u;
    (void)::SetupDiGetDeviceRegistryPropertyW(devInfo, &devData, prop, &regType, nullptr, 0u, &needed);
    if (needed < sizeof(wchar_t))
    {
        return {};
    }
    std::wstring buf(needed / sizeof(wchar_t), L'\0');
    if (!::SetupDiGetDeviceRegistryPropertyW(
            devInfo,
            &devData,
            prop,
            &regType,
            reinterpret_cast<PBYTE>(buf.data()),
            needed,
            nullptr))
    {
        return {};
    }
    while (!buf.empty() && buf.back() == L'\0')
    {
        buf.pop_back();
    }
    return wideToUtf8(buf);
}

std::string queryBusReportedDesc(HDEVINFO devInfo, SP_DEVINFO_DATA &devData)
{
    // DEVPKEY_Device_BusReportedDeviceDesc = {540b947e-8b40-45bc-a8a2-6a0b894cbda2}, 4
    static const DEVPROPKEY kBusReportedDescKey = {
        { 0x540b947eu, 0x8b40u, 0x45bcu, { 0xa8u, 0xa2u, 0x6au, 0x0bu, 0x89u, 0x4cu, 0xbdu, 0xa2u } },
        4u
    };
    DEVPROPTYPE propType = 0u;
    DWORD       needed   = 0u;
    (void)::SetupDiGetDevicePropertyW(devInfo, &devData, &kBusReportedDescKey, &propType, nullptr, 0u, &needed, 0u);
    if (needed < sizeof(wchar_t))
    {
        return {};
    }
    std::wstring buf(needed / sizeof(wchar_t), L'\0');
    if (!::SetupDiGetDevicePropertyW(
            devInfo,
            &devData,
            &kBusReportedDescKey,
            &propType,
            reinterpret_cast<PBYTE>(buf.data()),
            needed,
            nullptr,
            0u))
    {
        return {};
    }
    while (!buf.empty() && buf.back() == L'\0')
    {
        buf.pop_back();
    }
    return wideToUtf8(buf);
}

#elif defined(__APPLE__)

std::string cfStringToStdString(CFTypeRef ref)
{
    if (ref == nullptr || CFGetTypeID(ref) != CFStringGetTypeID())
    {
        return {};
    }
    const auto cfStr = static_cast<CFStringRef>(ref);
    const CFIndex len = CFStringGetLength(cfStr);
    const CFIndex maxSize = CFStringGetMaximumSizeForEncoding(len, kCFStringEncodingUTF8) + 1;
    std::string out(static_cast<size_t>(maxSize), '\0');
    if (!CFStringGetCString(cfStr, out.data(), maxSize, kCFStringEncodingUTF8))
    {
        return {};
    }
    out.resize(std::char_traits<char>::length(out.c_str()));
    return out;
}

bool cfNumberToUint16(CFTypeRef ref, uint16_t &outVal)
{
    if (ref == nullptr || CFGetTypeID(ref) != CFNumberGetTypeID())
    {
        return false;
    }
    int32_t v = 0;
    if (!CFNumberGetValue(static_cast<CFNumberRef>(ref), kCFNumberSInt32Type, &v))
    {
        return false;
    }
    outVal = static_cast<uint16_t>(v & 0xFFFF);
    return true;
}

std::string ioRegistryStringProp(io_registry_entry_t entry, CFStringRef key)
{
    CFTypeRef prop = IORegistryEntryCreateCFProperty(entry, key, kCFAllocatorDefault, 0);
    if (prop == nullptr)
    {
        return {};
    }
    std::string res = cfStringToStdString(prop);
    CFRelease(prop);
    return res;
}

bool ioRegistryUint16Prop(io_registry_entry_t entry, CFStringRef key, uint16_t &outVal)
{
    CFTypeRef prop = IORegistryEntryCreateCFProperty(entry, key, kCFAllocatorDefault, 0);
    if (prop == nullptr)
    {
        return false;
    }
    const bool ok = cfNumberToUint16(prop, outVal);
    CFRelease(prop);
    return ok;
}

#elif defined(__linux__)

std::string readTrimmedSysfsFile(const std::filesystem::path &p)
{
    std::ifstream ifs(p);
    if (!ifs.is_open())
    {
        return {};
    }
    std::string line;
    std::getline(ifs, line);
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' '))
    {
        line.pop_back();
    }
    return line;
}

uint16_t parseHexUint16(const std::string &hex)
{
    unsigned int val = 0u;
    std::istringstream iss(hex);
    iss >> std::hex >> val;
    return static_cast<uint16_t>(val & 0xFFFFu);
}

#endif

} // namespace

std::vector<SerialPortInfo> enumerateSerialPorts()
{
    std::vector<SerialPortInfo> ports;

#if defined(_WIN32)
    // GUID_DEVINTERFACE_COMPORT = {86E0D1E0-8089-11D0-9CE4-08003E301F73}
    static const GUID kGuidDevInterfaceComPort = {
        0x86E0D1E0u, 0x8089u, 0x11D0u, { 0x9Cu, 0xE4u, 0x08u, 0x00u, 0x3Eu, 0x30u, 0x1Fu, 0x73u }
    };

    HDEVINFO devInfo = ::SetupDiGetClassDevsW(
        &kGuidDevInterfaceComPort, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devInfo == INVALID_HANDLE_VALUE)
    {
        return ports;
    }

    SP_DEVINFO_DATA devData{};
    devData.cbSize = sizeof(SP_DEVINFO_DATA);

    for (DWORD idx = 0u; ::SetupDiEnumDeviceInfo(devInfo, idx, &devData); ++idx)
    {
        HKEY regKey = ::SetupDiOpenDevRegKey(devInfo, &devData, DICS_FLAG_GLOBAL, 0u, DIREG_DEV, KEY_READ);
        if (regKey == INVALID_HANDLE_VALUE)
        {
            continue;
        }

        wchar_t portBuf[64]{};
        DWORD   portBufBytes = sizeof(portBuf);
        DWORD   valType      = 0u;
        const LONG rc = ::RegQueryValueExW(
            regKey, L"PortName", nullptr, &valType, reinterpret_cast<LPBYTE>(portBuf), &portBufBytes);
        ::RegCloseKey(regKey);

        if (rc != ERROR_SUCCESS || (valType != REG_SZ && valType != REG_EXPAND_SZ))
        {
            continue;
        }

        SerialPortInfo info;
        info.port = wideToUtf8(std::wstring(portBuf));
        if (info.port.empty())
        {
            continue;
        }

        // Parse VID, PID, and USB serial number from PnP Device Instance ID (e.g. USB\VID_0483&PID_5740\VSO-...)
        wchar_t instBuf[512]{};
        if (::SetupDiGetDeviceInstanceIdW(devInfo, &devData, instBuf, static_cast<DWORD>(std::size(instBuf)), nullptr))
        {
            const std::string inst = wideToUtf8(std::wstring(instBuf));
            (void)parseHexUint16AfterTag(inst, "VID_", info.vid);
            (void)parseHexUint16AfterTag(inst, "PID_", info.pid);

            const size_t lastSlash = inst.rfind('\\');
            if (lastSlash != std::string::npos && (lastSlash + 1u) < inst.size())
            {
                std::string tail = inst.substr(lastSlash + 1u);
                // Composite interfaces may append '&' suffixes; keep clean serial prefix if present
                const size_t amp = tail.find('&');
                if (amp == std::string::npos)
                {
                    info.serialNumber = std::move(tail);
                }
            }
        }

        info.manufacturer = querySetupRegistryString(devInfo, devData, SPDRP_MFG);
        std::string busDesc = queryBusReportedDesc(devInfo, devData);
        if (!busDesc.empty())
        {
            info.product = std::move(busDesc);
        }
        else
        {
            info.product = querySetupRegistryString(devInfo, devData, SPDRP_FRIENDLYNAME);
            if (info.product.empty())
            {
                info.product = querySetupRegistryString(devInfo, devData, SPDRP_DEVICEDESC);
            }
        }

        ports.push_back(std::move(info));
    }

    ::SetupDiDestroyDeviceInfoList(devInfo);

#elif defined(__APPLE__)
    CFMutableDictionaryRef matching = IOServiceMatching(kIOSerialBSDServiceValue);
    if (matching == nullptr)
    {
        return ports;
    }

    io_iterator_t iter = 0;
    if (IOServiceGetMatchingServices(MACH_PORT_NULL, matching, &iter) != KERN_SUCCESS)
    {
        return ports;
    }

    io_object_t service = 0;
    while ((service = IOIteratorNext(iter)) != 0)
    {
        SerialPortInfo info;
        info.port = ioRegistryStringProp(service, CFSTR(kIOCalloutDeviceKey));

        if (!info.port.empty())
        {
            // Walk up the IORegistry parent chain to locate USB device descriptors.
            // Note: IOUSBHostInterface may expose idVendor/idProduct without string descriptors,
            // so keep walking until we also collect product/serial strings from IOUSBHostDevice.
            io_registry_entry_t current = service;
            IOObjectRetain(current);
            for (int depth = 0; depth < 14; ++depth)
            {
                uint16_t v = 0u;
                uint16_t p = 0u;
                if (info.vid == 0u && ioRegistryUint16Prop(current, CFSTR(kUSBVendorID), v))
                {
                    info.vid = v;
                }
                if (info.pid == 0u && ioRegistryUint16Prop(current, CFSTR(kUSBProductID), p))
                {
                    info.pid = p;
                }
                if (info.manufacturer.empty())
                {
                    info.manufacturer = ioRegistryStringProp(current, CFSTR("USB Vendor Name"));
                }
                if (info.product.empty())
                {
                    info.product = ioRegistryStringProp(current, CFSTR("USB Product Name"));
                }
                if (info.serialNumber.empty())
                {
                    info.serialNumber = ioRegistryStringProp(current, CFSTR("USB Serial Number"));
                }
                if (info.vid != 0u && info.pid != 0u && (!info.product.empty() || !info.serialNumber.empty()))
                {
                    break;
                }

                io_registry_entry_t parent = 0;
                if (IORegistryEntryGetParentEntry(current, kIOServicePlane, &parent) != KERN_SUCCESS || parent == 0)
                {
                    break;
                }
                IOObjectRelease(current);
                current = parent;
            }
            IOObjectRelease(current);

            ports.push_back(std::move(info));
        }

        IOObjectRelease(service);
    }

    IOObjectRelease(iter);

#elif defined(__linux__)
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path ttyRoot("/sys/class/tty");
    if (!fs::exists(ttyRoot, ec))
    {
        return ports;
    }

    for (const auto &entry : fs::directory_iterator(ttyRoot, ec))
    {
        if (ec)
        {
            break;
        }
        const std::string name = entry.path().filename().string();
        const fs::path    devLink = entry.path() / "device";
        if (!fs::exists(devLink, ec))
        {
            continue;
        }

        SerialPortInfo info;
        info.port = "/dev/" + name;

        fs::path cur = fs::canonical(devLink, ec);
        if (!ec)
        {
            for (int depth = 0; depth < 5 && cur.has_parent_path(); ++depth)
            {
                const std::string vidStr = readTrimmedSysfsFile(cur / "idVendor");
                const std::string pidStr = readTrimmedSysfsFile(cur / "idProduct");
                if (!vidStr.empty() && !pidStr.empty())
                {
                    info.vid          = parseHexUint16(vidStr);
                    info.pid          = parseHexUint16(pidStr);
                    info.manufacturer = readTrimmedSysfsFile(cur / "manufacturer");
                    info.product      = readTrimmedSysfsFile(cur / "product");
                    info.serialNumber = readTrimmedSysfsFile(cur / "serial");
                    break;
                }
                cur = cur.parent_path();
            }
        }

        ports.push_back(std::move(info));
    }
#endif

    std::sort(
        ports.begin(),
        ports.end(),
        [](const SerialPortInfo &a, const SerialPortInfo &b) { return a.port < b.port; });
    return ports;
}

int scoreVsoSerialPort(const SerialPortInfo &info)
{
    if (info.port.empty())
    {
        return 0;
    }

    const bool hasVsoIdentity =
        containsCaseInsensitive(info.product, "VSO Audio Controller") ||
        containsCaseInsensitive(info.manufacturer, "VMX Serial Observer") ||
        startsWithCaseInsensitive(info.serialNumber, "VSO-");

    // Tier 1: Exact STM32F411CE VSO USB-C CDC match
    if (info.vid == kVsoUsbVendorId && info.pid == kVsoUsbProductId && hasVsoIdentity)
    {
        return 100;
    }

    // Tier 2: VSO string/serial match on any VID/PID
    if (hasVsoIdentity)
    {
        return 80;
    }

    // Tier 3: Generic STM32 Virtual COM Port (0483:5740)
    if (info.vid == kVsoUsbVendorId && info.pid == kVsoUsbProductId)
    {
        return 50;
    }

    // Tier 4: ST-Link V2-1 / V3 or CMSIS-DAP debug probe CDC UART bridge fallback
    if ((info.vid == kVsoUsbVendorId && isStLinkCdcPid(info.pid)) ||
        containsCaseInsensitive(info.product, "STLink") ||
        containsCaseInsensitive(info.product, "ST-Link") ||
        containsCaseInsensitive(info.product, "CMSIS-DAP"))
    {
        return 25;
    }

    return 0;
}

std::optional<SerialPortInfo> findBestVsoSerialPort(const std::vector<SerialPortInfo> &ports)
{
    int                           bestScore = 0;
    std::optional<SerialPortInfo> best;

    for (const auto &info : ports)
    {
        const int score = scoreVsoSerialPort(info);
        if (score <= 0)
        {
            continue;
        }
        if (!best.has_value() || score > bestScore ||
            (score == bestScore && info.port < best->port))
        {
            bestScore = score;
            best      = info;
        }
    }

    return best;
}

std::optional<SerialPortInfo> detectVsoSerialPort()
{
    return findBestVsoSerialPort(enumerateSerialPorts());
}

std::string formatSerialPortInfo(const SerialPortInfo &info)
{
    char vidPid[32]{};
    if (info.vid != 0u || info.pid != 0u)
    {
        std::snprintf(vidPid, sizeof(vidPid), "%04X:%04X", info.vid, info.pid);
    }
    else
    {
        std::snprintf(vidPid, sizeof(vidPid), "non-USB");
    }

    std::string out = info.port + " [" + vidPid + "]";
    if (!info.product.empty())
    {
        out += " \"" + info.product + "\"";
    }
    if (!info.serialNumber.empty())
    {
        out += " sn=" + info.serialNumber;
    }
    return out;
}

} // namespace vso::server_transport
