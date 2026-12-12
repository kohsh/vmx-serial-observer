/**
 * @file SerialEnumerator_windows.cpp
 * @brief Windows serial port enumeration via Win32 SetupAPI (`GUID_DEVINTERFACE_COMPORT` + PnP hardware/serial IDs).
 */

/* ==== Application Includes ================================================ */
#include "SerialEnumerator.h"

/* ==== System Includes ===================================================== */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <setupapi.h>

/* ==== Standard Library Includes =========================================== */
#include <cctype>
#include <iterator>
#include <string>
#include <utility>

namespace vmxdeck::server_transport
{

/* ==== Forward Declarations ================================================ */

namespace
{

std::string wideToUtf8(const std::wstring &ws);
bool        parseHexUint16AfterTag(
    const std::string &text,
    const std::string &tag,
    uint16_t          &outVal
);
std::string querySetupRegistryString(
    HDEVINFO         devInfo,
    SP_DEVINFO_DATA &devData,
    DWORD            prop
);
std::string queryBusReportedDesc(HDEVINFO devInfo, SP_DEVINFO_DATA &devData);
void        enumerateSerialPortsWin32(std::vector<SerialPortInfo> &ports);

} // namespace

/* ==== Public Function Implementations ===================================== */

std::vector<SerialPortInfo>
enumeratePlatformSerialPorts()
{
    std::vector<SerialPortInfo> ports;
    enumerateSerialPortsWin32(ports);
    return ports;
}

/* ==== Static Function Implementations ===================================== */

namespace
{

std::string
wideToUtf8
(
    const std::wstring &ws
)
{
    if (ws.empty())
    {
        return {};
    }
    const int needed = ::WideCharToMultiByte(
        CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr,
        nullptr
    );
    if (needed <= 0)
    {
        return {};
    }
    std::string out(static_cast<size_t>(needed), '\0');
    (void)::WideCharToMultiByte(
        CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), needed,
        nullptr, nullptr
    );
    return out;
}

bool
parseHexUint16AfterTag
(
    const std::string &text,
    const std::string &tag,
    uint16_t          &outVal
)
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

std::string
querySetupRegistryString
(
    HDEVINFO         devInfo,
    SP_DEVINFO_DATA &devData,
    DWORD            prop
)
{
    DWORD regType = 0U;
    DWORD needed  = 0U;
    (void)::SetupDiGetDeviceRegistryPropertyW(
        devInfo, &devData, prop, &regType, nullptr, 0U, &needed
    );
    if (needed < sizeof(wchar_t))
    {
        return {};
    }
    std::wstring buf(needed / sizeof(wchar_t), L'\0');
    if (::SetupDiGetDeviceRegistryPropertyW(
            devInfo, &devData, prop, &regType,
            reinterpret_cast<PBYTE>(buf.data()), needed, nullptr
        ) == 0)
    {
        return {};
    }
    while (!buf.empty() && buf.back() == L'\0')
    {
        buf.pop_back();
    }
    return wideToUtf8(buf);
}

std::string
queryBusReportedDesc
(
    HDEVINFO         devInfo,
    SP_DEVINFO_DATA &devData
)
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
    (void)::SetupDiGetDevicePropertyW(
        devInfo, &devData, &kBusReportedDescKey, &propType, nullptr, 0U,
        &needed, 0U
    );
    if (needed < sizeof(wchar_t))
    {
        return {};
    }
    std::wstring buf(needed / sizeof(wchar_t), L'\0');
    if (::SetupDiGetDevicePropertyW(
            devInfo, &devData, &kBusReportedDescKey, &propType,
            reinterpret_cast<PBYTE>(buf.data()), needed, nullptr, 0U
        ) == 0)
    {
        return {};
    }
    while (!buf.empty() && buf.back() == L'\0')
    {
        buf.pop_back();
    }
    return wideToUtf8(buf);
}

void
enumerateSerialPortsWin32
(
    std::vector<SerialPortInfo> &ports
)
{
    // GUID_DEVINTERFACE_COMPORT = {86E0D1E0-8089-11D0-9CE4-08003E301F73}
    static const GUID kGuidDevInterfaceComPort = {
        0x86E0D1E0U,
        0x8089U,
        0x11D0U,
        {0x9CU, 0xE4U, 0x08U, 0x00U, 0x3EU, 0x30U, 0x1FU, 0x73U}};

    HDEVINFO devInfo = ::SetupDiGetClassDevsW(
        &kGuidDevInterfaceComPort, nullptr, nullptr,
        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE
    );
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
            devInfo, &devData, DICS_FLAG_GLOBAL, 0U, DIREG_DEV, KEY_READ
        );
        if (regKey == INVALID_HANDLE_VALUE)
        {
            continue;
        }

        wchar_t    portBuf[64]{};
        DWORD      portBufBytes = sizeof(portBuf);
        DWORD      valType      = 0U;
        const LONG rc           = ::RegQueryValueExW(
            regKey, L"PortName", nullptr, &valType,
            reinterpret_cast<LPBYTE>(portBuf), &portBufBytes
        );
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
        // (e.g. USB\VID_1234&PID_5678\<serial>)
        wchar_t instBuf[512]{};
        if (::SetupDiGetDeviceInstanceIdW(
                devInfo, &devData, instBuf,
                static_cast<DWORD>(std::size(instBuf)), nullptr
            ) != 0)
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
                info.product = querySetupRegistryString(
                    devInfo, devData, SPDRP_DEVICEDESC
                );
            }
        }

        ports.push_back(std::move(info));
    }

    ::SetupDiDestroyDeviceInfoList(devInfo);
}

} // namespace

} // namespace vmxdeck::server_transport
