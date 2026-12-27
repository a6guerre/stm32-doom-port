#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <errno.h>

#include "usb_host.h"
#include "usbh_core.h"
#include "usbh_msc.h"

LOG_MODULE_REGISTER(usb_host);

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

int usb_host_get_geometry(uint32_t *sector_count, uint32_t *sector_size)
{
    MSC_LUNTypeDef info;

    if (!sector_count || !sector_size) {
        return -EINVAL;
    }

    if (!usb_host_is_ready() || !USBH_MSC_UnitIsReady(&host, 0)) {
        return -EAGAIN;
    }

    if (USBH_MSC_GetLUNInfo(&host, 0, &info) != USBH_OK ||
        info.capacity.block_size == 0U) {
        return -EIO;
    }

    /* ST stores the inclusive last LBA from READ CAPACITY(10). */
    if (info.capacity.block_nbr == UINT32_MAX) {
        return -EOVERFLOW;
    }

    *sector_count = info.capacity.block_nbr + 1U;
    *sector_size = info.capacity.block_size;
    return 0;
}

int usb_host_read_sectors(uint8_t *buf, uint32_t start_sector, uint32_t num_sectors)
{
    uint32_t sector_count, sector_size;

    if (!buf || num_sectors == 0U) {
        return -EINVAL;
    }

    int rc = usb_host_get_geometry(&sector_count, &sector_size);
    if (rc != 0) {
        return rc;
    }

    if (start_sector >= sector_count || num_sectors > sector_count - start_sector) {
        return -EINVAL;
    }

    /* READ(10) encodes the block count in two bytes. */
    if (num_sectors > UINT16_MAX) {
        return -EOVERFLOW;
    }

    if (USBH_MSC_Read(&host, 0, start_sector, buf, num_sectors) != USBH_OK) {
        return -EIO;
    }

    return 0;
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

    LOG_INF("Sector 0 read successfully (%u bytes)", info.capacity.block_size);
    return 0;
}
