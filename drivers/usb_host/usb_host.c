#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>

#include <errno.h>

#include "usb_host.h"
#include "usbh_core.h"
#include "usbh_msc.h"

LOG_MODULE_REGISTER(usb_host, LOG_LEVEL_DBG);

static USBH_HandleTypeDef host;
static uint8_t sector[4096] __aligned(4);

static void usb_host_event(USBH_HandleTypeDef *phost,
                           uint8_t event)
{
    switch (event) {
    case HOST_USER_CONNECTION:
        LOG_INF("USB device connected");
        break;

    case HOST_USER_DISCONNECTION:
        LOG_INF("USB device disconnected");
        break;

    case HOST_USER_CLASS_ACTIVE:
        LOG_INF("USB MSC class active");
        break;

    default:
        LOG_DBG("USB event: %u", event);
        break;
    }
}

int usb_host_init(void)
{
    if (USBH_Init(&host, usb_host_event, 0) != USBH_OK) {
        return -EIO;
    }

    if (USBH_RegisterClass(&host, USBH_MSC_CLASS) != USBH_OK) {
        return -EIO;
    }

    if (USBH_Start(&host) != USBH_OK) {
        return -EIO;
    }

    return 0;
}

void usb_host_process(void)
{
    USBH_Process(&host);
}

bool usb_host_is_ready(void)
{
    return USBH_MSC_IsReady(&host) != 0;
}

int usb_host_test_read(void)
{
    MSC_LUNTypeDef info;

    if (!usb_host_is_ready()) {
        LOG_ERR("MSC not ready");
        return -EAGAIN;
    }

    if (USBH_MSC_GetLUNInfo(&host, 0, &info) != USBH_OK) {
        LOG_ERR("Failed to retrieve LUN info");
        return -EIO;
    }

    LOG_INF("Block size: %u", info.capacity.block_size);
    LOG_INF("Block count: %u", info.capacity.block_nbr);

    if (info.capacity.block_size == 0 ||
        info.capacity.block_size > sizeof(sector)) {
        LOG_ERR("Unsupported block size: %u", info.capacity.block_size);
        return -EINVAL;
    }

    /* Read one block at LBA 0 on LUN 0. */
    USBH_StatusTypeDef status = USBH_MSC_Read(&host, 0, 0, sector, 1);

    if (status != USBH_OK) {
        LOG_ERR("Sector read failed: %d", status);
        return -EIO;
    }

    LOG_INF("Sector 0 successfully read!");
    LOG_HEXDUMP_INF(sector, MIN(info.capacity.block_size, 64U), "First 64 bytes");

    if (info.capacity.block_size >= 512) {
        LOG_INF("Boot signature: %02x %02x", sector[510], sector[511]);
    }

    return 0;
}
