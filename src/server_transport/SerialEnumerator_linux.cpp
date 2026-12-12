/**
 * @file SerialEnumerator_linux.cpp
 * @brief Linux serial port enumeration via sysfs (`/sys/class/tty/` + parent USB attributes).
 */

/* ==== Application Includes ================================================ */
#include "SerialEnumerator.h"

/* ==== Standard Library Includes =========================================== */
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

namespace vmxdeck::server_transport
{

/* ==== Forward Declarations ================================================ */

namespace
{

std::string readTrimmedSysfsFile(const std::filesystem::path &path);
uint16_t    parseHexUint16(const std::string &hex);
void        enumerateSerialPortsLinux(std::vector<SerialPortInfo> &ports);

} // namespace

/* ==== Public Function Implementations ===================================== */

std::vector<SerialPortInfo>
enumeratePlatformSerialPorts()
{
    std::vector<SerialPortInfo> ports;
    enumerateSerialPortsLinux(ports);
    return ports;
}

/* ==== Static Function Implementations ===================================== */

namespace
{

std::string
readTrimmedSysfsFile
(
    const std::filesystem::path &path
)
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

uint16_t
parseHexUint16
(
    const std::string &hex
)
{
    unsigned int       val = 0U;
    std::istringstream iss(hex);
    iss >> std::hex >> val;
    return static_cast<uint16_t>(val & 0xFFFFU);
}

void
enumerateSerialPortsLinux
(
    std::vector<SerialPortInfo> &ports
)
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

} // namespace

} // namespace vmxdeck::server_transport
