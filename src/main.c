#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <stm32f4xx.h>

#include "usb_host.h"

LOG_MODULE_REGISTER(main);

extern volatile uint32_t usb_irq_count;
extern volatile uint32_t usb_sof_count;

int main(void)
{
    LOG_INF("Starting USB host");

    int ret = usb_host_init();

    if (ret != 0) {
        LOG_ERR("USB host init failed: %d", ret);
        return ret;
    }

    LOG_INF("USB host initialized");

    /* Diagnostic override: unmask the five USB host interrupt sources once. */
    uint32_t mask_before = USB_OTG_HS->GINTMSK;
    USB_OTG_HS->GINTMSK |= USB_OTG_GINTMSK_SOFM | USB_OTG_GINTMSK_RXFLVLM |
                           USB_OTG_GINTMSK_PRTIM | USB_OTG_GINTMSK_HCIM |
                           USB_OTG_GINTMSK_DISCINT;
    LOG_INF("GINTMSK: 0x%08x -> 0x%08x", mask_before, USB_OTG_HS->GINTMSK);

    bool was_ready = false;
    int64_t last_log = k_uptime_get();

    while (1) {
        usb_host_process();

        bool ready = usb_host_is_ready();

        if (ready && !was_ready) {
            LOG_INF("USB mass storage ready");
            usb_host_test_read();
        }

        if (!ready && was_ready) {
            LOG_INF("USB mass storage no longer ready");
        }

        was_ready = ready;

        int64_t now = k_uptime_get();
        if (now - last_log >= 1000) {
            LOG_INF("USB IRQ: %u, SOF: %u", usb_irq_count, usb_sof_count);
            last_log = now;
        }

        k_msleep(1);
    }

    return 0;
}
