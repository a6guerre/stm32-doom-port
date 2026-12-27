#include <errno.h>
#include <zephyr/drivers/disk.h>
#include <zephyr/logging/log.h>

#include "usb_disk.h"
#include "usb_host.h"

LOG_MODULE_REGISTER(usb_disk);

struct usb_disk_state {
    int status;
    uint32_t sector_count;
    uint32_t sector_size;
};

static struct usb_disk_state media = {
    .status = DISK_STATUS_UNINIT,
};

static int usb_disk_init(struct disk_info *disk)
{
    media.status = DISK_STATUS_UNINIT;
    int rc = usb_host_get_geometry(&media.sector_count, &media.sector_size);
    if (rc != 0) {
        LOG_ERR("Failed to obtain USB media geometry: %d", rc);
        return rc;
    }

    if (media.sector_size < CONFIG_FS_FATFS_MIN_SS || media.sector_size > CONFIG_FS_FATFS_MAX_SS) {
        LOG_ERR("Unsupported sector size: %u", media.sector_size);
        return -ENOTSUP;
    }

    LOG_INF("USB media: %u sectors of %u bytes", media.sector_count, media.sector_size);
    media.status = DISK_STATUS_OK;
    return 0;
}

static int usb_disk_status(struct disk_info *disk)
{
    return media.status;
}

static int usb_disk_read(struct disk_info *disk, uint8_t *buf,
                         uint32_t start_sector, uint32_t num_sectors)
{
    if (media.status != DISK_STATUS_OK)
    {
        return -EAGAIN;
    }

    return usb_host_read_sectors(buf, start_sector, num_sectors);
}

static int usb_disk_write(struct disk_info *disk, const uint8_t *buf,
                          uint32_t start_sector, uint32_t num_sectors)
{
    /* Keep the first bring-up read-only. */
    return -EROFS;
}

static int usb_disk_ioctl(struct disk_info *disk, uint8_t cmd, void *buf)
{
    switch (cmd) {
        case DISK_IOCTL_CTRL_INIT:
            return usb_disk_init(disk);

        case DISK_IOCTL_CTRL_DEINIT:
            /* Zephyr handles the reference count. Keep USB monitoring active. */
            media.status = DISK_STATUS_UNINIT;
            media.sector_count = 0U;
            media.sector_size = 0U;
            return 0;

        case DISK_IOCTL_GET_SECTOR_COUNT:
        case DISK_IOCTL_GET_SECTOR_SIZE:
        case DISK_IOCTL_GET_ERASE_BLOCK_SZ:
            if (buf == NULL) {
                return -EINVAL;
            }
            if (media.status != DISK_STATUS_OK || !usb_host_is_ready()) {
                return -EAGAIN;
            }

            if (cmd == DISK_IOCTL_GET_SECTOR_COUNT) {
                *(uint32_t *)buf = media.sector_count;
            } else if (cmd == DISK_IOCTL_GET_SECTOR_SIZE) {
                *(uint32_t *)buf = media.sector_size;
            } else {
                /* FatFs fallback in sectors when erase geometry is unknown. */
                *(uint32_t *)buf = 1U;
            }
            return 0;

        case DISK_IOCTL_CTRL_SYNC:
            /* Read-only media access leaves no pending writes to flush. */
            return media.status == DISK_STATUS_OK && usb_host_is_ready() ? 0 : -EAGAIN;

        default:
            return -ENOTSUP;
    }
}

static const struct disk_operations usb_disk_ops = {
    .init = usb_disk_init,
    .status = usb_disk_status,
    .read = usb_disk_read,
    .write = usb_disk_write,
    .ioctl = usb_disk_ioctl,
};

static struct disk_info usb_disk = {
    .name = USB_DISK_NAME,
    .ops = &usb_disk_ops,
};

int usb_disk_register(void)
{
    return disk_access_register(&usb_disk);
}
