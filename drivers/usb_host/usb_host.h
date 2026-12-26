#ifndef USB_HOST_H
#define USB_HOST_H

#include <stdbool.h>

int usb_host_init(void);
void usb_host_process(void);
bool usb_host_is_ready(void);
int usb_host_test_read(void);

#endif
