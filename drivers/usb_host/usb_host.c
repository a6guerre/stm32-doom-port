#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>

#include <errno.h>

#include "usb_host.h"
#include "stm32f4xx_hal.h"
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

static void log_setup_registers(void)
{
    /* Sample before logging. The HAL may already have halted the channel. */
    uint32_t USBx_BASE = (uint32_t)USB_OTG_HS;
    uint32_t channel = USBx_HC(0)->HCCHAR;
    uint32_t size = USBx_HC(0)->HCTSIZ;
    uint32_t port = USBx_HPRT0;
    uint32_t cfg = USBx_HOST->HCFG;
    uint32_t interval = USBx_HOST->HFIR;
    uint32_t clocks = RCC->AHB1ENR;
    uint32_t sleep = RCC->AHB1LPENR;
    static const char *const phy_clock[] = {"30/60 MHz", "48 MHz", "6 MHz", "reserved"};
    static const char *const speed[] = {"high", "full", "low", "reserved"};
    static const char *const pid[] = {"DATA0", "DATA2", "DATA1", "SETUP"};

    LOG_INF("HCFG=%08x FSLSPCS=%s FSLSS=%u HFIR=%08x interval=%lu",
            cfg, phy_clock[FIELD_GET(USB_OTG_HCFG_FSLSPCS, cfg)],
            !!(cfg & USB_OTG_HCFG_FSLSS), interval, FIELD_GET(USB_OTG_HFIR_FRIVL, interval));
    LOG_INF("HPRT=%08x speed=%s connected=%u enabled=%u power=%u reset=%u overcurrent=%u",
            port, speed[FIELD_GET(USB_OTG_HPRT_PSPD, port)],
            !!(port & USB_OTG_HPRT_PCSTS), !!(port & USB_OTG_HPRT_PENA),
            !!(port & USB_OTG_HPRT_PPWR), !!(port & USB_OTG_HPRT_PRST),
            !!(port & USB_OTG_HPRT_POCA));
    LOG_INF("HCCHAR0=%08x addr=%lu ep=%lu %s type=%lu mps=%lu low_speed=%u enabled=%u",
            channel, FIELD_GET(USB_OTG_HCCHAR_DAD, channel),
            FIELD_GET(USB_OTG_HCCHAR_EPNUM, channel),
            channel & USB_OTG_HCCHAR_EPDIR ? "IN" : "OUT",
            FIELD_GET(USB_OTG_HCCHAR_EPTYP, channel), FIELD_GET(USB_OTG_HCCHAR_MPSIZ, channel),
            !!(channel & USB_OTG_HCCHAR_LSDEV), !!(channel & USB_OTG_HCCHAR_CHENA));
    LOG_INF("HCTSIZ0=%08x PID=%s packets=%lu bytes=%lu", size,
            pid[FIELD_GET(USB_OTG_HCTSIZ_DPID, size)],
            FIELD_GET(USB_OTG_HCTSIZ_PKTCNT, size), FIELD_GET(USB_OTG_HCTSIZ_XFRSIZ, size));
    LOG_INF("AHB1ENR=%08x OTGHS=%u ULPI=%u AHB1LPENR=%08x sleep_OTGHS=%u sleep_ULPI=%u",
            clocks, !!(clocks & RCC_AHB1ENR_OTGHSEN), !!(clocks & RCC_AHB1ENR_OTGHSULPIEN),
            sleep, !!(sleep & RCC_AHB1LPENR_OTGHSLPEN), !!(sleep & RCC_AHB1LPENR_OTGHSULPILPEN));
}

void usb_host_process(void)
{
    CTRL_StateTypeDef stage = host.Control.state;
    USBH_Process(&host);

    /* Capture the failed stage before the next poll retries the request. */
    if (host.Control.state != CTRL_ERROR || stage == CTRL_ERROR) {
        return;
    }

    const char *name;
    uint8_t pipe = host.Control.pipe_out;
    switch (stage) {
    case CTRL_SETUP_WAIT:
        name = "SETUP";
        break;
    case CTRL_DATA_IN_WAIT:
        name = "DATA IN";
        pipe = host.Control.pipe_in;
        break;
    case CTRL_DATA_OUT_WAIT:
        name = "DATA OUT";
        break;
    case CTRL_STATUS_IN_WAIT:
        name = "STATUS IN";
        pipe = host.Control.pipe_in;
        break;
    case CTRL_STATUS_OUT_WAIT:
        name = "STATUS OUT";
        break;
    default:
        LOG_ERR("EP0 unexpected transition %u -> CTRL_ERROR", stage);
        return;
    }

    HCD_HandleTypeDef *hcd = host.pData;
    const USB_Setup_TypeDef *setup = &host.Control.setup;
    if (pipe == 0U) {
        uint32_t flags = usb_hcint0_snapshot();
        if (stage == CTRL_SETUP_WAIT && host.Control.errorcount == 0U) {
            log_setup_registers();
        }
#define HC_FLAG(bit) ((flags & USB_OTG_HCINT_##bit) ? " " #bit : "")
        LOG_ERR("HCINT0=0x%08x%s%s%s%s%s%s%s%s%s%s%s", flags,
                HC_FLAG(XFRC), HC_FLAG(CHH), HC_FLAG(AHBERR), HC_FLAG(STALL),
                HC_FLAG(NAK), HC_FLAG(ACK), HC_FLAG(NYET), HC_FLAG(TXERR),
                HC_FLAG(BBERR), HC_FLAG(FRMOR), HC_FLAG(DTERR));
#undef HC_FLAG
    }
    LOG_ERR("EP0 %s attempt=%u pipe=%u URB=%u HC=%u bytes=%u",
            name, host.Control.errorcount + 1U, pipe,
            USBH_LL_GetURBState(&host, pipe), hcd->hc[pipe].state,
            USBH_LL_GetLastXferSize(&host, pipe));
    if (host.Control.errorcount == 0U) {
        LOG_ERR("EP0 enum=%u addr=%u mps=%u type=%02x req=%02x value=%04x index=%04x len=%u",
                host.EnumState, host.device.address, host.Control.pipe_size,
                setup->b.bmRequestType, setup->b.bRequest, setup->b.wValue.w,
                setup->b.wIndex.w, setup->b.wLength.w);
    }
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
