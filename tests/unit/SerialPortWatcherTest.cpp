/**
 * @file SerialPortWatcherTest.cpp
 * @brief Unit tests for `vmxdeck::server_transport::SerialPortWatcher`.
 */

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/server_transport/SerialPortWatcher.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using vmxdeck::server_transport::SerialMatchCriteria;
using vmxdeck::server_transport::SerialPortInfo;
using vmxdeck::server_transport::SerialPortWatcher;

/* ==== Internal Types ====================================================== */

/** @brief A port list the test plugs devices into and out of. */
class FakePorts
{
  public:
    void set(
        std::vector<SerialPortInfo> ports
    )
    {
        const std::scoped_lock lock(m_mutex);
        m_ports = std::move(ports);
    }

    std::vector<SerialPortInfo> list()
    {
        const std::scoped_lock lock(m_mutex);
        return m_ports;
    }

  private:
    std::mutex                  m_mutex;
    std::vector<SerialPortInfo> m_ports;
};

/** @brief Records the watcher's reports as `+path` / `-path`. */
class ReportLog
{
  public:
    SerialPortWatcher::Callbacks callbacks()
    {
        return {
            .onPortAdded = [this](const SerialPortInfo &info)
            { record("+" + info.port); },
            .onPortRemoved = [this](const SerialPortInfo &info)
            { record("-" + info.port); },
        };
    }

    /** @brief Waits for @p count reports in total, then returns them all. */
    std::vector<std::string> waitFor(
        size_t                    count,
        std::chrono::milliseconds timeout = 2s
    )
    {
        std::unique_lock lock(m_mutex);
        (void)m_cv.wait_for(
            lock, timeout, [this, count] { return m_reports.size() >= count; }
        );
        return m_reports;
    }

  private:
    void record(
        std::string report
    )
    {
        {
            const std::scoped_lock lock(m_mutex);
            m_reports.push_back(std::move(report));
        }
        m_cv.notify_all();
    }

    std::mutex               m_mutex;
    std::condition_variable  m_cv;
    std::vector<std::string> m_reports;
};

/* ==== Forward Declarations ================================================ */

SerialPortInfo      vmxDeckPort(const std::string &path);
SerialPortInfo      otherPort(const std::string &path);
SerialMatchCriteria vmxDeckCriteria();

/* ==== Static Function Implementations ===================================== */

/** @brief A port that identifies itself as a VMX Deck device. */
SerialPortInfo
vmxDeckPort
(
    const std::string &path
)
{
    return {
        .port         = path,
        .vid          = 0x1209U,
        .pid          = 0x0001U,
        .manufacturer = "VMX Deck",
        .product      = "VMX Deck Audio Controller",
        .serialNumber = "VXD-" + path,
    };
}

/** @brief A port that belongs to something else. */
SerialPortInfo
otherPort
(
    const std::string &path
)
{
    return {
        .port         = path,
        .manufacturer = {},
        .product      = "Bluetooth-Incoming-Port",
        .serialNumber = {},
    };
}

SerialMatchCriteria
vmxDeckCriteria()
{
    return {
        .manufacturer = "VMX Deck",
        .product      = "VMX Deck Audio Controller",
        .serialPrefix = "VXD-",
    };
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    SerialPortWatcherTest,
    ReportsMatchingPortsComingAndGoing
)
{
    FakePorts fake;
    fake.set({vmxDeckPort("/dev/a"), otherPort("/dev/bt")});
    SerialPortWatcher watcher(
        {
            .criteria     = vmxDeckCriteria(),
            .fixedPort    = {},
            .pollInterval = 5ms,
            .enumerator   = [&fake] { return fake.list(); },
        }
    );
    ReportLog log;
    watcher.setCallbacks(log.callbacks());

    watcher.start();
    EXPECT_TRUE(watcher.isRunning());
    EXPECT_EQ(log.waitFor(1U, 0ms), (std::vector<std::string>{"+/dev/a"}))
        << "ports present at start are reported before start() returns";
    ASSERT_EQ(watcher.ports().size(), 1U);
    EXPECT_EQ(watcher.ports()[0].serialNumber, "VXD-/dev/a");

    // A second device arrives; the first stays.
    fake.set(
        {vmxDeckPort("/dev/a"), otherPort("/dev/bt"), vmxDeckPort("/dev/b")}
    );
    EXPECT_EQ(log.waitFor(2U).back(), "+/dev/b");
    EXPECT_EQ(watcher.ports().size(), 2U);

    // Unplug and replug.
    fake.set({vmxDeckPort("/dev/b")});
    EXPECT_EQ(log.waitFor(3U).back(), "-/dev/a");
    fake.set({vmxDeckPort("/dev/b"), vmxDeckPort("/dev/a")});
    EXPECT_EQ(log.waitFor(4U).back(), "+/dev/a");

    watcher.stop();
    EXPECT_FALSE(watcher.isRunning());
    EXPECT_TRUE(watcher.ports().empty());
    EXPECT_EQ(log.waitFor(5U, 30ms).size(), 4U)
        << "stop() does not report removals";
}

TEST(
    SerialPortWatcherTest,
    StartAgainReportsThePortsAfresh
)
{
    FakePorts fake;
    fake.set({vmxDeckPort("/dev/a")});
    SerialPortWatcher watcher(
        {
            .criteria     = vmxDeckCriteria(),
            .fixedPort    = {},
            .pollInterval = 5ms,
            .enumerator   = [&fake] { return fake.list(); },
        }
    );
    ReportLog log;
    watcher.setCallbacks(log.callbacks());

    watcher.start();
    watcher.start(); // no-op while running
    watcher.stop();
    watcher.stop(); // idempotent
    watcher.start();
    EXPECT_EQ(
        log.waitFor(2U, 0ms), (std::vector<std::string>{"+/dev/a", "+/dev/a"})
    );
    watcher.stop();
}

TEST(
    SerialPortWatcherTest,
    AFixedPortIsPresentWhileRunning
)
{
    SerialPortWatcher watcher(
        {
            .criteria   = {},
            .fixedPort  = "/dev/ttys042",
            .enumerator = {},
        }
    );
    ReportLog log;
    watcher.setCallbacks(log.callbacks());
    watcher.start();
    EXPECT_EQ(
        log.waitFor(1U, 0ms), (std::vector<std::string>{"+/dev/ttys042"})
    );
    ASSERT_EQ(watcher.ports().size(), 1U);
    EXPECT_EQ(watcher.ports()[0].port, "/dev/ttys042");
    watcher.stop();
    EXPECT_TRUE(watcher.ports().empty());
}

TEST(
    SerialPortWatcherTest,
    NoMatchingPortsReportsNothing
)
{
    SerialPortWatcher watcher(
        {
            .criteria     = vmxDeckCriteria(),
            .fixedPort    = {},
            .pollInterval = 5ms,
            .enumerator   = []
            { return std::vector<SerialPortInfo>{otherPort("/dev/bt")}; },
        }
    );
    ReportLog log;
    watcher.setCallbacks(log.callbacks());
    watcher.start();
    EXPECT_TRUE(log.waitFor(1U, 30ms).empty());
    EXPECT_TRUE(watcher.ports().empty());
}
