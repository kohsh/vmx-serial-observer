/**
 * @file VmxBridgeOwnerLink.cpp
 * @brief `vmxdeck::server::VmxBridge::OwnerLink` implementation.
 */

/* ==== Application Includes ================================================ */
#include "VmxBridgeOwnerLink.h"

namespace vmxdeck::server
{

/* ==== Private Data ======================================================== */

namespace
{

/** @brief How many OwnerLink::call()s this thread is inside. */
thread_local size_t callDepthOnThread = 0U;

} // namespace

/* ==== Public Function Implementations ===================================== */

VmxBridge::OwnerLink::OwnerLink
(
    VmxBridge *pOwner
)
: m_pOwner(pOwner)
{
}

void
VmxBridge::OwnerLink::cut()
{
    std::unique_lock<std::mutex> lock(m_mutex);
    m_pOwner                 = nullptr;
    const size_t ownInFlight = callDepthOnThread;
    m_idleCv.wait(
        lock, [this, ownInFlight] { return m_inFlight <= ownInFlight; }
    );
}

/* ==== Private Function Implementations ==================================== */

VmxBridge *
VmxBridge::OwnerLink::enter()
{
    const std::scoped_lock lock(m_mutex);
    if (m_pOwner == nullptr)
    {
        return nullptr;
    }
    ++m_inFlight;
    ++callDepthOnThread;
    return m_pOwner;
}

void
VmxBridge::OwnerLink::leave()
{
    --callDepthOnThread;
    // Notify while holding the lock, so cut() (and the bridge's destruction
    // after it) can't go ahead until this call is done with the link.
    const std::scoped_lock lock(m_mutex);
    --m_inFlight;
    m_idleCv.notify_all();
}

} // namespace vmxdeck::server
