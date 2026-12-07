/**
 * @file SerialDiscovery.cpp
 * @brief Cross-platform USB CDC / serial port discovery (Windows SetupAPI,
 * macOS IOKit, Linux sysfs).
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/server_transport/SerialDiscovery.h>

/* ========================================================================== */
/* System Includes                                                            */
/* ========================================================================== */
#ifdef _WIN32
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
#endif

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>
#ifdef __linux__
#include <filesystem>
#include <fstream>
#endif

namespace vso::server_transport
{

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

namespace
{

std::string toLowerCopy(const std::string &in);
bool        containsCaseInsensitive(const std::string &haystack,
                                    const std::string &needle);
bool        startsWithCaseInsensitive(const std::string &str,
                                      const std::string &prefix);

#ifdef _WIN32
std::string wideToUtf8(const std::wstring &ws);
bool parseHexUint16AfterTag(const std::string &text, const std::string &tag,
                            uint16_t &outVal);
std::string querySetupRegistryString(HDEVINFO devInfo, SP_DEVINFO_DATA &devData,
                                     DWORD prop);
std::string queryBusReportedDesc(HDEVINFO devInfo, SP_DEVINFO_DATA &devData);
void        enumerateSerialPortsWin32(std::vector<SerialPortInfo> &ports);
#elif defined(__APPLE__)
std::string cfStringToStdString(CFTypeRef pRef);
bool        cfNumberToUint16(CFTypeRef pRef, uint16_t &outVal);
std::string ioRegistryStringProp(io_registry_entry_t entry, CFStringRef pKey);
bool        ioRegistryUint16Prop(io_registry_entry_t entry, CFStringRef pKey,
                                 uint16_t &outVal);
void        populateUsbPropsFromParentChain(io_registry_entry_t service,
                                            SerialPortInfo     &info);
void        enumerateSerialPortsApple(std::vector<SerialPortInfo> &ports);
#elif defined(__linux__)
std::string readTrimmedSysfsFile(const std::filesystem::path &path);
uint16_t    parseHexUint16(const std::string &hex);
void        enumerateSerialPortsLinux(std::vector<SerialPortInfo> &ports);
#endif

} // namespace

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

std::vector<SerialPortInfo> enumerateSerialPorts()
{
    std::vector<SerialPortInfo> ports;

#ifdef _WIN32
    enumerateSerialPortsWin32(ports);
#elif defined(__APPLE__)
    enumerateSerialPortsApple(ports);
#elif defined(__linux__)
    enumerateSerialPortsLinux(ports);
#endif

    std::ranges::sort(ports,
                      [](const SerialPortInfo &lhs, const SerialPortInfo &rhs)
                      { return lhs.port < rhs.port; });
    return ports;
}

int scoreVsoSerialPort(const SerialPortInfo &info)
{
    if (info.port.empty())
    {
        return 0;
    }

    const bool bHasVsoIdentity =
        containsCaseInsensitive(info.product, "VSO Audio Controller") ||
        containsCaseInsensitive(info.manufacturer, "VMX Serial Observer") ||
        startsWithCaseInsensitive(info.serialNumber, "VSO-");

    // Tier 1: Exact STM32F411CE VSO USB-C CDC match
    if (info.vid == kVsoUsbVendorId && info.pid == kVsoUsbProductId &&
        bHasVsoIdentity)
    {
        return 100;
    }

    // Tier 2: VSO string/serial match on any VID/PID
    if (bHasVsoIdentity)
    {
        return 80;
    }

    // Tier 3: Generic STM32 Virtual COM Port (0483:5740)
    if (info.vid == kVsoUsbVendorId && info.pid == kVsoUsbProductId)
    {
        return 50;
    }

    // Debugger serial ports (ST-Link / CMSIS-DAP) are reserved exclusively for
    // firmware debug console logs and must never be auto-selected for
    // production VSO traffic.
    return 0;
}

std::optional<SerialPortInfo>
findBestVsoSerialPort(const std::vector<SerialPortInfo> &ports)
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
    if (info.vid != 0U || info.pid != 0U)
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

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

namespace
{

std::string toLowerCopy(const std::string &in)
{
    std::string out;
    out.reserve(in.size());
    for (const unsigned char ch : in)
    {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

bool containsCaseInsensitive(const std::string &haystack,
                             const std::string &needle)
{
    if (needle.empty())
    {
        return false;
    }
    return toLowerCopy(haystack).find(toLowerCopy(needle)) != std::string::npos;
}

bool startsWithCaseInsensitive(const std::string &str,
                               const std::string &prefix)
{
    if (str.size() < prefix.size())
    {
        return false;
    }
    for (size_t i = 0U; i < prefix.size(); ++i)
    {
        if (std::tolower(static_cast<unsigned char>(str[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i])))
        {
            return false;
        }
    }
    return true;
}

#ifdef _WIN32

std::string wideToUtf8(const std::wstring &ws)
{
    if (ws.empty())
    {
        return {};
    }
    const int needed = ::WideCharToMultiByte(CP_UTF8, 0, ws.data(),
                                             static_cast<int>(ws.size()),
                                             nullptr, 0, nullptr, nullptr);
    if (needed <= 0)
    {
        return {};
    }
    std::string out(static_cast<size_t>(needed), '\0');
    (void)::WideCharToMultiByte(CP_UTF8, 0, ws.data(),
                                static_cast<int>(ws.size()), out.data(), needed,
                                nullptr, nullptr);
    return out;
}

bool parseHexUint16AfterTag(const std::string &text, const std::string &tag,
                            uint16_t &outVal)
{
    const std::string upper = [&]
    {
        std::string s = text;
        for (char &ch : s)
        {
            ch =
                static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        }
        return s;
    }();

    const size_t pos = upper.find(tag);
    if (pos == std::string::npos || (pos + tag.size() + 4U) > upper.size())
    {
        return false;
    }

    uint16_t acc = 0U;
    for (size_t i = 0U; i < 4U; ++i)
    {
        const char ch  = upper[pos + tag.size() + i];
        uint16_t   nib = 0U;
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
        acc = static_cast<uint16_t>((acc << 4U) | nib);
    }
    outVal = acc;
    return true;
}

std::string querySetupRegistryString(HDEVINFO devInfo, SP_DEVINFO_DATA &devData,
                                     DWORD prop)
{
    DWORD regType = 0U;
    DWORD needed  = 0U;
    (void)::SetupDiGetDeviceRegistryPropertyW(devInfo, &devData, prop, &regType,
                                              nullptr, 0U, &needed);
    if (needed < sizeof(wchar_t))
    {
        return {};
    }
    std::wstring buf(needed / sizeof(wchar_t), L'\0');
    if (::SetupDiGetDeviceRegistryPropertyW(devInfo, &devData, prop, &regType,
                                            reinterpret_cast<PBYTE>(buf.data()),
                                            needed, nullptr) == 0)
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
    // DEVPKEY_Device_BusReportedDeviceDesc =
    // {540b947e-8b40-45bc-a8a2-6a0b894cbda2}, 4
    static const DEVPROPKEY kBusReportedDescKey = {
        {0x540b947eU,
         0x8b40U,
         0x45bcU,
         {0xa8U, 0xa2U, 0x6aU, 0x0bU, 0x89U, 0x4cU, 0xbdU, 0xa2U}},
        4U};
    DEVPROPTYPE propType = 0U;
    DWORD       needed   = 0U;
    (void)::SetupDiGetDevicePropertyW(devInfo, &devData, &kBusReportedDescKey,
                                      &propType, nullptr, 0U, &needed, 0U);
    if (needed < sizeof(wchar_t))
    {
        return {};
    }
    std::wstring buf(needed / sizeof(wchar_t), L'\0');
    if (::SetupDiGetDevicePropertyW(
            devInfo, &devData, &kBusReportedDescKey, &propType,
            reinterpret_cast<PBYTE>(buf.data()), needed, nullptr, 0U) == 0)
    {
        return {};
    }
    while (!buf.empty() && buf.back() == L'\0')
    {
        buf.pop_back();
    }
    return wideToUtf8(buf);
}

void enumerateSerialPortsWin32(std::vector<SerialPortInfo> &ports)
{
    // GUID_DEVINTERFACE_COMPORT = {86E0D1E0-8089-11D0-9CE4-08003E301F73}
    static const GUID kGuidDevInterfaceComPort = {
        0x86E0D1E0U,
        0x8089U,
        0x11D0U,
        {0x9CU, 0xE4U, 0x08U, 0x00U, 0x3EU, 0x30U, 0x1FU, 0x73U}};

    HDEVINFO devInfo =
        ::SetupDiGetClassDevsW(&kGuidDevInterfaceComPort, nullptr, nullptr,
                               DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devInfo == INVALID_HANDLE_VALUE)
    {
        return;
    }

    SP_DEVINFO_DATA devData{};
    devData.cbSize = sizeof(SP_DEVINFO_DATA);

    for (DWORD idx = 0U; ::SetupDiEnumDeviceInfo(devInfo, idx, &devData) != 0;
         ++idx)
    {
        HKEY regKey = ::SetupDiOpenDevRegKey(
            devInfo, &devData, DICS_FLAG_GLOBAL, 0U, DIREG_DEV, KEY_READ);
        if (regKey == INVALID_HANDLE_VALUE)
        {
            continue;
        }

        wchar_t    portBuf[64]{};
        DWORD      portBufBytes = sizeof(portBuf);
        DWORD      valType      = 0U;
        const LONG rc           = ::RegQueryValueExW(
            regKey, L"PortName", nullptr, &valType,
            reinterpret_cast<LPBYTE>(portBuf), &portBufBytes);
        ::RegCloseKey(regKey);

        if (rc != ERROR_SUCCESS ||
            (valType != REG_SZ && valType != REG_EXPAND_SZ))
        {
            continue;
        }

        SerialPortInfo info;
        info.port = wideToUtf8(std::wstring(portBuf));
        if (info.port.empty())
        {
            continue;
        }

        // Parse VID, PID, and USB serial number from PnP Device Instance ID
        // (e.g. USB\VID_0483&PID_5740\VSO-...)
        wchar_t instBuf[512]{};
        if (::SetupDiGetDeviceInstanceIdW(
                devInfo, &devData, instBuf,
                static_cast<DWORD>(std::size(instBuf)), nullptr) != 0)
        {
            const std::string inst = wideToUtf8(std::wstring(instBuf));
            (void)parseHexUint16AfterTag(inst, "VID_", info.vid);
            (void)parseHexUint16AfterTag(inst, "PID_", info.pid);

            const size_t lastSlash = inst.rfind('\\');
            if (lastSlash != std::string::npos &&
                (lastSlash + 1U) < inst.size())
            {
                std::string tail = inst.substr(lastSlash + 1U);
                // Composite interfaces may append '&' suffixes; keep clean
                // serial prefix if present.
                const size_t amp = tail.find('&');
                if (amp == std::string::npos)
                {
                    info.serialNumber = std::move(tail);
                }
            }
        }

        info.manufacturer =
            querySetupRegistryString(devInfo, devData, SPDRP_MFG);
        std::string busDesc = queryBusReportedDesc(devInfo, devData);
        if (!busDesc.empty())
        {
            info.product = std::move(busDesc);
        }
        else
        {
            info.product =
                querySetupRegistryString(devInfo, devData, SPDRP_FRIENDLYNAME);
            if (info.product.empty())
            {
                info.product = querySetupRegistryString(devInfo, devData,
                                                        SPDRP_DEVICEDESC);
            }
        }

        ports.push_back(std::move(info));
    }

    ::SetupDiDestroyDeviceInfoList(devInfo);
}

#elif defined(__APPLE__)

std::string cfStringToStdString(CFTypeRef pRef)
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
    if (CFStringGetCString(pCfStr, out.data(), maxSize,
                           kCFStringEncodingUTF8) == 0U)
    {
        return {};
    }
    out.resize(std::char_traits<char>::length(out.c_str()));
    return out;
}

bool cfNumberToUint16(CFTypeRef pRef, uint16_t &outVal)
{
    if (pRef == nullptr || CFGetTypeID(pRef) != CFNumberGetTypeID())
    {
        return false;
    }
    int32_t val = 0;
    if (CFNumberGetValue(static_cast<CFNumberRef>(pRef), kCFNumberSInt32Type,
                         &val) == 0U)
    {
        return false;
    }
    outVal = static_cast<uint16_t>(static_cast<uint32_t>(val) & 0xFFFFU);
    return true;
}

std::string ioRegistryStringProp(io_registry_entry_t entry, CFStringRef pKey)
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

bool ioRegistryUint16Prop(io_registry_entry_t entry, CFStringRef pKey,
                          uint16_t &outVal)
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

void populateUsbPropsFromParentChain(io_registry_entry_t service,
                                     SerialPortInfo     &info)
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

void enumerateSerialPortsApple(std::vector<SerialPortInfo> &ports)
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

#elif defined(__linux__)

std::string readTrimmedSysfsFile(const std::filesystem::path &path)
{
    std::ifstream ifs(path);
    if (!ifs.is_open())
    {
        return {};
    }
    std::string line;
    std::getline(ifs, line);
    while (!line.empty() &&
           (line.back() == '\r' || line.back() == '\n' || line.back() == ' '))
    {
        line.pop_back();
    }
    return line;
}

uint16_t parseHexUint16(const std::string &hex)
{
    unsigned int       val = 0U;
    std::istringstream iss(hex);
    iss >> std::hex >> val;
    return static_cast<uint16_t>(val & 0xFFFFU);
}

void enumerateSerialPortsLinux(std::vector<SerialPortInfo> &ports)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path  ttyRoot("/sys/class/tty");
    if (!fs::exists(ttyRoot, ec))
    {
        return;
    }

    for (const auto &entry : fs::directory_iterator(ttyRoot, ec))
    {
        if (ec)
        {
            break;
        }
        const std::string name    = entry.path().filename().string();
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
                const std::string vidStr =
                    readTrimmedSysfsFile(cur / "idVendor");
                const std::string pidStr =
                    readTrimmedSysfsFile(cur / "idProduct");
                if (!vidStr.empty() && !pidStr.empty())
                {
                    info.vid = parseHexUint16(vidStr);
                    info.pid = parseHexUint16(pidStr);
                    info.manufacturer =
                        readTrimmedSysfsFile(cur / "manufacturer");
                    info.product      = readTrimmedSysfsFile(cur / "product");
                    info.serialNumber = readTrimmedSysfsFile(cur / "serial");
                    break;
                }
                cur = cur.parent_path();
            }
        }

        ports.push_back(std::move(info));
    }
}

#endif

} // namespace

} // namespace vso::server_transport
