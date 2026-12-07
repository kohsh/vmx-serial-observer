/**
 * @file host_hal_stub.c
 * @brief Host-build stub definitions for `vso::client_hal` factory and IRQ dispatch symbols.
 *
 * Allows standalone driver libraries (`vso::driver_*`) to own `vso_hal_*_obj_t`
 * instances and reference `vso_hal_*_create()` / `vso_hal_*_irq_handler()` while
 * linking cleanly into host unit tests (where tests inject fake `vso_hal_*_t` vtables).
 */
#include <vso/client_hal/gpio.h>
#include <vso/client_hal/pwm.h>
#include <vso/client_hal/quad_timer.h>
#include <vso/client_hal/spi.h>
#include <vso/client_hal/uart.h>
#include <vso/client_hal/usb_pcd.h>

bool vso_hal_gpio_create(vso_hal_gpio_obj_t *obj, const vso_hal_gpio_config_t *cfg)
{
    (void)obj;
    (void)cfg;
    return false;
}

bool vso_hal_gpio_configure_af(const vso_gpio_af_pin_t *af)
{
    (void)af;
    return false;
}

bool vso_hal_pwm_create(vso_hal_pwm_obj_t *obj, const vso_hal_pwm_config_t *cfg)
{
    (void)obj;
    (void)cfg;
    return false;
}

bool vso_hal_quad_timer_create(vso_hal_quad_timer_obj_t *obj, const vso_hal_quad_timer_config_t *cfg)
{
    (void)obj;
    (void)cfg;
    return false;
}

bool vso_hal_spi_create(vso_hal_spi_obj_t *obj, const vso_hal_spi_config_t *cfg)
{
    (void)obj;
    (void)cfg;
    return false;
}

void vso_hal_spi_dma_tx_irq_handler(vso_hal_spi_obj_t *obj)
{
    (void)obj;
}

void vso_hal_spi_irq_handler(vso_hal_spi_obj_t *obj)
{
    (void)obj;
}

bool vso_hal_uart_create(vso_hal_uart_obj_t *obj, const vso_hal_uart_config_t *cfg)
{
    (void)obj;
    (void)cfg;
    return false;
}

void vso_hal_uart_irq_handler(vso_hal_uart_obj_t *obj)
{
    (void)obj;
}

bool vso_hal_usb_pcd_create(vso_hal_usb_pcd_obj_t *obj, const vso_hal_usb_pcd_config_t *cfg)
{
    (void)obj;
    (void)cfg;
    return false;
}

void vso_hal_usb_pcd_irq_handler(vso_hal_usb_pcd_obj_t *obj)
{
    (void)obj;
}
