/**
 * @file VmxBridgeOwnerLink.h
 * @ingroup vmxdeck_server
 * @brief `vmxdeck::server::VmxBridge::OwnerLink` (private to `vmxdeck::server_core`).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server/VmxBridge.h>

/* ==== Standard Library Includes =========================================== */
#include <condition_variable>
#include <cstddef>
#include <mutex>

namespace vmxdeck::server
{

/**
 * @brief The observers' way back to their `VmxBridge`, which they share and
 *        which can outlive it.
 *
 * vmx delivers notifications on its own dispatcher thread, and may still run
 * one that was queued before `VmxBridge::stop()` removed the observer. So an
 * observer must not hold a plain `VmxBridge *`: it reaches the bridge through
 * call(), and `VmxBridge::stop()` calls cut(), after which call() does
 * nothing, and which returns only once the calls in progress have finished.
 *
 * A nested class so its callers may reach `VmxBridge`'s private handlers.
 */
class VmxBridge::OwnerLink
{
  public:
    /**
     * @brief Links to @p pOwner until cut().
     *
     * @param pOwner The bridge; it must stay alive until cut() returns.
     */
    explicit OwnerLink(VmxBridge *pOwner);

    /**
     * @brief Runs @p fn on the bridge, unless the link is cut.
     *
     * @tparam Fn A callable taking `VmxBridge &`.
     * @param  fn The call to make.
     */
    template <typename Fn>
    void call(
        Fn &&fn
    )
    {
        VmxBridge *pOwner = enter();
        if (pOwner == nullptr)
        {
            return;
        }
        try
        {
            fn(*pOwner);
        }
        catch (...)
        {
            leave();
            throw;
        }
        leave();
    }

    /**
     * @brief Ends the link: later call()s do nothing. Waits for the calls in
     *        progress on other threads (a call this thread is inside, if
     *        any, is not waited for: it would wait on itself).
     */
    void cut();

  private:
    /**
     * @brief Counts a call in, unless the link is cut.
     *
     * @return The bridge, or `nullptr` once cut.
     */
    VmxBridge *enter();

    /** @brief Counts a call out, and wakes cut(). */
    void leave();

    std::mutex              m_mutex;  /**< Guards the members below. */
    std::condition_variable m_idleCv; /**< Signalled when m_inFlight drops. */
    VmxBridge              *m_pOwner; /**< The bridge, or `nullptr` once cut. */
    size_t m_inFlight = 0U;           /**< call()s running on any thread. */
};

} // namespace vmxdeck::server
