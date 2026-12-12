/**
 * @file PseudoTerminal_macos.cpp
 * @brief macOS `openpty()` implementation of `PseudoTerminal`.
 */

/* ==== Application Includes ================================================ */
#include "PseudoTerminal.h"

/* ==== System Includes ===================================================== */
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#include <util.h>

/* ==== Standard Library Includes =========================================== */
#include <thread>

namespace vmxdeck::test_support
{

/* ==== Public Function Implementations ===================================== */

bool
PseudoTerminal::isSupported()
{
    return true;
}

PseudoTerminal::~PseudoTerminal()
{
    closeSlave();
    closeMaster();
}

bool
PseudoTerminal::open()
{
    char slaveName[128]{};
    if (::openpty(&m_masterFd, &m_slaveFd, slaveName, nullptr, nullptr) != 0)
    {
        return false;
    }
    m_slavePath = slaveName;

    struct termios tio{};
    if (::tcgetattr(m_masterFd, &tio) != 0)
    {
        return false;
    }
    ::cfmakeraw(&tio);
    return ::tcsetattr(m_masterFd, TCSANOW, &tio) == 0;
}

const std::string &
PseudoTerminal::slavePath() const
{
    return m_slavePath;
}

void
PseudoTerminal::closeSlave()
{
    if (m_slaveFd >= 0)
    {
        (void)::close(m_slaveFd);
        m_slaveFd = -1;
    }
}

void
PseudoTerminal::closeMaster()
{
    if (m_masterFd >= 0)
    {
        (void)::close(m_masterFd);
        m_masterFd = -1;
    }
}

bool
PseudoTerminal::writeMaster
(
    std::span<const uint8_t> data
) const
{
    return ::write(m_masterFd, data.data(), data.size()) ==
           static_cast<ssize_t>(data.size());
}

std::vector<uint8_t>
PseudoTerminal::readMaster
(
    size_t                    targetSize,
    std::chrono::milliseconds timeout
) const
{
    using namespace std::chrono_literals;

    std::vector<uint8_t> result;
    const auto           deadline = std::chrono::steady_clock::now() + timeout;
    const int            flags    = ::fcntl(m_masterFd, F_GETFL, 0);
    const int            nonBlock = static_cast<int>(
        static_cast<unsigned int>(flags) | static_cast<unsigned int>(O_NONBLOCK)
    );
    (void)::fcntl(m_masterFd, F_SETFL, nonBlock);

    while ((result.size() < targetSize) &&
           (std::chrono::steady_clock::now() < deadline))
    {
        uint8_t       tmp[64]{};
        const ssize_t n = ::read(m_masterFd, tmp, sizeof(tmp));
        if (n > 0)
        {
            result.insert(result.end(), tmp, tmp + n);
        }
        else
        {
            std::this_thread::sleep_for(5ms);
        }
    }
    return result;
}

} // namespace vmxdeck::test_support
