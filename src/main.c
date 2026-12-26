#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "usb_host.h"

LOG_MODULE_REGISTER(main);

static const struct gpio_dt_spec heartbeat = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);

int main(void)
{
    bool blink = gpio_is_ready_dt(&heartbeat) &&
                 gpio_pin_configure_dt(&heartbeat, GPIO_OUTPUT_INACTIVE) == 0;
    if (!blink) {
        LOG_WRN("Heartbeat LED unavailable");
    }

    LOG_INF("Starting USB host");

    int ret = usb_host_init();

    if (ret != 0) {
        LOG_ERR("USB host init failed: %d", ret);
        return ret;
    }

    LOG_INF("USB host initialized");

    bool was_ready = false;
    int64_t last_toggle = k_uptime_get();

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

        if (blink && k_uptime_get() - last_toggle >= 500) {
            last_toggle = k_uptime_get();
            if (gpio_pin_toggle_dt(&heartbeat) != 0) {
                LOG_WRN("Heartbeat LED toggle failed");
                blink = false;
            }
        }

        k_busy_wait(1000U);
        /* Let the equal-priority logger run without sleeping the USB thread. */
        k_yield();
    }

    return 0;
}
