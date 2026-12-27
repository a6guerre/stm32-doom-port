#ifndef USB_DISK_H
#define USB_DISK_H

#define USB_DISK_NAME "USB"

/* Register the disk once. Media readiness is checked separately. */
int usb_disk_register(void);

#endif
