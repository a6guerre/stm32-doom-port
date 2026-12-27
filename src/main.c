#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/storage/disk_access.h>
#include <zephyr/sys/byteorder.h>
#include <ff.h>
#include <string.h>

#include "usb_disk.h"
#include "usb_host.h"

LOG_MODULE_REGISTER(main);

static const struct gpio_dt_spec heartbeat = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);

#define USB_VOLUME USB_DISK_NAME ":"
#define WAD_PATH USB_VOLUME "/DOOM1.WAD"

static void test_wad_read(void)
{
    static FATFS volume;
    FIL file;
    uint8_t header[12];
    UINT bytes_read = 0;

    FRESULT res = f_mount(&volume, USB_VOLUME, 1);
    if (res != FR_OK) {
        LOG_ERR("f_mount failed: %d", res);
        goto unmount;
    }
    LOG_INF("Mounted " USB_VOLUME " read-only");

    res = f_open(&file, WAD_PATH, FA_READ);
    if (res != FR_OK) {
        LOG_ERR("f_open " WAD_PATH " failed: %d", res);
        goto unmount;
    }

    res = f_read(&file, header, sizeof(header), &bytes_read);
    if (res != FR_OK || bytes_read != sizeof(header)) {
        LOG_ERR("DOOM1.WAD header read failed: result=%d bytes=%u", res, bytes_read);
    } else if (memcmp(header, "IWAD", 4) != 0) {
        LOG_ERR("DOOM1.WAD does not start with IWAD");
    } else {
        LOG_INF("DOOM1.WAD: %u bytes, IWAD, %u lumps, directory offset %u",
                (uint32_t)f_size(&file), sys_get_le32(header + 4), sys_get_le32(header + 8));
    }

    res = f_close(&file);
    if (res != FR_OK) {
        LOG_ERR("f_close failed: %d", res);
    }

unmount:
    /* FatFs can register the volume and initialize the disk even if probing fails. */
    res = f_mount(NULL, USB_VOLUME, 0);
    if (res != FR_OK) {
        LOG_ERR("Unmount failed: %d", res);
    }
    if (disk_access_status(USB_DISK_NAME) == DISK_STATUS_OK) {
        int rc = disk_access_ioctl(USB_DISK_NAME, DISK_IOCTL_CTRL_DEINIT, NULL);
        if (rc != 0) {
            LOG_ERR("Disk deinit failed: %d", rc);
        }
    }
}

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

    ret = usb_disk_register();
    if (ret != 0) {
        LOG_ERR("USB disk registration failed: %d", ret);
        return ret;
    }

    bool was_ready = false;
    int64_t last_toggle = k_uptime_get();

    while (1) {
        usb_host_process();

        bool ready = usb_host_is_ready();

        if (ready && !was_ready) {
            LOG_INF("USB mass storage ready");
            if (usb_host_test_read() == 0) {
                test_wad_read();
            }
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
