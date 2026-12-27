set(USBH_ROOT
    ${WEST_TOPDIR}/modules/lib/stm32_usb_host
)

target_include_directories(app PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${USBH_ROOT}/Core/Inc
    ${USBH_ROOT}/Class/MSC/Inc
)

target_sources(app PRIVATE
    usb_host.c
    usb_disk.c
    usbh_conf.c
    ${USBH_ROOT}/Core/Src/usbh_core.c
    ${USBH_ROOT}/Core/Src/usbh_ctlreq.c
    ${USBH_ROOT}/Core/Src/usbh_ioreq.c
    ${USBH_ROOT}/Core/Src/usbh_pipes.c

    ${USBH_ROOT}/Class/MSC/Src/usbh_msc.c
    ${USBH_ROOT}/Class/MSC/Src/usbh_msc_bot.c
    ${USBH_ROOT}/Class/MSC/Src/usbh_msc_scsi.c
)
