/**
 * @file PseudoTerminal_unsupported.cpp
 * @brief `PseudoTerminal` stub for platforms without a PTY implementation;
 *        tests that need one skip themselves.
 */

/* ==== Application Includes ================================================ */
#include "PseudoTerminal.h"

namespace vmxdeck::test_support
{

/* ==== Public Function Implementations ===================================== */

// These stubs don't touch the object, but they implement members that the
// real implementations need, so they can't be made static.
// NOLINTBEGIN(readability-convert-member-functions-to-static)

bool
PseudoTerminal::isSupported()
{
    return false;
}

PseudoTerminal::~PseudoTerminal() = default;

bool
PseudoTerminal::open()
{
    return false;
}

const std::string &
PseudoTerminal::slavePath() const
{
    return m_slavePath;
}

void
PseudoTerminal::closeSlave()
{
}

void
PseudoTerminal::closeMaster()
{
}

bool
PseudoTerminal::writeMaster
(
    std::span<const uint8_t> /*data*/
) const
{
    return false;
}

std::vector<uint8_t>
PseudoTerminal::readMaster
(
    size_t /*targetSize*/,
    std::chrono::milliseconds /*timeout*/
) const
{
    return {};
}

// NOLINTEND(readability-convert-member-functions-to-static)

} // namespace vmxdeck::test_support
