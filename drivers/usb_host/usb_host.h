#ifndef USB_HOST_H
#define USB_HOST_H

#include <stdbool.h>
#include <stdint.h>

int usb_host_init(void);
void usb_host_process(void);
bool usb_host_is_ready(void);
int usb_host_test_read(void);

/* LUN 0 block interface. Return zero on success or a negative errno. */
int usb_host_get_geometry(uint32_t *sector_count, uint32_t *sector_size);
int usb_host_read_sectors(uint8_t *buf, uint32_t start_sector, uint32_t num_sectors);

#endif
