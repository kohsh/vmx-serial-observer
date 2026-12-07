#include <gtest/gtest.h>

#include <vso/drivers/backlight.h>
#include <vso/drivers/encoder.h>
#include <vso/drivers/led.h>
#include <vso/drivers/serial_uart.h>
#include <vso/drivers/serial_usb.h>
#include <vso/drivers/st7789.h>

#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace
{

/* ==== Shared Fake OS Adapter ============================================ */

struct FakeOs
{
    bool           scheduler_running = false;
    uint32_t       total_delay_ms    = 0u;
    int            critical_depth    = 0;
    int            sem_count         = 0;
    int            mutex_locks       = 0;
    int            mutex_unlocks     = 0;
    int            task_notifies     = 0;
    vso_os_task_t *last_notified     = nullptr;
    int            sems_created      = 0;
    int            mutexes_created   = 0;
    int            sem_token         = 101;
    int            mutex_token       = 202;

    std::function<void()> on_sem_take;

    static vso_os_sem_t *semCreateBinary(void *ctx)
    {
        auto *self = static_cast<FakeOs *>(ctx);
        self->sems_created++;
        return reinterpret_cast<vso_os_sem_t *>(&self->sem_token);
    }

    static vso_os_mutex_t *mutexCreate(void *ctx)
    {
        auto *self = static_cast<FakeOs *>(ctx);
        self->mutexes_created++;
        return reinterpret_cast<vso_os_mutex_t *>(&self->mutex_token);
    }

    static void delayMs(void *ctx, uint32_t ms)
    {
        static_cast<FakeOs *>(ctx)->total_delay_ms += ms;
    }

    static bool isSchedulerRunning(void *ctx)
    {
        return static_cast<FakeOs *>(ctx)->scheduler_running;
    }

    static void enterCritical(void *ctx)
    {
        static_cast<FakeOs *>(ctx)->critical_depth++;
    }

    static void exitCritical(void *ctx)
    {
        static_cast<FakeOs *>(ctx)->critical_depth--;
    }

    static bool semTake(void *ctx, vso_os_sem_t *sem, uint32_t timeout_ms)
    {
        (void)sem;
        auto *self = static_cast<FakeOs *>(ctx);
        if (self->sem_count == 0 && timeout_ms > 0u && self->on_sem_take)
        {
            self->on_sem_take();
        }
        if (self->sem_count > 0)
        {
            self->sem_count--;
            return true;
        }
        return false;
    }

    static void semGive(void *ctx, vso_os_sem_t *sem)
    {
        (void)sem;
        static_cast<FakeOs *>(ctx)->sem_count++;
    }

    static void semGiveFromIsr(void *ctx, vso_os_sem_t *sem)
    {
        (void)sem;
        static_cast<FakeOs *>(ctx)->sem_count++;
    }

    static bool mutexLock(void *ctx, vso_os_mutex_t *mutex, uint32_t timeout_ms)
    {
        (void)mutex;
        (void)timeout_ms;
        static_cast<FakeOs *>(ctx)->mutex_locks++;
        return true;
    }

    static void mutexUnlock(void *ctx, vso_os_mutex_t *mutex)
    {
        (void)mutex;
        static_cast<FakeOs *>(ctx)->mutex_unlocks++;
    }

    static void notifyTaskFromIsr(void *ctx, vso_os_task_t *task)
    {
        auto *self = static_cast<FakeOs *>(ctx);
        self->task_notifies++;
        self->last_notified = task;
    }

    vso_os_t asOs()
    {
        static const vso_os_ops_t kOps = {
            &FakeOs::isSchedulerRunning,
            nullptr,
            nullptr,
            &FakeOs::delayMs,
            nullptr,
            &FakeOs::enterCritical,
            &FakeOs::exitCritical,
            &FakeOs::semCreateBinary,
            &FakeOs::semTake,
            &FakeOs::semGive,
            &FakeOs::semGiveFromIsr,
            &FakeOs::mutexCreate,
            &FakeOs::mutexLock,
            &FakeOs::mutexUnlock,
            nullptr,
            nullptr,
            nullptr,
            nullptr,
            nullptr,
            nullptr,
            nullptr,
            &FakeOs::notifyTaskFromIsr,
            nullptr,
            nullptr,
        };
        return vso_os_t{ &kOps, this };
    }
};

/* ==== Fake GPIO ========================================================= */

struct FakeGpio
{
    bool             level = true;
    std::vector<bool> writes;

    static bool readPin(void *ctx)
    {
        return static_cast<FakeGpio *>(ctx)->level;
    }

    static void writePin(void *ctx, bool high)
    {
        auto *self = static_cast<FakeGpio *>(ctx);
        self->level = high;
        self->writes.push_back(high);
    }

    vso_hal_gpio_t asHal()
    {
        static const vso_hal_gpio_ops_t kOps = { &FakeGpio::readPin, &FakeGpio::writePin };
        return vso_hal_gpio_t{ &kOps, this };
    }
};

/* ==== Fake PWM ========================================================== */

struct FakePwm
{
    bool     started      = false;
    bool     start_result = true;
    uint32_t last_compare = 0u;
    int      set_calls    = 0;

    static bool start(void *ctx)
    {
        auto *self = static_cast<FakePwm *>(ctx);
        self->started = self->start_result;
        return self->start_result;
    }

    static void setCompare(void *ctx, uint32_t cmp)
    {
        auto *self = static_cast<FakePwm *>(ctx);
        self->last_compare = cmp;
        self->set_calls++;
    }

    vso_hal_pwm_t asHal()
    {
        static const vso_hal_pwm_ops_t kOps = { &FakePwm::start, &FakePwm::setCompare };
        return vso_hal_pwm_t{ &kOps, this };
    }
};

/* ==== Fake Quadrature Timer ============================================= */

struct FakeQuadTimer
{
    bool     started = false;
    uint16_t count   = 0u;

    static bool start(void *ctx)
    {
        static_cast<FakeQuadTimer *>(ctx)->started = true;
        return true;
    }

    static uint16_t getCount(void *ctx)
    {
        return static_cast<FakeQuadTimer *>(ctx)->count;
    }

    static void setCount(void *ctx, uint16_t c)
    {
        static_cast<FakeQuadTimer *>(ctx)->count = c;
    }

    vso_hal_quad_timer_t asHal()
    {
        static const vso_hal_quad_timer_ops_t kOps = {
            &FakeQuadTimer::start,
            &FakeQuadTimer::getCount,
            &FakeQuadTimer::setCount,
        };
        return vso_hal_quad_timer_t{ &kOps, this };
    }
};

/* ==== Fake SPI ========================================================== */

struct FakeSpiTx
{
    bool                 dc_is_data;
    bool                 cs_was_low;
    bool                 via_dma;
    std::vector<uint8_t> bytes;
};

struct FakeSpi
{
    FakeGpio              *cs          = nullptr;
    FakeGpio              *dc          = nullptr;
    bool                   dma_ok      = true;
    std::vector<FakeSpiTx> transfers;

    static bool transmit(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms)
    {
        (void)timeout_ms;
        auto *self = static_cast<FakeSpi *>(ctx);
        self->transfers.push_back(FakeSpiTx{
            self->dc ? self->dc->level : true,
            self->cs ? (!self->cs->level) : false,
            false,
            std::vector<uint8_t>(data, data + len),
        });
        return true;
    }

    static bool transmitDma(void *ctx, const uint8_t *data, uint16_t len)
    {
        auto *self = static_cast<FakeSpi *>(ctx);
        if (!self->dma_ok)
        {
            return false;
        }
        self->transfers.push_back(FakeSpiTx{
            self->dc ? self->dc->level : true,
            self->cs ? (!self->cs->level) : false,
            true,
            std::vector<uint8_t>(data, data + len),
        });
        return true;
    }

    vso_hal_spi_t asHal()
    {
        static const vso_hal_spi_ops_t kOps = { &FakeSpi::transmit, &FakeSpi::transmitDma };
        return vso_hal_spi_t{ &kOps, this };
    }
};

/* ==== Fake UART ========================================================= */

struct FakeUart
{
    bool                 rx_irq_enabled = false;
    bool                 tx_irq_enabled = false;
    std::vector<uint8_t> blocking_tx;
    std::vector<uint8_t> isr_tx;

    static bool enableRxIrq(void *ctx)
    {
        static_cast<FakeUart *>(ctx)->rx_irq_enabled = true;
        return true;
    }

    static void setTxIrq(void *ctx, bool enable)
    {
        static_cast<FakeUart *>(ctx)->tx_irq_enabled = enable;
    }

    static bool transmitBlocking(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms)
    {
        (void)timeout_ms;
        auto *self = static_cast<FakeUart *>(ctx);
        self->blocking_tx.insert(self->blocking_tx.end(), data, data + len);
        return true;
    }

    static void writeByteIsr(void *ctx, uint8_t byte)
    {
        static_cast<FakeUart *>(ctx)->isr_tx.push_back(byte);
    }

    vso_hal_uart_t asHal()
    {
        static const vso_hal_uart_ops_t kOps = {
            &FakeUart::enableRxIrq,
            &FakeUart::setTxIrq,
            &FakeUart::transmitBlocking,
            &FakeUart::writeByteIsr,
        };
        return vso_hal_uart_t{ &kOps, this };
    }
};

/* ==== Fake USB PCD ====================================================== */

struct FakeUsbTx
{
    uint8_t              ep_addr;
    std::vector<uint8_t> data;
};

struct FakeUsbPcd
{
    bool                   present       = true;
    bool                   started       = false;
    uint8_t                address       = 0u;
    uint32_t               uid[3]        = { 0x11223344u, 0x55667788u, 0x99AABBCCu };
    std::vector<uint8_t>   opened_eps;
    std::vector<uint8_t>   flushed_eps;
    std::vector<uint8_t>   stalled_eps;
    std::vector<FakeUsbTx> tx_log;
    uint8_t               *armed_rx_buf  = nullptr;
    uint32_t               armed_rx_max  = 0u;
    uint32_t               last_rx_count = 0u;

    static bool isPresent(void *ctx) { return static_cast<FakeUsbPcd *>(ctx)->present; }
    static bool start(void *ctx)
    {
        static_cast<FakeUsbPcd *>(ctx)->started = true;
        return true;
    }
    static void setAddress(void *ctx, uint8_t addr) { static_cast<FakeUsbPcd *>(ctx)->address = addr; }
    static void epOpen(void *ctx, uint8_t ep, uint16_t max_pkt, vso_usb_ep_type_t type)
    {
        (void)max_pkt;
        (void)type;
        static_cast<FakeUsbPcd *>(ctx)->opened_eps.push_back(ep);
    }
    static void epClose(void *ctx, uint8_t ep) { (void)ctx; (void)ep; }
    static void epFlush(void *ctx, uint8_t ep) { static_cast<FakeUsbPcd *>(ctx)->flushed_eps.push_back(ep); }
    static void epSetStall(void *ctx, uint8_t ep) { static_cast<FakeUsbPcd *>(ctx)->stalled_eps.push_back(ep); }
    static void epClrStall(void *ctx, uint8_t ep) { (void)ctx; (void)ep; }
    static bool epTransmit(void *ctx, uint8_t ep, const uint8_t *buf, uint32_t len)
    {
        auto *self = static_cast<FakeUsbPcd *>(ctx);
        std::vector<uint8_t> payload;
        if (buf != nullptr && len > 0u)
        {
            payload.assign(buf, buf + len);
        }
        self->tx_log.push_back(FakeUsbTx{ ep, std::move(payload) });
        return true;
    }
    static bool epReceive(void *ctx, uint8_t ep, uint8_t *buf, uint32_t len)
    {
        auto *self = static_cast<FakeUsbPcd *>(ctx);
        if (ep == 0x01u)
        {
            self->armed_rx_buf = buf;
            self->armed_rx_max = len;
        }
        return true;
    }
    static uint32_t epGetRxCount(void *ctx, uint8_t ep)
    {
        (void)ep;
        return static_cast<FakeUsbPcd *>(ctx)->last_rx_count;
    }
    static void getDeviceUid(void *ctx, uint32_t uid_out[3])
    {
        const auto *self = static_cast<const FakeUsbPcd *>(ctx);
        uid_out[0] = self->uid[0];
        uid_out[1] = self->uid[1];
        uid_out[2] = self->uid[2];
    }

    vso_hal_usb_pcd_t asHal()
    {
        static const vso_hal_usb_pcd_ops_t kOps = {
            &FakeUsbPcd::isPresent,
            &FakeUsbPcd::start,
            &FakeUsbPcd::setAddress,
            &FakeUsbPcd::epOpen,
            &FakeUsbPcd::epClose,
            &FakeUsbPcd::epFlush,
            &FakeUsbPcd::epSetStall,
            &FakeUsbPcd::epClrStall,
            &FakeUsbPcd::epTransmit,
            &FakeUsbPcd::epReceive,
            &FakeUsbPcd::epGetRxCount,
            &FakeUsbPcd::getDeviceUid,
        };
        return vso_hal_usb_pcd_t{ &kOps, this };
    }
};

} // namespace

/* ==== LED Driver Tests ================================================== */

TEST(ClientDriversTest, LedActiveHighAndActiveLowPolarity)
{
    FakeGpio pinLow;
    FakeGpio pinHigh;

    vso_led_dev_t ledLow{};
    vso_led_dev_t ledHigh{};

    const vso_led_config_t cfgLow  = { nullptr, pinLow.asHal(),  true,  false };
    const vso_led_config_t cfgHigh = { nullptr, pinHigh.asHal(), false, true };

    ASSERT_TRUE(vso_led_init(&ledLow, &cfgLow));
    ASSERT_TRUE(vso_led_init(&ledHigh, &cfgHigh));

    EXPECT_FALSE(vso_led_get(&ledLow));
    EXPECT_TRUE(pinLow.level); /* active-low OFF -> HIGH */
    EXPECT_TRUE(vso_led_get(&ledHigh));
    EXPECT_TRUE(pinHigh.level); /* active-high ON -> HIGH */

    vso_led_set(&ledLow, true);
    EXPECT_TRUE(vso_led_get(&ledLow));
    EXPECT_FALSE(pinLow.level); /* active-low ON -> LOW */

    vso_led_set(&ledHigh, false);
    EXPECT_FALSE(vso_led_get(&ledHigh));
    EXPECT_FALSE(pinHigh.level); /* active-high OFF -> LOW */
}

/* ==== Backlight Driver Tests ============================================ */

TEST(ClientDriversTest, BacklightScalingClampingAndMultipleInstances)
{
    FakePwm pwmA;
    FakePwm pwmB;

    vso_backlight_dev_t devA{};
    vso_backlight_dev_t devB{};

    const vso_backlight_config_t cfgA = { nullptr, pwmA.asHal(), 1000u, 150u, false };
    const vso_backlight_config_t cfgB = { nullptr, pwmB.asHal(), 100u, 25u, true };

    ASSERT_TRUE(vso_backlight_init(&devA, &cfgA));
    ASSERT_TRUE(vso_backlight_init(&devB, &cfgB));

    EXPECT_TRUE(pwmA.started);
    EXPECT_EQ(vso_backlight_get(&devA), 100u);
    EXPECT_EQ(pwmA.last_compare, 1000u);

    EXPECT_TRUE(pwmB.started);
    EXPECT_EQ(vso_backlight_get(&devB), 25u);
    EXPECT_EQ(pwmB.last_compare, 75u); /* active-low inversion */

    vso_backlight_set(&devA, 40u);
    EXPECT_EQ(vso_backlight_get(&devA), 40u);
    EXPECT_EQ(pwmA.last_compare, 400u);
    EXPECT_EQ(pwmB.last_compare, 75u); /* untouched */
}

/* ==== Encoder Driver Tests ============================================== */

TEST(ClientDriversTest, EncoderDetentsWraparoundDebounceAndLongPress)
{
    FakeQuadTimer timNav;
    FakeGpio      swNav;
    swNav.level = true; /* idle HIGH (active-low) */

    vso_encoder_dev_t encNav{};
    const vso_encoder_config_t cfg = {
        nullptr,
        nullptr,
        timNav.asHal(),
        swNav.asHal(),
        4,
        20u,
        700u,
        true,
        true,
    };
    ASSERT_TRUE(vso_encoder_init(&encNav, &cfg));
    EXPECT_TRUE(timNav.started);

    vso_encoder_event_t ev[4]{};

    /* Partial counts (+2) do not fire a detent yet; next +2 emits +1 detent. */
    timNav.count = 2u;
    EXPECT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 0u);
    timNav.count = 4u;
    ASSERT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 1u);
    EXPECT_EQ(ev[0].kind, VSO_ENCODER_EVENT_ROTATE);
    EXPECT_EQ(ev[0].delta, 1);

    /* Counter wraparound backward across 0 -> 0xFFFC (-8 counts = -2 detents). */
    timNav.count = 0xFFFCu;
    ASSERT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 1u);
    EXPECT_EQ(ev[0].kind, VSO_ENCODER_EVENT_ROTATE);
    EXPECT_EQ(ev[0].delta, -2);

    /* Short glitch (< 20 ms) is ignored by debouncer. */
    swNav.level = false;
    EXPECT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 0u);
    swNav.level = true;
    EXPECT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 0u);

    /* Stable press + release emits short press once. */
    swNav.level = false;
    EXPECT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 0u);
    EXPECT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 0u);
    EXPECT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 0u);
    swNav.level = true;
    EXPECT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 0u);
    EXPECT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 0u);
    ASSERT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 1u);
    EXPECT_EQ(ev[0].kind, VSO_ENCODER_EVENT_SHORT_PRESS);

    /* Long press (>= 700 ms) emits LONG_PRESS and suppresses short press on release. */
    swNav.level = false;
    EXPECT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 0u); /* edge */
    EXPECT_EQ(vso_encoder_poll(&encNav, 20u, ev, 4u), 0u); /* becomes stable */
    ASSERT_EQ(vso_encoder_poll(&encNav, 700u, ev, 4u), 1u);
    EXPECT_EQ(ev[0].kind, VSO_ENCODER_EVENT_LONG_PRESS);

    swNav.level = true;
    EXPECT_EQ(vso_encoder_poll(&encNav, 10u, ev, 4u), 0u);
    EXPECT_EQ(vso_encoder_poll(&encNav, 20u, ev, 4u), 0u);
}

/* ==== ST7789 Display Driver Tests ======================================= */

TEST(ClientDriversTest, St7789InitSequenceByteSwapAndDmaLifecycle)
{
    FakeGpio cs;
    FakeGpio dc;
    FakeGpio rst;
    FakeSpi  spi{ &cs, &dc, true, {} };
    FakeOs   os;
    os.scheduler_running = true;
    int fakeSemToken     = 1;
    auto *fakeSem        = reinterpret_cast<vso_os_sem_t *>(&fakeSemToken);

    vso_st7789_dev_t lcd{};
    const vso_st7789_config_t cfg = {
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        spi.asHal(),
        cs.asHal(),
        dc.asHal(),
        rst.asHal(),
        os.asOs(),
        fakeSem,
        VSO_ST7789_MADCTL_LANDSCAPE,
        VSO_ST7789_COLMOD_RGB565,
    };

    ASSERT_TRUE(vso_st7789_init(&lcd, &cfg));
    EXPECT_GT(os.total_delay_ms, 300u);
    EXPECT_TRUE(rst.level);
    EXPECT_TRUE(cs.level);
    ASSERT_GE(spi.transfers.size(), 9u);
    EXPECT_EQ(spi.transfers[0].bytes, std::vector<uint8_t>({ 0x01u })); /* SWRESET */
    EXPECT_EQ(spi.transfers[1].bytes, std::vector<uint8_t>({ 0x11u })); /* SLPOUT */
    EXPECT_EQ(spi.transfers[2].bytes, std::vector<uint8_t>({ 0x3Au })); /* COLMOD */
    EXPECT_EQ(spi.transfers[3].bytes, std::vector<uint8_t>({ 0x55u }));
    EXPECT_EQ(spi.transfers[4].bytes, std::vector<uint8_t>({ 0x36u })); /* MADCTL */
    EXPECT_EQ(spi.transfers[5].bytes, std::vector<uint8_t>({ 0xA0u }));

    spi.transfers.clear();
    uint16_t pixels[3] = { 0x1234u, 0xABCDu, 0xF800u };
    vso_st7789_flush_rect(&lcd, 0u, 0u, 2u, 0u, pixels);

    /* Verify in-place byte-swap to big-endian SPI wire order and DMA submission. */
    ASSERT_FALSE(spi.transfers.empty());
    const auto &last = spi.transfers.back();
    EXPECT_TRUE(last.via_dma);
    EXPECT_TRUE(last.dc_is_data);
    EXPECT_TRUE(last.cs_was_low);
    EXPECT_EQ(last.bytes, std::vector<uint8_t>({ 0x12u, 0x34u, 0xABu, 0xCDu, 0xF8u, 0x00u }));
    EXPECT_FALSE(cs.level); /* CS remains LOW while DMA is in flight */
    EXPECT_TRUE(lcd.dma_busy);

    /* Simulated DMA TX-complete ISR releases CS and gives semaphore. */
    vso_st7789_on_tx_cplt_isr(&lcd);
    EXPECT_TRUE(cs.level);
    EXPECT_FALSE(lcd.dma_busy);
    EXPECT_EQ(os.sem_count, 1);
}

/* ==== UART Driver Tests ================================================= */

TEST(ClientDriversTest, SerialUartRingBufferAndInterruptTx)
{
    FakeUart hw;
    FakeOs   os;
    int             fakeSemTok   = 1;
    int             fakeMutexTok = 2;
    int             fakeTaskTok  = 3;
    auto           *fakeSem      = reinterpret_cast<vso_os_sem_t *>(&fakeSemTok);
    auto           *fakeMutex    = reinterpret_cast<vso_os_mutex_t *>(&fakeMutexTok);
    auto           *fakeTask     = reinterpret_cast<vso_os_task_t *>(&fakeTaskTok);

    vso_serial_uart_dev_t dev{};
    const vso_serial_uart_config_t cfg = {
        nullptr,
        hw.asHal(),
        os.asOs(),
        fakeSem,
        fakeMutex,
        fakeTask,
        0x00u,
    };
    ASSERT_TRUE(vso_serial_uart_init(&dev, &cfg));
    EXPECT_TRUE(hw.rx_irq_enabled);

    /* Feed RX bytes ending with configured wake byte (0x00) -> task notification fires. */
    const uint8_t rxMsg[] = { 0x11u, 0x22u, 0x33u, 0x00u };
    for (uint8_t b : rxMsg)
    {
        vso_serial_uart_on_rx_byte_isr(&dev, b);
    }
    EXPECT_EQ(os.task_notifies, 1);
    EXPECT_EQ(os.last_notified, fakeTask);

    uint8_t out[8]{};
    EXPECT_EQ(vso_serial_uart_read(&dev, out, sizeof(out)), sizeof(rxMsg));
    EXPECT_EQ(std::memcmp(out, rxMsg, sizeof(rxMsg)), 0);

    /* Early-boot polling write (scheduler not running). */
    const uint8_t bootMsg[] = { 'O', 'K' };
    ASSERT_TRUE(vso_serial_uart_write(&dev, bootMsg, sizeof(bootMsg)));
    EXPECT_EQ(hw.blocking_tx, std::vector<uint8_t>({ 'O', 'K' }));

    /* Interrupt-driven TX once scheduler is running. */
    os.scheduler_running = true;
    os.on_sem_take       = [&]() {
        while (hw.tx_irq_enabled)
        {
            vso_serial_uart_on_tx_empty_isr(&dev);
        }
    };
    const uint8_t irqMsg[] = { 0xAAu, 0xBBu, 0xCCu };
    ASSERT_TRUE(vso_serial_uart_write(&dev, irqMsg, sizeof(irqMsg)));
    EXPECT_FALSE(hw.tx_irq_enabled);
    EXPECT_EQ(hw.isr_tx, std::vector<uint8_t>({ 0xAAu, 0xBBu, 0xCCu }));
    EXPECT_EQ(os.mutex_locks, 1);
    EXPECT_EQ(os.mutex_unlocks, 1);
}

/* ==== USB CDC-ACM Driver Tests ========================================== */

TEST(ClientDriversTest, SerialUsbAbsentHardwareReturnsFalseCleanly)
{
    FakeUsbPcd pcd;
    pcd.present = false;
    FakeOs os;

    vso_serial_usb_dev_t dev{};
    const vso_serial_usb_config_t cfg = {
        nullptr, pcd.asHal(), os.asOs(), nullptr, nullptr, nullptr, 0x1234u, 0x5678u, nullptr, nullptr, nullptr
    };
    EXPECT_FALSE(vso_serial_usb_init(&dev, &cfg));
    EXPECT_FALSE(vso_serial_usb_is_present(&dev));
    EXPECT_FALSE(vso_serial_usb_is_ready(&dev));
    EXPECT_FALSE(pcd.started);
}

TEST(ClientDriversTest, SerialUsbEnumerationDtrLifecycleAndZlpBulkTx)
{
    FakeUsbPcd pcd;
    FakeOs     os;
    os.scheduler_running = true;
    int   fakeSemTok   = 1;
    int   fakeMutexTok = 2;
    int   fakeTaskTok  = 3;
    auto *fakeSem      = reinterpret_cast<vso_os_sem_t *>(&fakeSemTok);
    auto *fakeMutex    = reinterpret_cast<vso_os_mutex_t *>(&fakeMutexTok);
    auto *fakeTask     = reinterpret_cast<vso_os_task_t *>(&fakeTaskTok);

    vso_serial_usb_dev_t dev{};
    const vso_serial_usb_config_t cfg = {
        nullptr,
        pcd.asHal(),
        os.asOs(),
        fakeSem,
        fakeMutex,
        fakeTask,
        0x1234u,
        0x5678u,
        "VMX Serial Observer",
        "VSO Audio Controller",
        "VSO",
    };

    ASSERT_TRUE(vso_serial_usb_init(&dev, &cfg));
    EXPECT_TRUE(vso_serial_usb_is_present(&dev));
    EXPECT_FALSE(vso_serial_usb_is_ready(&dev));

    /* 1. Bus reset opens EP0 IN/OUT. */
    vso_serial_usb_on_reset_isr(&dev);
    EXPECT_EQ(pcd.opened_eps, std::vector<uint8_t>({ 0x00u, 0x80u }));

    /* 1b. GET_DESCRIPTOR(DEVICE) reflects configured VID/PID in little-endian order. */
    const uint8_t getDevDescSetup[8] = { 0x80u, 0x06u, 0x00u, 0x01u, 0x00u, 0x00u, 0x12u, 0x00u };
    vso_serial_usb_on_setup_isr(&dev, getDevDescSetup);
    ASSERT_FALSE(pcd.tx_log.empty());
    const auto &devDesc = pcd.tx_log.back().data;
    ASSERT_EQ(devDesc.size(), 18u);
    EXPECT_EQ(devDesc[8], 0x34u);
    EXPECT_EQ(devDesc[9], 0x12u);
    EXPECT_EQ(devDesc[10], 0x78u);
    EXPECT_EQ(devDesc[11], 0x56u);

    /* 2. GET_DESCRIPTOR(String 3 = Serial) encodes deterministic "VSO-<12 hex>" UTF-16LE. */
    const uint8_t getSerialSetup[8] = { 0x80u, 0x06u, 0x03u, 0x03u, 0x09u, 0x04u, 0x40u, 0x00u };
    vso_serial_usb_on_setup_isr(&dev, getSerialSetup);
    ASSERT_FALSE(pcd.tx_log.empty());
    const auto &serDesc = pcd.tx_log.back().data;
    ASSERT_EQ(serDesc.size(), 2u + 16u * 2u);
    std::string decodedSerial;
    for (size_t i = 2u; i < serDesc.size(); i += 2u)
    {
        decodedSerial.push_back(static_cast<char>(serDesc[i]));
    }
    EXPECT_EQ(decodedSerial.substr(0, 4), "VSO-");
    EXPECT_EQ(decodedSerial.size(), 16u);

    /* 3. SET_CONFIGURATION(1) configures CDC endpoints and posts CONFIGURED event. */
    const uint8_t setCfg1[8] = { 0x00u, 0x09u, 0x01u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u };
    vso_serial_usb_on_setup_isr(&dev, setCfg1);
    EXPECT_TRUE(vso_serial_usb_is_ready(&dev));
    EXPECT_FALSE(vso_serial_usb_is_dtr_active(&dev));
    EXPECT_EQ(vso_serial_usb_take_events(&dev), VSO_USB_EVENT_CONFIGURED);

    /* 4. CDC SET_CONTROL_LINE_STATE DTR=1 -> DTR_ASSERTED; DTR=0 -> DTR_DROPPED + EP flush. */
    const uint8_t dtrOn[8]  = { 0x21u, 0x22u, 0x01u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u };
    const uint8_t dtrOff[8] = { 0x21u, 0x22u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u };
    vso_serial_usb_on_setup_isr(&dev, dtrOn);
    EXPECT_TRUE(vso_serial_usb_is_dtr_active(&dev));
    EXPECT_EQ(vso_serial_usb_take_events(&dev), VSO_USB_EVENT_DTR_ASSERTED);

    pcd.flushed_eps.clear();
    vso_serial_usb_on_setup_isr(&dev, dtrOff);
    EXPECT_FALSE(vso_serial_usb_is_dtr_active(&dev));
    EXPECT_EQ(vso_serial_usb_take_events(&dev), VSO_USB_EVENT_DTR_DROPPED);
    EXPECT_EQ(pcd.flushed_eps, std::vector<uint8_t>({ 0x81u }));

    /* 5. Bulk OUT data arrives into ring buffer and wakes RX task. */
    ASSERT_NE(pcd.armed_rx_buf, nullptr);
    pcd.armed_rx_buf[0] = 0x5Au;
    pcd.armed_rx_buf[1] = 0xA5u;
    pcd.armed_rx_buf[2] = 0x00u;
    pcd.last_rx_count   = 3u;
    vso_serial_usb_on_data_out_isr(&dev, 1u);
    uint8_t rxRead[8]{};
    EXPECT_EQ(vso_serial_usb_read(&dev, rxRead, sizeof(rxRead)), 3u);
    EXPECT_EQ(rxRead[0], 0x5Au);
    EXPECT_EQ(rxRead[1], 0xA5u);
    EXPECT_EQ(rxRead[2], 0x00u);

    /* 6. Bulk IN write of exact 64-byte payload automatically triggers a ZLP before completing. */
    pcd.tx_log.clear();
    std::vector<uint8_t> exact64(64u, 0x7Eu);
    os.on_sem_take = [&]() {
        /* First DataIn completes the 64-byte packet -> driver queues ZLP; second completes ZLP. */
        vso_serial_usb_on_data_in_isr(&dev, 1u);
        vso_serial_usb_on_data_in_isr(&dev, 1u);
    };
    ASSERT_TRUE(vso_serial_usb_write(&dev, exact64.data(), exact64.size()));
    ASSERT_EQ(pcd.tx_log.size(), 2u);
    EXPECT_EQ(pcd.tx_log[0].ep_addr, 0x81u);
    EXPECT_EQ(pcd.tx_log[0].data.size(), 64u);
    EXPECT_EQ(pcd.tx_log[1].ep_addr, 0x81u);
    EXPECT_EQ(pcd.tx_log[1].data.size(), 0u); /* ZLP */
}

TEST(ClientDriversTest, DriversAutoCreatePrivateOsPrimitives)
{
    FakeOs   os;
    FakeGpio cs;
    FakeGpio dc;
    FakeGpio rst;
    FakeSpi  spi{ &cs, &dc, true, {} };
    FakeUart uartHw;
    FakeUsbPcd usbPcd;

    vso_st7789_dev_t lcd{};
    const vso_st7789_config_t lcdCfg = {
        nullptr, nullptr, nullptr, nullptr,
        spi.asHal(), cs.asHal(), dc.asHal(), rst.asHal(), os.asOs(), nullptr, 0u, 0u
    };
    ASSERT_TRUE(vso_st7789_init(&lcd, &lcdCfg));
    EXPECT_NE(lcd.dma_done_sem, nullptr);
    EXPECT_EQ(os.sems_created, 1);

    vso_serial_uart_dev_t uart{};
    const vso_serial_uart_config_t uartCfg = {
        nullptr, uartHw.asHal(), os.asOs(), nullptr, nullptr, nullptr, 0x00u
    };
    ASSERT_TRUE(vso_serial_uart_init(&uart, &uartCfg));
    EXPECT_NE(uart.tx_done_sem, nullptr);
    EXPECT_NE(uart.tx_mutex, nullptr);
    EXPECT_EQ(os.sems_created, 2);
    EXPECT_EQ(os.mutexes_created, 1);

    vso_serial_usb_dev_t usb{};
    const vso_serial_usb_config_t usbCfg = {
        nullptr, usbPcd.asHal(), os.asOs(), nullptr, nullptr, nullptr, 0x1234u, 0x5678u, nullptr, nullptr, nullptr
    };
    ASSERT_TRUE(vso_serial_usb_init(&usb, &usbCfg));
    EXPECT_NE(usb.tx_done_sem, nullptr);
    EXPECT_NE(usb.tx_mutex, nullptr);
    EXPECT_EQ(os.sems_created, 3);
    EXPECT_EQ(os.mutexes_created, 2);
}
