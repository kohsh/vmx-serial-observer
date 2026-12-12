/**
 * @file ClientDriversTest.cpp
 * @brief Unit tests for portable client_drivers (LED, backlight, encoder,
 *        ST7789, UART, USB CDC-ACM).
 */

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vso/drivers/backlight.h>
#include <vso/drivers/encoder.h>
#include <vso/drivers/led.h>
#include <vso/drivers/serial_uart.h>
#include <vso/drivers/serial_usb.h>
#include <vso/drivers/st7789.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

/* ==== Internal Types ====================================================== */

namespace
{

struct FakeOs
{
    bool         bSchedulerRunning = false;
    uint32_t     totalDelayMs      = 0U;
    int          criticalDepth     = 0;
    int          semCount          = 0;
    int          mutexLocks        = 0;
    int          mutexUnlocks      = 0;
    int          taskNotifies      = 0;
    vsoOsTask_t *pLastNotified     = nullptr;
    int          semsCreated       = 0;
    int          mutexesCreated    = 0;
    int          semToken          = 101;
    int          mutexToken        = 202;

    std::function<void()> onSemTake;

    static vsoOsSem_t *semCreateBinary(
        void *pCtx
    )
    {
        auto *pSelf = static_cast<FakeOs *>(pCtx);
        pSelf->semsCreated++;
        return reinterpret_cast<vsoOsSem_t *>(&pSelf->semToken);
    }

    static vsoOsMutex_t *mutexCreate(
        void *pCtx
    )
    {
        auto *pSelf = static_cast<FakeOs *>(pCtx);
        pSelf->mutexesCreated++;
        return reinterpret_cast<vsoOsMutex_t *>(&pSelf->mutexToken);
    }

    static void delayMs(
        void    *pCtx,
        uint32_t ms
    )
    {
        static_cast<FakeOs *>(pCtx)->totalDelayMs += ms;
    }

    static bool isSchedulerRunning(
        void *pCtx
    )
    {
        return static_cast<FakeOs *>(pCtx)->bSchedulerRunning;
    }

    static void enterCritical(
        void *pCtx
    )
    {
        static_cast<FakeOs *>(pCtx)->criticalDepth++;
    }

    static void exitCritical(
        void *pCtx
    )
    {
        static_cast<FakeOs *>(pCtx)->criticalDepth--;
    }

    static bool semTake(
        void       *pCtx,
        vsoOsSem_t *pSem,
        uint32_t    timeoutMs
    )
    {
        (void)pSem;
        auto *pSelf = static_cast<FakeOs *>(pCtx);
        if (pSelf->semCount == 0 && timeoutMs > 0U && pSelf->onSemTake)
        {
            pSelf->onSemTake();
        }
        if (pSelf->semCount > 0)
        {
            pSelf->semCount--;
            return true;
        }
        return false;
    }

    static void semGive(
        void       *pCtx,
        vsoOsSem_t *pSem
    )
    {
        (void)pSem;
        static_cast<FakeOs *>(pCtx)->semCount++;
    }

    static void semGiveFromIsr(
        void       *pCtx,
        vsoOsSem_t *pSem
    )
    {
        (void)pSem;
        static_cast<FakeOs *>(pCtx)->semCount++;
    }

    static bool mutexLock(
        void         *pCtx,
        vsoOsMutex_t *pMutex,
        uint32_t      timeoutMs
    )
    {
        (void)pMutex;
        (void)timeoutMs;
        static_cast<FakeOs *>(pCtx)->mutexLocks++;
        return true;
    }

    static void mutexUnlock(
        void         *pCtx,
        vsoOsMutex_t *pMutex
    )
    {
        (void)pMutex;
        static_cast<FakeOs *>(pCtx)->mutexUnlocks++;
    }

    static void notifyTaskFromIsr(
        void        *pCtx,
        vsoOsTask_t *pTask
    )
    {
        auto *pSelf = static_cast<FakeOs *>(pCtx);
        pSelf->taskNotifies++;
        pSelf->pLastNotified = pTask;
    }

    vsoOs_t asOs()
    {
        static const vsoOsOps_t kOps = {
            .isSchedulerRunning    = &FakeOs::isSchedulerRunning,
            .startScheduler        = nullptr,
            .nowMs                 = nullptr,
            .delayMs               = &FakeOs::delayMs,
            .delayUntilMs          = nullptr,
            .enterCritical         = &FakeOs::enterCritical,
            .exitCritical          = &FakeOs::exitCritical,
            .semCreateBinary       = &FakeOs::semCreateBinary,
            .semTake               = &FakeOs::semTake,
            .semGive               = &FakeOs::semGive,
            .semGiveFromIsr        = &FakeOs::semGiveFromIsr,
            .mutexCreate           = &FakeOs::mutexCreate,
            .mutexLock             = &FakeOs::mutexLock,
            .mutexUnlock           = &FakeOs::mutexUnlock,
            .queueCreate           = nullptr,
            .queueSend             = nullptr,
            .queueReceive          = nullptr,
            .taskCreate            = nullptr,
            .taskCurrent           = nullptr,
            .taskNotifyTake        = nullptr,
            .taskNotifyGive        = nullptr,
            .taskNotifyGiveFromIsr = &FakeOs::notifyTaskFromIsr,
            .getHeapStats          = nullptr,
            .getTaskStackHwm       = nullptr,
        };
        return vsoOs_t{.pOps = &kOps, .pCtx = this};
    }
};

struct FakeGpio
{
    bool              bLevel = true;
    std::vector<bool> writes;

    static bool readPin(
        void *pCtx
    )
    {
        return static_cast<FakeGpio *>(pCtx)->bLevel;
    }

    static void writePin(
        void *pCtx,
        bool  bHigh
    )
    {
        auto *pSelf   = static_cast<FakeGpio *>(pCtx);
        pSelf->bLevel = bHigh;
        pSelf->writes.push_back(bHigh);
    }

    vsoHalGpio_t asHal()
    {
        static const vsoHalGpioOps_t kOps = {
            .read  = &FakeGpio::readPin,
            .write = &FakeGpio::writePin,
        };
        return vsoHalGpio_t{.pOps = &kOps, .pCtx = this};
    }
};

struct FakePwm
{
    bool     bStarted     = false;
    bool     bStartResult = true;
    uint32_t lastCompare  = 0U;
    int      setCalls     = 0;

    static bool start(
        void *pCtx
    )
    {
        auto *pSelf     = static_cast<FakePwm *>(pCtx);
        pSelf->bStarted = pSelf->bStartResult;
        return pSelf->bStartResult;
    }

    static void setCompare(
        void    *pCtx,
        uint32_t cmp
    )
    {
        auto *pSelf        = static_cast<FakePwm *>(pCtx);
        pSelf->lastCompare = cmp;
        pSelf->setCalls++;
    }

    vsoHalPwm_t asHal()
    {
        static const vsoHalPwmOps_t kOps = {
            .start      = &FakePwm::start,
            .setCompare = &FakePwm::setCompare,
        };
        return vsoHalPwm_t{.pOps = &kOps, .pCtx = this};
    }
};

struct FakeQuadTimer
{
    bool     bStarted = false;
    uint16_t count    = 0U;

    static bool start(
        void *pCtx
    )
    {
        static_cast<FakeQuadTimer *>(pCtx)->bStarted = true;
        return true;
    }

    static uint16_t getCount(
        void *pCtx
    )
    {
        return static_cast<FakeQuadTimer *>(pCtx)->count;
    }

    static void setCount(
        void    *pCtx,
        uint16_t c
    )
    {
        static_cast<FakeQuadTimer *>(pCtx)->count = c;
    }

    vsoHalQuadTimer_t asHal()
    {
        static const vsoHalQuadTimerOps_t kOps = {
            .start    = &FakeQuadTimer::start,
            .getCount = &FakeQuadTimer::getCount,
            .setCount = &FakeQuadTimer::setCount,
        };
        return vsoHalQuadTimer_t{.pOps = &kOps, .pCtx = this};
    }
};

struct FakeSpiTx
{
    bool                 bDcIsData = false;
    bool                 bCsWasLow = false;
    bool                 bViaDma   = false;
    std::vector<uint8_t> bytes;
};

struct FakeSpi
{
    FakeGpio              *pCs    = nullptr;
    FakeGpio              *pDc    = nullptr;
    bool                   bDmaOk = true;
    std::vector<FakeSpiTx> transfers;

    static bool transmit(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len,
        uint32_t       timeoutMs
    )
    {
        (void)timeoutMs;
        auto *pSelf = static_cast<FakeSpi *>(pCtx);
        pSelf->transfers.push_back(
            FakeSpiTx{
                .bDcIsData =
                    (pSelf->pDc != nullptr) ? pSelf->pDc->bLevel : true,
                .bCsWasLow =
                    (pSelf->pCs != nullptr) ? (!pSelf->pCs->bLevel) : false,
                .bViaDma = false,
                .bytes   = std::vector<uint8_t>(pData, pData + len),
            }
        );
        return true;
    }

    static bool transmitDma(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len
    )
    {
        auto *pSelf = static_cast<FakeSpi *>(pCtx);
        if (!pSelf->bDmaOk)
        {
            return false;
        }
        pSelf->transfers.push_back(
            FakeSpiTx{
                .bDcIsData =
                    (pSelf->pDc != nullptr) ? pSelf->pDc->bLevel : true,
                .bCsWasLow =
                    (pSelf->pCs != nullptr) ? (!pSelf->pCs->bLevel) : false,
                .bViaDma = true,
                .bytes   = std::vector<uint8_t>(pData, pData + len),
            }
        );
        return true;
    }

    vsoHalSpi_t asHal()
    {
        static const vsoHalSpiOps_t kOps = {
            .transmit    = &FakeSpi::transmit,
            .transmitDma = &FakeSpi::transmitDma,
        };
        return vsoHalSpi_t{.pOps = &kOps, .pCtx = this};
    }
};

struct FakeUart
{
    bool                 bRxIrqEnabled = false;
    bool                 bTxIrqEnabled = false;
    std::vector<uint8_t> blockingTx;
    std::vector<uint8_t> isrTx;

    static bool enableRxIrq(
        void *pCtx
    )
    {
        static_cast<FakeUart *>(pCtx)->bRxIrqEnabled = true;
        return true;
    }

    static void setTxIrq(
        void *pCtx,
        bool  bEnable
    )
    {
        static_cast<FakeUart *>(pCtx)->bTxIrqEnabled = bEnable;
    }

    static bool transmitBlocking(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len,
        uint32_t       timeoutMs
    )
    {
        (void)timeoutMs;
        auto *pSelf = static_cast<FakeUart *>(pCtx);
        pSelf->blockingTx.insert(pSelf->blockingTx.end(), pData, pData + len);
        return true;
    }

    static void writeByteIsr(
        void   *pCtx,
        uint8_t byte
    )
    {
        static_cast<FakeUart *>(pCtx)->isrTx.push_back(byte);
    }

    vsoHalUart_t asHal()
    {
        static const vsoHalUartOps_t kOps = {
            .enableRxIrq      = &FakeUart::enableRxIrq,
            .setTxIrq         = &FakeUart::setTxIrq,
            .transmitBlocking = &FakeUart::transmitBlocking,
            .writeByteIsr     = &FakeUart::writeByteIsr,
        };
        return vsoHalUart_t{.pOps = &kOps, .pCtx = this};
    }
};

struct FakeUsbTx
{
    uint8_t              epAddr = 0U;
    std::vector<uint8_t> data;
};

struct FakeUsbPcd
{
    bool                   bPresent = true;
    bool                   bStarted = false;
    uint8_t                address  = 0U;
    uint32_t               uid[3]   = {0x11223344U, 0x55667788U, 0x99AABBCCU};
    std::vector<uint8_t>   openedEps;
    std::vector<uint8_t>   flushedEps;
    std::vector<uint8_t>   stalledEps;
    std::vector<FakeUsbTx> txLog;
    uint8_t               *pArmedRxBuf    = nullptr;
    uint32_t               armedRxMax     = 0U;
    uint32_t               lastRxCount    = 0U;
    uint8_t               *pEp0RxBuf      = nullptr;
    uint32_t               ep0RxMax       = 0U;
    uint32_t               ep0LastRxCount = 0U;

    static bool isPresent(
        void *pCtx
    )
    {
        return static_cast<FakeUsbPcd *>(pCtx)->bPresent;
    }

    static bool start(
        void *pCtx
    )
    {
        static_cast<FakeUsbPcd *>(pCtx)->bStarted = true;
        return true;
    }

    static void setAddress(
        void   *pCtx,
        uint8_t addr
    )
    {
        static_cast<FakeUsbPcd *>(pCtx)->address = addr;
    }

    static void epOpen(
        void          *pCtx,
        uint8_t        ep,
        uint16_t       maxPkt,
        vsoUsbEpType_t type
    )
    {
        (void)maxPkt;
        (void)type;
        static_cast<FakeUsbPcd *>(pCtx)->openedEps.push_back(ep);
    }

    static void epClose(
        void   *pCtx,
        uint8_t ep
    )
    {
        (void)pCtx;
        (void)ep;
    }

    static void epFlush(
        void   *pCtx,
        uint8_t ep
    )
    {
        static_cast<FakeUsbPcd *>(pCtx)->flushedEps.push_back(ep);
    }

    static void epSetStall(
        void   *pCtx,
        uint8_t ep
    )
    {
        static_cast<FakeUsbPcd *>(pCtx)->stalledEps.push_back(ep);
    }

    static void epClrStall(
        void   *pCtx,
        uint8_t ep
    )
    {
        (void)pCtx;
        (void)ep;
    }

    static bool epTransmit(
        void          *pCtx,
        uint8_t        ep,
        const uint8_t *pBuf,
        uint32_t       len
    )
    {
        auto                *pSelf = static_cast<FakeUsbPcd *>(pCtx);
        std::vector<uint8_t> payload;
        if (pBuf != nullptr && len > 0U)
        {
            payload.assign(pBuf, pBuf + len);
        }
        pSelf->txLog.push_back(
            FakeUsbTx{.epAddr = ep, .data = std::move(payload)}
        );
        return true;
    }

    static bool epReceive(
        void    *pCtx,
        uint8_t  ep,
        uint8_t *pBuf,
        uint32_t len
    )
    {
        auto *pSelf = static_cast<FakeUsbPcd *>(pCtx);
        if (ep == 0x01U)
        {
            pSelf->pArmedRxBuf = pBuf;
            pSelf->armedRxMax  = len;
        }
        else if (ep == 0x00U)
        {
            pSelf->pEp0RxBuf = pBuf;
            pSelf->ep0RxMax  = len;
        }
        return true;
    }

    static uint32_t epGetRxCount(
        void   *pCtx,
        uint8_t ep
    )
    {
        const auto *pSelf = static_cast<const FakeUsbPcd *>(pCtx);
        if (ep == 0x00U)
        {
            return pSelf->ep0LastRxCount;
        }
        return pSelf->lastRxCount;
    }

    static void getDeviceUid(
        void    *pCtx,
        uint32_t uidOut[3]
    )
    {
        const auto *pSelf = static_cast<const FakeUsbPcd *>(pCtx);
        uidOut[0]         = pSelf->uid[0];
        uidOut[1]         = pSelf->uid[1];
        uidOut[2]         = pSelf->uid[2];
    }

    vsoHalUsbPcd_t asHal()
    {
        static const vsoHalUsbPcdOps_t kOps = {
            .isHwPresent  = &FakeUsbPcd::isPresent,
            .start        = &FakeUsbPcd::start,
            .setAddress   = &FakeUsbPcd::setAddress,
            .epOpen       = &FakeUsbPcd::epOpen,
            .epClose      = &FakeUsbPcd::epClose,
            .epFlush      = &FakeUsbPcd::epFlush,
            .epSetStall   = &FakeUsbPcd::epSetStall,
            .epClrStall   = &FakeUsbPcd::epClrStall,
            .epTransmit   = &FakeUsbPcd::epTransmit,
            .epReceive    = &FakeUsbPcd::epReceive,
            .epGetRxCount = &FakeUsbPcd::epGetRxCount,
            .getDeviceUid = &FakeUsbPcd::getDeviceUid,
        };
        return vsoHalUsbPcd_t{.pOps = &kOps, .pCtx = this};
    }
};

/**
 * @brief An enum value that is none of its enumerators, to check that a
 *        driver rejects it.
 *
 * @tparam Enum  The enum type.
 * @param  value The out-of-range value.
 * @return @p value as @p Enum.
 */
template <typename Enum>
Enum
outOfRange
(
    int value
)
{
    // Out of range on purpose: that is what the callers test.
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
    return static_cast<Enum>(value);
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    ClientDriversTest,
    LedActiveHighAndActiveLowPolarity
)
{
    FakeGpio pinLow;
    FakeGpio pinHigh;

    vsoLedDev_t ledLow{};
    vsoLedDev_t ledHigh{};

    const vsoLedConfig_t cfgLow = {
        .pGpioCfg   = nullptr,
        .gpio       = pinLow.asHal(),
        .bActiveLow = true,
        .bInitialOn = false,
    };
    const vsoLedConfig_t cfgHigh = {
        .pGpioCfg   = nullptr,
        .gpio       = pinHigh.asHal(),
        .bActiveLow = false,
        .bInitialOn = true,
    };

    ASSERT_TRUE(vsoLedInit(&ledLow, &cfgLow));
    ASSERT_TRUE(vsoLedInit(&ledHigh, &cfgHigh));

    EXPECT_FALSE(vsoLedGet(&ledLow));
    EXPECT_TRUE(pinLow.bLevel); // active-low OFF -> HIGH
    EXPECT_TRUE(vsoLedGet(&ledHigh));
    EXPECT_TRUE(pinHigh.bLevel); // active-high ON -> HIGH

    vsoLedSet(&ledLow, true);
    EXPECT_TRUE(vsoLedGet(&ledLow));
    EXPECT_FALSE(pinLow.bLevel); // active-low ON -> LOW

    vsoLedSet(&ledHigh, false);
    EXPECT_FALSE(vsoLedGet(&ledHigh));
    EXPECT_FALSE(pinHigh.bLevel); // active-high OFF -> LOW
}

TEST(
    ClientDriversTest,
    BacklightScalingClampingAndMultipleInstances
)
{
    FakePwm pwmA;
    FakePwm pwmB;

    vsoBacklightDev_t devA{};
    vsoBacklightDev_t devB{};

    const vsoBacklightConfig_t cfgA = {
        .pPwmCfg    = nullptr,
        .pwm        = pwmA.asHal(),
        .maxCompare = 1000U,
        .initialPct = 150U,
        .bActiveLow = false,
    };
    const vsoBacklightConfig_t cfgB = {
        .pPwmCfg    = nullptr,
        .pwm        = pwmB.asHal(),
        .maxCompare = 100U,
        .initialPct = 25U,
        .bActiveLow = true,
    };

    ASSERT_TRUE(vsoBacklightInit(&devA, &cfgA));
    ASSERT_TRUE(vsoBacklightInit(&devB, &cfgB));

    EXPECT_TRUE(pwmA.bStarted);
    EXPECT_EQ(vsoBacklightGet(&devA), 100U);
    EXPECT_EQ(pwmA.lastCompare, 1000U);

    EXPECT_TRUE(pwmB.bStarted);
    EXPECT_EQ(vsoBacklightGet(&devB), 25U);
    EXPECT_EQ(pwmB.lastCompare, 75U); // active-low inversion

    vsoBacklightSet(&devA, 40U);
    EXPECT_EQ(vsoBacklightGet(&devA), 40U);
    EXPECT_EQ(pwmA.lastCompare, 400U);
    EXPECT_EQ(pwmB.lastCompare, 75U); // untouched
}

TEST(
    ClientDriversTest,
    EncoderDetentsWraparoundDebounceAndLongPress
)
{
    FakeQuadTimer timNav;
    FakeGpio      swNav;
    swNav.bLevel = true; // idle HIGH (active-low)

    vsoEncoderDev_t          encNav{};
    const vsoEncoderConfig_t cfg = {
        .pTimerCfg        = nullptr,
        .pButtonCfg       = nullptr,
        .timer            = timNav.asHal(),
        .button           = swNav.asHal(),
        .countsPerDetent  = 4,
        .debounceMs       = 20U,
        .longPressMs      = 700U,
        .bButtonActiveLow = true,
        .bEnableLongPress = true,
    };
    ASSERT_TRUE(vsoEncoderInit(&encNav, &cfg));
    EXPECT_TRUE(timNav.bStarted);

    vsoEncoderEvent_t ev[4]{};

    // Partial counts (+2) do not fire a detent yet; next +2 emits +1 detent.
    timNav.count = 2U;
    EXPECT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 0U);
    timNav.count = 4U;
    ASSERT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 1U);
    EXPECT_EQ(ev[0].kind, VSO_ENCODER_EVENT_ROTATE);
    EXPECT_EQ(ev[0].delta, 1);

    // Counter wraparound backward across 0 -> 0xFFFC (-8 counts = -2 detents).
    timNav.count = 0xFFFCU;
    ASSERT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 1U);
    EXPECT_EQ(ev[0].kind, VSO_ENCODER_EVENT_ROTATE);
    EXPECT_EQ(ev[0].delta, -2);

    // Short glitch (< 20 ms) is ignored by debouncer.
    swNav.bLevel = false;
    EXPECT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 0U);
    swNav.bLevel = true;
    EXPECT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 0U);

    // Stable press + release emits short press once.
    swNav.bLevel = false;
    EXPECT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 0U);
    EXPECT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 0U);
    EXPECT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 0U);
    swNav.bLevel = true;
    EXPECT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 0U);
    EXPECT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 0U);
    ASSERT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 1U);
    EXPECT_EQ(ev[0].kind, VSO_ENCODER_EVENT_SHORT_PRESS);

    // Long press (>= 700 ms) emits LONG_PRESS and suppresses short press.
    swNav.bLevel = false;
    EXPECT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 0U); // edge
    EXPECT_EQ(vsoEncoderPoll(&encNav, 20U, ev, 4U), 0U); // becomes stable
    ASSERT_EQ(vsoEncoderPoll(&encNav, 700U, ev, 4U), 1U);
    EXPECT_EQ(ev[0].kind, VSO_ENCODER_EVENT_LONG_PRESS);

    swNav.bLevel = true;
    EXPECT_EQ(vsoEncoderPoll(&encNav, 10U, ev, 4U), 0U);
    EXPECT_EQ(vsoEncoderPoll(&encNav, 20U, ev, 4U), 0U);
}

TEST(
    ClientDriversTest,
    St7789InitSequenceByteSwapAndDmaLifecycle
)
{
    FakeGpio cs;
    FakeGpio dc;
    FakeGpio rst;
    FakeSpi  spi{.pCs = &cs, .pDc = &dc, .bDmaOk = true, .transfers = {}};
    FakeOs   os;
    os.bSchedulerRunning = true;
    int   fakeSemToken   = 1;
    auto *pFakeSem       = reinterpret_cast<vsoOsSem_t *>(&fakeSemToken);

    vsoSt7789Dev_t          lcd{};
    const vsoSt7789Config_t cfg = {
        .pSpiCfg     = nullptr,
        .pCsCfg      = nullptr,
        .pDcCfg      = nullptr,
        .pRstCfg     = nullptr,
        .spi         = spi.asHal(),
        .cs          = cs.asHal(),
        .dc          = dc.asHal(),
        .rst         = rst.asHal(),
        .os          = os.asOs(),
        .pDmaDoneSem = pFakeSem,
        .orientation = VSO_DISPLAY_ORIENTATION_LANDSCAPE_INVERTED,
        .pixelFormat = VSO_DISPLAY_PIXEL_FORMAT_RGB565,
    };

    ASSERT_TRUE(vsoSt7789Init(&lcd, &cfg));
    EXPECT_GT(os.totalDelayMs, 300U);
    EXPECT_TRUE(rst.bLevel);
    EXPECT_TRUE(cs.bLevel);
    ASSERT_GE(spi.transfers.size(), 9U);
    EXPECT_EQ(spi.transfers[0].bytes, std::vector<uint8_t>({0x01U})); // SWRESET
    EXPECT_EQ(spi.transfers[1].bytes, std::vector<uint8_t>({0x11U})); // SLPOUT
    EXPECT_EQ(spi.transfers[2].bytes, std::vector<uint8_t>({0x3AU})); // COLMOD
    EXPECT_EQ(spi.transfers[3].bytes, std::vector<uint8_t>({0x55U}));
    EXPECT_EQ(spi.transfers[4].bytes, std::vector<uint8_t>({0x36U})); // MADCTL
    EXPECT_EQ(spi.transfers[5].bytes, std::vector<uint8_t>({0xA0U}));

    spi.transfers.clear();
    uint16_t pixels[3] = {0x1234U, 0xABCDU, 0xF800U};
    vsoSt7789FlushRect(&lcd, 0U, 0U, 2U, 0U, pixels);

    // Verify in-place byte-swap to big-endian SPI wire order and DMA.
    ASSERT_FALSE(spi.transfers.empty());
    const auto &last = spi.transfers.back();
    EXPECT_TRUE(last.bViaDma);
    EXPECT_TRUE(last.bDcIsData);
    EXPECT_TRUE(last.bCsWasLow);
    EXPECT_EQ(
        last.bytes,
        std::vector<uint8_t>({0x12U, 0x34U, 0xABU, 0xCDU, 0xF8U, 0x00U})
    );
    EXPECT_FALSE(cs.bLevel); // CS remains LOW while DMA is in flight
    EXPECT_TRUE(lcd.bDmaBusy);

    // Simulated DMA TX-complete ISR releases CS and gives semaphore.
    vsoSt7789OnTxCpltIsr(&lcd);
    EXPECT_TRUE(cs.bLevel);
    EXPECT_FALSE(lcd.bDmaBusy);
    EXPECT_EQ(os.semCount, 1);
}

TEST(
    ClientDriversTest,
    St7789OrientationAndPixelFormatMapToRegisterBytes
)
{
    struct Case
    {
        vsoDisplayOrientation_t orientation;
        uint8_t                 madctl;
    };
    const Case cases[] = {
        {.orientation = VSO_DISPLAY_ORIENTATION_PORTRAIT, .madctl = 0x00U},
        {.orientation = VSO_DISPLAY_ORIENTATION_LANDSCAPE, .madctl = 0x60U},
        {
            .orientation = VSO_DISPLAY_ORIENTATION_PORTRAIT_INVERTED,
            .madctl      = 0xC0U,
        },
        {
            .orientation = VSO_DISPLAY_ORIENTATION_LANDSCAPE_INVERTED,
            .madctl      = 0xA0U,
        },
    };

    for (const Case &tc : cases)
    {
        SCOPED_TRACE(static_cast<int>(tc.orientation));
        FakeGpio cs;
        FakeGpio dc;
        FakeGpio rst;
        FakeSpi  spi{.pCs = &cs, .pDc = &dc, .bDmaOk = true, .transfers = {}};
        FakeOs   os;
        int      fakeSemToken = 1;

        vsoSt7789Dev_t          lcd{};
        const vsoSt7789Config_t cfg = {
            .pSpiCfg     = nullptr,
            .pCsCfg      = nullptr,
            .pDcCfg      = nullptr,
            .pRstCfg     = nullptr,
            .spi         = spi.asHal(),
            .cs          = cs.asHal(),
            .dc          = dc.asHal(),
            .rst         = rst.asHal(),
            .os          = os.asOs(),
            .pDmaDoneSem = reinterpret_cast<vsoOsSem_t *>(&fakeSemToken),
            .orientation = tc.orientation,
            .pixelFormat = VSO_DISPLAY_PIXEL_FORMAT_RGB565,
        };
        ASSERT_TRUE(vsoSt7789Init(&lcd, &cfg));
        ASSERT_GE(spi.transfers.size(), 6U);
        EXPECT_EQ(spi.transfers[2].bytes, std::vector<uint8_t>({0x3AU}));
        EXPECT_EQ(spi.transfers[3].bytes, std::vector<uint8_t>({0x55U}));
        EXPECT_EQ(spi.transfers[4].bytes, std::vector<uint8_t>({0x36U}));
        EXPECT_EQ(spi.transfers[5].bytes, std::vector<uint8_t>({tc.madctl}));
    }
}

TEST(
    ClientDriversTest,
    St7789InitRejectsMissingOrUnknownOrientationAndPixelFormat
)
{
    FakeGpio cs;
    FakeGpio dc;
    FakeGpio rst;
    FakeSpi  spi{.pCs = &cs, .pDc = &dc, .bDmaOk = true, .transfers = {}};
    FakeOs   os;

    const vsoSt7789Config_t validCfg = {
        .pSpiCfg     = nullptr,
        .pCsCfg      = nullptr,
        .pDcCfg      = nullptr,
        .pRstCfg     = nullptr,
        .spi         = spi.asHal(),
        .cs          = cs.asHal(),
        .dc          = dc.asHal(),
        .rst         = rst.asHal(),
        .os          = os.asOs(),
        .pDmaDoneSem = nullptr,
        .orientation = VSO_DISPLAY_ORIENTATION_LANDSCAPE,
        .pixelFormat = VSO_DISPLAY_PIXEL_FORMAT_RGB565,
    };

    vsoSt7789Config_t cfg = validCfg;
    cfg.orientation       = outOfRange<vsoDisplayOrientation_t>(0);
    vsoSt7789Dev_t lcd{};
    EXPECT_FALSE(vsoSt7789Init(&lcd, &cfg));

    cfg.orientation = outOfRange<vsoDisplayOrientation_t>(99);
    EXPECT_FALSE(vsoSt7789Init(&lcd, &cfg));

    cfg             = validCfg;
    cfg.pixelFormat = outOfRange<vsoDisplayPixelFormat_t>(0);
    EXPECT_FALSE(vsoSt7789Init(&lcd, &cfg));

    cfg.pixelFormat = outOfRange<vsoDisplayPixelFormat_t>(99);
    EXPECT_FALSE(vsoSt7789Init(&lcd, &cfg));

    EXPECT_TRUE(spi.transfers.empty());
    EXPECT_EQ(os.semsCreated, 0);
}

TEST(
    ClientDriversTest,
    SerialUartRingBufferAndInterruptTx
)
{
    FakeUart hw;
    FakeOs   os;
    int      fakeSemTok   = 1;
    int      fakeMutexTok = 2;
    int      fakeTaskTok  = 3;
    auto    *pFakeSem     = reinterpret_cast<vsoOsSem_t *>(&fakeSemTok);
    auto    *pFakeMutex   = reinterpret_cast<vsoOsMutex_t *>(&fakeMutexTok);
    auto    *pFakeTask    = reinterpret_cast<vsoOsTask_t *>(&fakeTaskTok);

    vsoSerialUartDev_t          dev{};
    const vsoSerialUartConfig_t cfg = {
        .pUartCfg      = nullptr,
        .uart          = hw.asHal(),
        .os            = os.asOs(),
        .pTxDoneSem    = pFakeSem,
        .pTxMutex      = pFakeMutex,
        .pRxNotifyTask = pFakeTask,
        .rxWakeByte    = 0x00U,
    };
    ASSERT_TRUE(vsoSerialUartInit(&dev, &cfg));
    EXPECT_TRUE(hw.bRxIrqEnabled);

    // Feed RX bytes ending with configured wake byte (0x00) -> task notifies.
    const uint8_t rxMsg[] = {0x11U, 0x22U, 0x33U, 0x00U};
    for (const uint8_t b : rxMsg)
    {
        vsoSerialUartOnRxByteIsr(&dev, b);
    }
    EXPECT_EQ(os.taskNotifies, 1);
    EXPECT_EQ(os.pLastNotified, pFakeTask);

    uint8_t out[8]{};
    EXPECT_EQ(vsoSerialUartRead(&dev, out, sizeof(out)), sizeof(rxMsg));
    EXPECT_EQ(std::memcmp(out, rxMsg, sizeof(rxMsg)), 0);

    // Early-boot polling write (scheduler not running).
    const uint8_t bootMsg[] = {'O', 'K'};
    ASSERT_TRUE(vsoSerialUartWrite(&dev, bootMsg, sizeof(bootMsg)));
    EXPECT_EQ(hw.blockingTx, std::vector<uint8_t>({'O', 'K'}));

    // Interrupt-driven TX once scheduler is running.
    os.bSchedulerRunning = true;
    os.onSemTake         = [&]
    {
        while (hw.bTxIrqEnabled)
        {
            vsoSerialUartOnTxEmptyIsr(&dev);
        }
    };
    const uint8_t irqMsg[] = {0xAAU, 0xBBU, 0xCCU};
    ASSERT_TRUE(vsoSerialUartWrite(&dev, irqMsg, sizeof(irqMsg)));
    EXPECT_FALSE(hw.bTxIrqEnabled);
    EXPECT_EQ(hw.isrTx, std::vector<uint8_t>({0xAAU, 0xBBU, 0xCCU}));
    EXPECT_EQ(os.mutexLocks, 1);
    EXPECT_EQ(os.mutexUnlocks, 1);
}

TEST(
    ClientDriversTest,
    SerialUsbAbsentHardwareReturnsFalseCleanly
)
{
    FakeUsbPcd pcd;
    pcd.bPresent = false;
    FakeOs os;

    vsoSerialUsbDev_t          dev{};
    const vsoSerialUsbConfig_t cfg = {
        .pPcdCfg       = nullptr,
        .pcd           = pcd.asHal(),
        .os            = os.asOs(),
        .pTxDoneSem    = nullptr,
        .pTxMutex      = nullptr,
        .pRxNotifyTask = nullptr,
        .vid           = 0x1234U,
        .pid           = 0x5678U,
        .pManufacturer = "Acme",
        .pProduct      = "Widget",
        .pSerialPrefix = "ACM-",
    };
    EXPECT_FALSE(vsoSerialUsbInit(&dev, &cfg));
    EXPECT_FALSE(vsoSerialUsbIsPresent(&dev));
    EXPECT_FALSE(vsoSerialUsbIsReady(&dev));
    EXPECT_FALSE(pcd.bStarted);
}

TEST(
    ClientDriversTest,
    SerialUsbInitRejectsMissingOrInvalidDescriptorStrings
)
{
    FakeUsbPcd pcd;
    FakeOs     os;

    const vsoSerialUsbConfig_t validCfg = {
        .pPcdCfg       = nullptr,
        .pcd           = pcd.asHal(),
        .os            = os.asOs(),
        .pTxDoneSem    = nullptr,
        .pTxMutex      = nullptr,
        .pRxNotifyTask = nullptr,
        .vid           = 0x1234U,
        .pid           = 0x5678U,
        .pManufacturer = "Acme",
        .pProduct      = "Widget",
        .pSerialPrefix = "ACM-",
    };
    const std::string longestPrefix(VSO_USB_SERIAL_PREFIX_MAX_LEN, 'P');
    const std::string tooLongPrefix(VSO_USB_SERIAL_PREFIX_MAX_LEN + 1U, 'P');

    struct Case
    {
        const char *pName;
        void (*mutate)(vsoSerialUsbConfig_t &cfg, const char *pLong);
    };
    const Case cases[] = {
        {
            .pName  = "NULL manufacturer",
            .mutate = [](vsoSerialUsbConfig_t &cfg, const char *)
            { cfg.pManufacturer = nullptr; },
        },
        {
            .pName  = "empty manufacturer",
            .mutate = [](vsoSerialUsbConfig_t &cfg, const char *)
            { cfg.pManufacturer = ""; },
        },
        {
            .pName  = "NULL product",
            .mutate = [](vsoSerialUsbConfig_t &cfg, const char *)
            { cfg.pProduct = nullptr; },
        },
        {
            .pName  = "empty product",
            .mutate = [](vsoSerialUsbConfig_t &cfg, const char *)
            { cfg.pProduct = ""; },
        },
        {
            .pName  = "NULL serial prefix",
            .mutate = [](vsoSerialUsbConfig_t &cfg, const char *)
            { cfg.pSerialPrefix = nullptr; },
        },
        {
            .pName  = "empty serial prefix",
            .mutate = [](vsoSerialUsbConfig_t &cfg, const char *)
            { cfg.pSerialPrefix = ""; },
        },
        {
            .pName  = "too-long serial prefix",
            .mutate = [](vsoSerialUsbConfig_t &cfg, const char *pLong)
            { cfg.pSerialPrefix = pLong; },
        },
    };

    for (const Case &tc : cases)
    {
        SCOPED_TRACE(tc.pName);
        vsoSerialUsbConfig_t cfg = validCfg;
        tc.mutate(cfg, tooLongPrefix.c_str());
        vsoSerialUsbDev_t dev{};
        EXPECT_FALSE(vsoSerialUsbInit(&dev, &cfg));
        EXPECT_FALSE(pcd.bStarted);
    }

    vsoSerialUsbConfig_t maxCfg = validCfg;
    maxCfg.pSerialPrefix        = longestPrefix.c_str();
    vsoSerialUsbDev_t dev{};
    EXPECT_TRUE(vsoSerialUsbInit(&dev, &maxCfg));
}

TEST(
    ClientDriversTest,
    SerialUsbEnumerationDtrLifecycleAndZlpBulkTx
)
{
    FakeUsbPcd pcd;
    FakeOs     os;
    os.bSchedulerRunning = true;
    int   fakeSemTok     = 1;
    int   fakeMutexTok   = 2;
    int   fakeTaskTok    = 3;
    auto *pFakeSem       = reinterpret_cast<vsoOsSem_t *>(&fakeSemTok);
    auto *pFakeMutex     = reinterpret_cast<vsoOsMutex_t *>(&fakeMutexTok);
    auto *pFakeTask      = reinterpret_cast<vsoOsTask_t *>(&fakeTaskTok);

    vsoSerialUsbDev_t          dev{};
    const vsoSerialUsbConfig_t cfg = {
        .pPcdCfg       = nullptr,
        .pcd           = pcd.asHal(),
        .os            = os.asOs(),
        .pTxDoneSem    = pFakeSem,
        .pTxMutex      = pFakeMutex,
        .pRxNotifyTask = pFakeTask,
        .vid           = 0x1234U,
        .pid           = 0x5678U,
        .pManufacturer = "VMX Serial Observer",
        .pProduct      = "VSO Audio Controller",
        .pSerialPrefix = "VSO-",
    };

    ASSERT_TRUE(vsoSerialUsbInit(&dev, &cfg));
    EXPECT_TRUE(vsoSerialUsbIsPresent(&dev));
    EXPECT_FALSE(vsoSerialUsbIsReady(&dev));

    // 1. Bus reset opens EP0 IN/OUT.
    vsoSerialUsbOnResetIsr(&dev);
    EXPECT_EQ(pcd.openedEps, std::vector<uint8_t>({0x00U, 0x80U}));

    // 1b. GET_DESCRIPTOR(DEVICE) reflects configured VID/PID in LE order.
    const uint8_t getDevDescSetup[8] = {
        0x80U, 0x06U, 0x00U, 0x01U, 0x00U, 0x00U, 0x12U, 0x00U,
    };
    vsoSerialUsbOnSetupIsr(&dev, getDevDescSetup);
    ASSERT_FALSE(pcd.txLog.empty());
    const auto &devDesc = pcd.txLog.back().data;
    ASSERT_EQ(devDesc.size(), 18U);
    EXPECT_EQ(devDesc[8], 0x34U);
    EXPECT_EQ(devDesc[9], 0x12U);
    EXPECT_EQ(devDesc[10], 0x78U);
    EXPECT_EQ(devDesc[11], 0x56U);

    // 2. GET_DESCRIPTOR(String 3 = Serial) encodes "VSO-<12 hex>" UTF-16LE.
    const uint8_t getSerialSetup[8] = {
        0x80U, 0x06U, 0x03U, 0x03U, 0x09U, 0x04U, 0x40U, 0x00U,
    };
    vsoSerialUsbOnSetupIsr(&dev, getSerialSetup);
    ASSERT_FALSE(pcd.txLog.empty());
    const auto &serDesc = pcd.txLog.back().data;
    ASSERT_EQ(serDesc.size(), 2U + (16U * 2U));
    std::string decodedSerial;
    for (size_t i = 2U; i < serDesc.size(); i += 2U)
    {
        decodedSerial.push_back(static_cast<char>(serDesc[i]));
    }
    EXPECT_EQ(decodedSerial.substr(0, 4), "VSO-");
    EXPECT_EQ(decodedSerial.size(), 16U);

    // 3. SET_CONFIGURATION(1) configures CDC endpoints and posts CONFIGURED.
    const uint8_t setCfg1[8] = {
        0x00U, 0x09U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
    };
    vsoSerialUsbOnSetupIsr(&dev, setCfg1);
    EXPECT_TRUE(vsoSerialUsbIsReady(&dev));
    EXPECT_FALSE(vsoSerialUsbIsDtrActive(&dev));
    EXPECT_EQ(vsoSerialUsbTakeEvents(&dev), VSO_USB_EVENT_CONFIGURED);

    // 4. CDC SET_CONTROL_LINE_STATE DTR=1 -> ASSERTED; DTR=0 -> DROPPED.
    const uint8_t dtrOn[8] = {
        0x21U, 0x22U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
    };
    const uint8_t dtrOff[8] = {
        0x21U, 0x22U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
    };
    vsoSerialUsbOnSetupIsr(&dev, dtrOn);
    EXPECT_TRUE(vsoSerialUsbIsDtrActive(&dev));
    EXPECT_EQ(vsoSerialUsbTakeEvents(&dev), VSO_USB_EVENT_DTR_ASSERTED);

    pcd.flushedEps.clear();
    vsoSerialUsbOnSetupIsr(&dev, dtrOff);
    EXPECT_FALSE(vsoSerialUsbIsDtrActive(&dev));
    EXPECT_EQ(vsoSerialUsbTakeEvents(&dev), VSO_USB_EVENT_DTR_DROPPED);
    EXPECT_EQ(pcd.flushedEps, std::vector<uint8_t>({0x81U}));

    // 5. Bulk OUT data arrives into ring buffer and wakes RX task.
    ASSERT_NE(pcd.pArmedRxBuf, nullptr);
    pcd.pArmedRxBuf[0] = 0x5AU;
    pcd.pArmedRxBuf[1] = 0xA5U;
    pcd.pArmedRxBuf[2] = 0x00U;
    pcd.lastRxCount    = 3U;
    vsoSerialUsbOnDataOutIsr(&dev, 1U);
    uint8_t rxRead[8]{};
    EXPECT_EQ(vsoSerialUsbRead(&dev, rxRead, sizeof(rxRead)), 3U);
    EXPECT_EQ(rxRead[0], 0x5AU);
    EXPECT_EQ(rxRead[1], 0xA5U);
    EXPECT_EQ(rxRead[2], 0x00U);

    // 6. Bulk IN write of exact 64-byte payload automatically triggers a ZLP.
    pcd.txLog.clear();
    const std::vector<uint8_t> exact64(64U, 0x7EU);
    os.onSemTake = [&]
    {
        // First DataIn completes 64-byte packet -> queues ZLP; second finishes.
        vsoSerialUsbOnDataInIsr(&dev, 1U);
        vsoSerialUsbOnDataInIsr(&dev, 1U);
    };
    ASSERT_TRUE(vsoSerialUsbWrite(&dev, exact64.data(), exact64.size()));
    ASSERT_EQ(pcd.txLog.size(), 2U);
    EXPECT_EQ(pcd.txLog[0].epAddr, 0x81U);
    EXPECT_EQ(pcd.txLog[0].data.size(), 64U);
    EXPECT_EQ(pcd.txLog[1].epAddr, 0x81U);
    EXPECT_EQ(pcd.txLog[1].data.size(), 0U); // ZLP
}

TEST(
    ClientDriversTest,
    DriversAutoCreatePrivateOsPrimitives
)
{
    FakeOs     os;
    FakeGpio   cs;
    FakeGpio   dc;
    FakeGpio   rst;
    FakeSpi    spi{.pCs = &cs, .pDc = &dc, .bDmaOk = true, .transfers = {}};
    FakeUart   uartHw;
    FakeUsbPcd usbPcd;

    vsoSt7789Dev_t          lcd{};
    const vsoSt7789Config_t lcdCfg = {
        .pSpiCfg     = nullptr,
        .pCsCfg      = nullptr,
        .pDcCfg      = nullptr,
        .pRstCfg     = nullptr,
        .spi         = spi.asHal(),
        .cs          = cs.asHal(),
        .dc          = dc.asHal(),
        .rst         = rst.asHal(),
        .os          = os.asOs(),
        .pDmaDoneSem = nullptr,
        .orientation = VSO_DISPLAY_ORIENTATION_LANDSCAPE,
        .pixelFormat = VSO_DISPLAY_PIXEL_FORMAT_RGB565,
    };
    ASSERT_TRUE(vsoSt7789Init(&lcd, &lcdCfg));
    EXPECT_NE(lcd.pDmaDoneSem, nullptr);
    EXPECT_EQ(os.semsCreated, 1);

    vsoSerialUartDev_t          uart{};
    const vsoSerialUartConfig_t uartCfg = {
        .pUartCfg      = nullptr,
        .uart          = uartHw.asHal(),
        .os            = os.asOs(),
        .pTxDoneSem    = nullptr,
        .pTxMutex      = nullptr,
        .pRxNotifyTask = nullptr,
        .rxWakeByte    = 0x00U,
    };
    ASSERT_TRUE(vsoSerialUartInit(&uart, &uartCfg));
    EXPECT_NE(uart.pTxDoneSem, nullptr);
    EXPECT_NE(uart.pTxMutex, nullptr);
    EXPECT_EQ(os.semsCreated, 2);
    EXPECT_EQ(os.mutexesCreated, 1);

    vsoSerialUsbDev_t          usb{};
    const vsoSerialUsbConfig_t usbCfg = {
        .pPcdCfg       = nullptr,
        .pcd           = usbPcd.asHal(),
        .os            = os.asOs(),
        .pTxDoneSem    = nullptr,
        .pTxMutex      = nullptr,
        .pRxNotifyTask = nullptr,
        .vid           = 0x1234U,
        .pid           = 0x5678U,
        .pManufacturer = "Acme",
        .pProduct      = "Widget",
        .pSerialPrefix = "ACM-",
    };
    ASSERT_TRUE(vsoSerialUsbInit(&usb, &usbCfg));
    EXPECT_NE(usb.pTxDoneSem, nullptr);
    EXPECT_NE(usb.pTxMutex, nullptr);
    EXPECT_EQ(os.semsCreated, 3);
    EXPECT_EQ(os.mutexesCreated, 2);
}

TEST(
    ClientDriversTest,
    St7789WaitIdleAndUartStringHelpers
)
{
    FakeGpio cs;
    FakeGpio dc;
    FakeGpio rst;
    FakeSpi  spi{.pCs = &cs, .pDc = &dc, .bDmaOk = true, .transfers = {}};
    FakeOs   os;
    os.bSchedulerRunning = true;
    int   fakeSemTok     = 1;
    auto *pFakeSem       = reinterpret_cast<vsoOsSem_t *>(&fakeSemTok);

    vsoSt7789Dev_t          lcd{};
    const vsoSt7789Config_t lcdCfg = {
        .pSpiCfg     = nullptr,
        .pCsCfg      = nullptr,
        .pDcCfg      = nullptr,
        .pRstCfg     = nullptr,
        .spi         = spi.asHal(),
        .cs          = cs.asHal(),
        .dc          = dc.asHal(),
        .rst         = rst.asHal(),
        .os          = os.asOs(),
        .pDmaDoneSem = pFakeSem,
        .orientation = VSO_DISPLAY_ORIENTATION_LANDSCAPE_INVERTED,
        .pixelFormat = VSO_DISPLAY_PIXEL_FORMAT_RGB565,
    };
    ASSERT_TRUE(vsoSt7789Init(&lcd, &lcdCfg));

    uint16_t pixels[2] = {0x1111U, 0x2222U};
    vsoSt7789FlushRect(&lcd, 0U, 0U, 1U, 0U, pixels);
    EXPECT_TRUE(lcd.bDmaBusy);
    EXPECT_FALSE(cs.bLevel);

    // Waiting while DMA is active consumes completion semaphore and releases CS.
    os.onSemTake = [&]
    {
        vsoSt7789OnTxCpltIsr(&lcd);
    };
    vsoSt7789WaitIdle(&lcd);
    EXPECT_FALSE(lcd.bDmaBusy);
    EXPECT_TRUE(cs.bLevel);

    // Waiting again while already idle returns immediately without taking
    // semaphore.
    int semTakesBefore = 0;
    os.onSemTake       = [&]
    {
        semTakesBefore++;
    };
    vsoSt7789WaitIdle(&lcd);
    EXPECT_EQ(semTakesBefore, 0);

    // UART deferred task binding + polling/interrupt string helpers.
    FakeUart hw;
    FakeOs   uartOs;
    int      uartSemTok   = 1;
    int      uartMutexTok = 2;
    int      uartTaskTok  = 3;
    auto    *pUartSem     = reinterpret_cast<vsoOsSem_t *>(&uartSemTok);
    auto    *pUartMutex   = reinterpret_cast<vsoOsMutex_t *>(&uartMutexTok);
    auto    *pUartTask    = reinterpret_cast<vsoOsTask_t *>(&uartTaskTok);

    vsoSerialUartDev_t          uartDev{};
    const vsoSerialUartConfig_t uartCfg = {
        .pUartCfg      = nullptr,
        .uart          = hw.asHal(),
        .os            = uartOs.asOs(),
        .pTxDoneSem    = pUartSem,
        .pTxMutex      = pUartMutex,
        .pRxNotifyTask = nullptr,
        .rxWakeByte    = 0x00U,
    };
    ASSERT_TRUE(vsoSerialUartInit(&uartDev, &uartCfg));
    vsoSerialUartSetRxTask(&uartDev, pUartTask);

    vsoSerialUartOnRxByteIsr(&uartDev, 0x00U);
    EXPECT_EQ(uartOs.taskNotifies, 1);
    EXPECT_EQ(uartOs.pLastNotified, pUartTask);

    vsoSerialUartWritePollingStr(&uartDev, "BOOT\n");
    EXPECT_EQ(hw.blockingTx, std::vector<uint8_t>({'B', 'O', 'O', 'T', '\n'}));

    // vsoSerialUartWriteStr routes via polling before scheduler starts, then
    // ISR TX after scheduler starts.
    vsoSerialUartWriteStr(&uartDev, "PRE");
    EXPECT_EQ(
        hw.blockingTx,
        std::vector<uint8_t>({'B', 'O', 'O', 'T', '\n', 'P', 'R', 'E'})
    );

    uartOs.bSchedulerRunning = true;
    uartOs.onSemTake         = [&]
    {
        while (hw.bTxIrqEnabled)
        {
            vsoSerialUartOnTxEmptyIsr(&uartDev);
        }
    };
    vsoSerialUartWriteStr(&uartDev, "LOG1\n");
    EXPECT_EQ(hw.isrTx, std::vector<uint8_t>({'L', 'O', 'G', '1', '\n'}));
}

TEST(
    ClientDriversTest,
    SerialUsbControlStallSuspendDisconnectAndLineCoding
)
{
    FakeUsbPcd pcd;
    FakeOs     os;
    os.bSchedulerRunning = true;
    int   fakeSemTok     = 1;
    int   fakeMutexTok   = 2;
    int   fakeTaskTok    = 3;
    auto *pFakeSem       = reinterpret_cast<vsoOsSem_t *>(&fakeSemTok);
    auto *pFakeMutex     = reinterpret_cast<vsoOsMutex_t *>(&fakeMutexTok);
    auto *pFakeTask      = reinterpret_cast<vsoOsTask_t *>(&fakeTaskTok);

    vsoSerialUsbDev_t          dev{};
    const vsoSerialUsbConfig_t cfg = {
        .pPcdCfg       = nullptr,
        .pcd           = pcd.asHal(),
        .os            = os.asOs(),
        .pTxDoneSem    = pFakeSem,
        .pTxMutex      = pFakeMutex,
        .pRxNotifyTask = nullptr,
        .vid           = 0x1234U,
        .pid           = 0x5678U,
        .pManufacturer = "VMX Serial Observer",
        .pProduct      = "VSO Audio Controller",
        .pSerialPrefix = "VSO-",
    };
    ASSERT_TRUE(vsoSerialUsbInit(&dev, &cfg));
    vsoSerialUsbSetRxTask(&dev, pFakeTask);
    vsoSerialUsbOnResetIsr(&dev);

    // 1. SET_ADDRESS(5) updates PCD address + sends zero-length status IN.
    const uint8_t setAddr5[8] = {
        0x00U, 0x05U, 0x05U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
    };
    vsoSerialUsbOnSetupIsr(&dev, setAddr5);
    EXPECT_EQ(pcd.address, 5U);

    // 2. Multi-packet GET_DESCRIPTOR(CONFIG, wLength=67) -> 64B then 3B on
    //    EP0 IN (0x00).
    pcd.txLog.clear();
    const uint8_t getCfgDesc[8] = {
        0x80U, 0x06U, 0x00U, 0x02U, 0x00U, 0x00U, 0x43U, 0x00U,
    };
    vsoSerialUsbOnSetupIsr(&dev, getCfgDesc);
    ASSERT_EQ(pcd.txLog.size(), 1U);
    EXPECT_EQ(pcd.txLog[0].epAddr, 0x00U);
    EXPECT_EQ(pcd.txLog[0].data.size(), 64U);

    vsoSerialUsbOnDataInIsr(&dev, 0U);
    ASSERT_EQ(pcd.txLog.size(), 2U);
    EXPECT_EQ(pcd.txLog[1].epAddr, 0x00U);
    EXPECT_EQ(pcd.txLog[1].data.size(), 3U);
    vsoSerialUsbOnDataInIsr(&dev, 0U);

    // 3. GET_LINE_CODING + SET_LINE_CODING (7 bytes) via EP0 DATA OUT stage.
    pcd.txLog.clear();
    const uint8_t getLineCoding[8] = {
        0xA1U, 0x21U, 0x00U, 0x00U, 0x00U, 0x00U, 0x07U, 0x00U,
    };
    vsoSerialUsbOnSetupIsr(&dev, getLineCoding);
    ASSERT_EQ(pcd.txLog.size(), 1U);
    EXPECT_EQ(pcd.txLog[0].data.size(), 7U);
    vsoSerialUsbOnDataInIsr(&dev, 0U);

    pcd.txLog.clear();
    const uint8_t setLineCoding[8] = {
        0x21U, 0x20U, 0x00U, 0x00U, 0x00U, 0x00U, 0x07U, 0x00U,
    };
    vsoSerialUsbOnSetupIsr(&dev, setLineCoding);
    ASSERT_NE(pcd.pEp0RxBuf, nullptr);
    EXPECT_EQ(pcd.ep0RxMax, 7U);
    const uint8_t coding9600[7] = {
        0x80U, 0x25U, 0x00U, 0x00U, 0x00U, 0x00U, 0x08U,
    };
    std::memcpy(pcd.pEp0RxBuf, coding9600, sizeof(coding9600));
    pcd.ep0LastRxCount = 7U;
    vsoSerialUsbOnDataOutIsr(&dev, 0U);
    ASSERT_FALSE(pcd.txLog.empty());
    EXPECT_TRUE(pcd.txLog.back().data.empty()); // Status ZLP sent on EP0 IN

    // Verify updated line coding is returned by subsequent GET_LINE_CODING.
    pcd.txLog.clear();
    vsoSerialUsbOnSetupIsr(&dev, getLineCoding);
    ASSERT_EQ(pcd.txLog.size(), 1U);
    EXPECT_EQ(
        pcd.txLog[0].data, std::vector<uint8_t>(coding9600, coding9600 + 7U)
    );

    // 4. Unsupported standard setup request stalls EP0 IN and OUT.
    pcd.stalledEps.clear();
    const uint8_t bogusSetup[8] = {
        0x80U, 0xFFU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
    };
    vsoSerialUsbOnSetupIsr(&dev, bogusSetup);
    EXPECT_EQ(pcd.stalledEps, std::vector<uint8_t>({0x80U, 0x00U}));

    // 5. SET_CONFIGURATION(1) -> SUSPEND ISR -> DISCONNECTED event + task
    //    notify.
    const uint8_t setCfg1[8] = {
        0x00U, 0x09U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
    };
    vsoSerialUsbOnSetupIsr(&dev, setCfg1);
    ASSERT_TRUE(vsoSerialUsbIsReady(&dev));
    (void)vsoSerialUsbTakeEvents(&dev);

    vsoSerialUsbOnSuspendIsr(&dev);
    EXPECT_FALSE(vsoSerialUsbIsReady(&dev));
    EXPECT_EQ(
        vsoSerialUsbTakeEvents(&dev) & VSO_USB_EVENT_DISCONNECTED,
        VSO_USB_EVENT_DISCONNECTED
    );
    EXPECT_GT(os.taskNotifies, 0);

    // 6. Reconfigure then DISCONNECT ISR -> DISCONNECTED event.
    vsoSerialUsbOnSetupIsr(&dev, setCfg1);
    ASSERT_TRUE(vsoSerialUsbIsReady(&dev));
    (void)vsoSerialUsbTakeEvents(&dev);

    vsoSerialUsbOnDisconnectIsr(&dev);
    EXPECT_FALSE(vsoSerialUsbIsReady(&dev));
    EXPECT_EQ(
        vsoSerialUsbTakeEvents(&dev) & VSO_USB_EVENT_DISCONNECTED,
        VSO_USB_EVENT_DISCONNECTED
    );
}
