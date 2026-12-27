# From a USB plug to a file read on the STM32F429I-DISC1

**What works today.** The board enumerated a flash drive, activated Mass Storage Class (MSC), and read 512 bytes from logical block address (LBA) 0. The first test reported `55 aa` at byte offsets 510 and 511. A later run with deferred logging reached the same successful read at 977 ms after boot. These are observations from one drive. We have yet to establish its partition layout, mount FAT32 or read a file through Zephyr.

**How to use these notes.** Start with the [USB trace](#1-usb-host-mode-and-the-first-request). Follow it in the [function map](#4-usb-function-map), then use the [disk exercises](#8-read-only-bring-up-plan) as separate checkpoints. The code references target this project's [west.yml](west.yml) and Zephyr 3.7.0. Paths starting with `../` assume the workspace layout in [README.md](README.md).

> **Before the first mount**, disable automatic formatting and use read-only access. The current build enables `CONFIG_FS_FATFS_MOUNT_MKFS`. The existing raw read never calls the mount code. See [First mount](#7-first-mount-without-writing-to-the-drive).

## 1. USB host mode and the first request

### Who initiates traffic?

The PC talks to ST-LINK for debugging. On the other USB connector, CN6, the **STM32** is the host and the flash drive is the device. The host supplies VBUS, resets the port, assigns an address, chooses a configuration and schedules every transaction. Even a drive with data ready must wait for an IN token.

The OTG controller can take either role. This application forces host mode. Three pieces of hardware have different jobs.

| Piece | In this build | What to look for |
|---|---|---|
| Power switch | PC4 low enables the board's external 5 V switch. PB13 senses VBUS. | The controller also has an internal port-power bit, HPRT.PPWR. Neither bit measures voltage at the drive under load. |
| PHY, the electrical transceiver | Embedded full-speed PHY on PB14 D− and PB15 D+, AF12 | A full-speed device signals attachment with a D+ pull-up. The host senses the line state. |
| OTG_HS controller | Builds packets, tracks frames and runs host channels | The block is named HS. This board uses its embedded 12 Mbit/s PHY. High speed would require an external ULPI PHY. |

ST's exact-board example also sets `HCD_SPEED_HIGH` together with `HCD_PHY_EMBEDDED`. The former alone cannot provide 480 Mbit/s. Our enabled port reported full speed. The board's 8 MHz HSE, PLLM 8, PLLN 336 and PLLQ 7 nominally yield 48 MHz. That is the clock feeding the PHY. At 48,000 clock cycles per frame, a full-speed frame lasts 1 ms. The controller generates Start of Frame (SOF) in hardware. The 1 ms delay in main does not generate SOFs.

### Five terms to distinguish while reading the source

| Term | Meaning | Example from this drive |
|---|---|---|
| Endpoint | Addressable source or sink on the device. Directions are from the host's perspective. | Endpoint zero (EP0) handles control requests in both directions. MSC also uses bulk IN and OUT endpoints. |
| Pipe | Host software's association with an endpoint | ST allocates separate EP0 IN and OUT pipes. |
| Host channel | Hardware resources the controller uses for a transaction | ST uses the pipe index to select a channel. Pipe 0 happened to be EP0 OUT here. |
| Transaction | One bus exchange, typically a token, optional data and a handshake | A SETUP token, a DATA0 packet containing eight bytes, then an ACK. |
| Transfer | A complete operation made of one or more transactions | A control transfer reads a descriptor. A bulk transfer can carry a whole sector across many packets. |

An interrupt reports progress on a channel. The middleware polls a **USB request block** (URB) state to learn the result. A halted channel can be reused. A HAL channel halt and an endpoint STALL have different meanings.

### Decode the SETUP request that failed

Our old log printed `type=80 req=06 value=0100 index=0000 len=8`. Reconstruct the eight setup bytes in USB little-endian order.

```text
80 06 00 01 00 00 08 00
│  │  └─┬─┘ └─┬─┘ └─┬─┘
│  │    │     │     └─ wLength = 8 bytes requested
│  │    │     └─────── wIndex = 0
│  │    └───────────── wValue = 0x0100, device descriptor, index 0
│  └────────────────── bRequest = GET_DESCRIPTOR
└───────────────────── bmRequestType = device to host, standard, device recipient
```

The request travels on EP0 at device address zero. There are **two different eights**. Every SETUP payload is eight bytes. This particular request asks for eight bytes back because descriptor byte 7 contains `bMaxPacketSize0`. That lets the host configure EP0 before asking for the full 18-byte descriptor.

| Stage | Successful traffic for this request | What it establishes |
|---|---|---|
| SETUP | Host sends SETUP and DATA0, device ACKs | The device accepted the request. |
| DATA | Host issues IN, device returns DATA1, host ACKs | The host receives the first descriptor bytes. |
| STATUS | Host sends OUT with a zero-length DATA1 packet, device ACKs | The control transfer completes. |

The direction bit describes the data stage. SETUP always goes out. A request such as SET_ADDRESS has no data stage and finishes with an IN status transaction. The new address takes effect after the status stage succeeds.

**Reading exercise.** In `usbh_ctlreq.c`, find `CTRL_SETUP_WAIT`. Which URB result allows the code to inspect the direction bit? Why would changing the descriptor parser have no effect on the TXERR observed at this stage?

## 2. How the host makes progress

Two execution paths meet in the host handle. Follow one call down and one interrupt back up.

```text
Main thread                                          Interrupt context
usb_host_process()                                   OTG_HS IRQ
  USBH_Process()                                       usb_hcd_isr()
    advance host / enumeration / class state             HAL_HCD_IRQHandler()
    submit a request through a pipe                     record channel result
    return if still busy                                invoke connection / SOF callbacks
next poll reads the state  <--------------------------  update shared host state
```

The port uses ST's host middleware with `USBH_USE_OS=0` inside a Zephyr thread. Zephyr supplies scheduling, memory allocation, logging and IRQ registration. ST owns the USB controller. The [board overlay](boards/stm32f429i_disc1.overlay) disables Zephyr's OTG_HS device node so a second driver does not claim it.

There are three nested state machines during enumeration. Their calls span multiple passes through main.

1. `host.gState` tracks attachment, reset, enumeration, configuration and the active class.
2. `host.EnumState` selects the current descriptor or address request.
3. `host.Control.state` tracks SETUP, DATA, STATUS, waits and retries within that request.

After reset the device responds at address 0. This middleware reads the first eight descriptor bytes, then the full device descriptor, assigns address 1, reads the configuration header and its full descriptor tree, and requests available strings. A **configuration** groups interfaces. An **interface** advertises a function and its endpoints. The host selects a configuration with SET_CONFIGURATION and binds the matching class driver. ST's “Enumeration done” message precedes some of those steps. Readiness for disk I/O comes later.

### What the bring-up failures taught us

| Observation | Supported conclusion | Limit of the evidence |
|---|---|---|
| HPRT.PCDET set, IRQ count zero, GINTMSK zero | The core saw attachment while the relevant interrupts were masked. | Attachment alone cannot establish working data transfers. |
| `hhcd.State` reported error and FIFO registers retained reset values | Host initialization had failed. The middleware discarded the return from `USBH_LL_Init()`. | The app's “initialized” message alone cannot confirm HAL success. |
| CMOD stayed zero through the 200 ms polling window. With busy waits it was one at the 70 ms sample. | Host-mode selection now completes and the HAL programs `GINTMSK=0xA3200018` itself. | This bounds the observed transition. The exact clock or sleep mechanism remains open. |
| HCINT0 accumulated `0x82`, CHH and TXERR. URB went NOTREADY, NOTREADY, ERROR. | A transaction error occurred during SETUP. The HAL exposed a halted channel after handling it. | These flags cannot distinguish a missing handshake from all other electrical or timing faults. |
| Successful read with reset busy waits and immediate logs, then with deferred logs and yielding | The current configuration supports this read with deferred logging. | Several timing changes interacted. We did not isolate every cause of the earlier apparent hangs. |

The fork retains busy waits for the mode poll and port reset assertion/recovery. The app also busy-waits in `USBH_Delay()` and between polls. `k_yield()` lets the equal-priority log thread run. Busy waiting still consumes CPU time. The clock investigation is backlogged. For raw register interpretation see [the interrupt guide](usb_interrupts_debug.md). Its temporary ISR counters and traces have since been removed. Recheck any RAM address against the current ELF.

## 3. From MSC to one sector

The drive's interface reported class `08` (mass storage), subclass `06` (SCSI transparent commands) and protocol `50` (Bulk-Only Transport, BOT), all hexadecimal. These fields tell the host how to communicate with the interface. They give no information about the filesystem.

**Logical unit number (LUN)** selects a storage unit behind the interface. GET_MAX_LUN is a class-specific request on EP0. A highest LUN of zero means one unit. ST then uses SCSI INQUIRY for identification, TEST UNIT READY for readiness, and READ CAPACITY(10) for geometry. REQUEST SENSE can provide details after a failed command.

A successful call to `USBH_MSC_Read(&host, 0, 0, sector, 1)` requests one block from LUN 0, LBA 0. BOT wraps the SCSI command in three phases.

| Direction | Bytes in this example | Contents |
|---|---:|---|
| Bulk OUT | 31 | Command Block Wrapper (CBW) with a tag, direction, expected byte count, LUN and READ(10) command |
| Bulk IN | 512 | Sector data. With a 64-byte bulk endpoint maximum this takes eight full data packets. |
| Bulk IN | 13 | Command Status Wrapper (CSW) with the matching tag, residue and command status |

The SCSI READ(10) command bytes for this example are `28 00 00 00 00 00 00 00 01 00`. The four LBA bytes and two transfer-length bytes use big-endian order. Here the length is **one block**. The CBW advertises **512 bytes**. The read buffer must accommodate the entire request. Packet size, sector size and file length are independent.

**Capacity correction.** The pinned `USBH_MSC_SCSI_ReadCapacity()` stores the last inclusive LBA in `capacity.block_nbr`. For this drive, LBAs 0 through 30,719,999 give 30,720,000 sectors. At 512 bytes each that is 15,728,640,000 bytes. ST's old 2,843,737,600-byte log came from multiplying the last LBA by 512 in 32 bits. Widen before adding and multiplying. A READ CAPACITY(10) response of `0xffffffff` requires handling larger-capacity media separately.

## 4. USB function map

Use these source roots from the project directory. Search for the symbol names so line-number changes do not break the tour.

| Label | Location |
|---|---|
| App | [src/main.c](src/main.c), [usb_host.c](drivers/usb_host/usb_host.c) |
| Glue | [usbh_conf.c](drivers/usb_host/usbh_conf.c), [usbh_conf.h](drivers/usb_host/usbh_conf.h) |
| Core | `../modules/lib/stm32_usb_host/Core/Src/` |
| MSC | `../modules/lib/stm32_usb_host/Class/MSC/Src/` |
| HAL | `../modules/hal/stm32/stm32cube/stm32f4xx/drivers/src/` |

### Before the first packet

| Call or source landmark | What it does for the protocol |
|---|---|
| App `main()` → `usb_host_init()` → Core `USBH_Init()` | Creates the host state and registers `usb_host_event()`. Calls the low-level init hook. No descriptor has been requested. |
| Glue `USBH_LL_Init()` → `HAL_HCD_Init()` | Selects OTG_HS, 11 channels, embedded PHY and non-DMA operation. Links the middleware and controller handles via `pData`. |
| Glue `HAL_HCD_MspInit()` | Sets GPIO alternate functions, VBUS switch, peripheral clock and IRQ routing. |
| HAL `USB_CoreInit()` → `USB_CoreReset()` | Selects the PHY, resets the local controller and powers the transceiver. A bus reset of the drive happens later. |
| HAL `USB_SetCurrentMode()` | Sets FHMOD and polls CMOD. A failure returns before host FIFOs and masks are configured. |
| HAL `USB_HostInit()` | Configures host registers, FIFO allocation, channel interrupt state and GINTMSK. |
| Glue `USBH_LL_SetTimer()` call and `HAL_HCD_SOF_Callback()` | Seed the middleware clock and advance it via `USBH_LL_IncTimer()` on SOF. |
| Core `USBH_RegisterClass()` | Adds the MSC driver to the host's candidate list. This is local registration. |
| Core `USBH_Start()` → Glue `USBH_LL_Start()` → `HAL_HCD_Start()` | Requests controller port power via `USB_DriveVbus()` and enables global USB interrupts. |
| Glue `USBH_LL_DriverVBUS()` | Switches the board's 5 V supply via PC4 and allows it to settle. |

### From attach to data

| Call or source landmark | Bus event or state change |
|---|---|
| Glue `HAL_HCD_Connect_Callback()` → `USBH_LL_Connect()` | Records physical attachment for the next host poll. |
| Core `USBH_Process()` → Glue `USBH_LL_ResetPort()` → HAL `HAL_HCD_ResetPort()` → `USB_ResetPort()` | Debounces attachment, asserts port reset for 100 ms and waits 10 ms after release in this implementation. |
| `HAL_HCD_PortEnabled_Callback()` → `USBH_LL_PortEnabled()`, `USBH_LL_GetSpeed()` | Reports port readiness and reads the negotiated speed. The app's connection log follows port enable. |
| `USBH_AllocPipe()`, `USBH_OpenPipe()` → `USBH_LL_OpenPipe()` → `HAL_HCD_HC_Init()` | Programs channel direction, endpoint type, address, speed and packet size. EP0 is reopened as the host learns its size and address. |
| Core `usbh_core.c`, `USBH_HandleEnum()` | Calls `USBH_Get_DevDesc()`, `USBH_SetAddress()`, `USBH_Get_CfgDesc()` and `USBH_Get_StringDesc()`. |
| Core `usbh_ctlreq.c`, `USBH_GetDescriptor()` → `USBH_CtlReq()` → `USBH_HandleControl()` | Builds the request and advances control stages. `CTRL_ERROR` performs retries. Event 6 reports exhausted recovery. |
| Core `usbh_ioreq.c`, `USBH_CtlSendSetup()`, `USBH_CtlReceiveData()`, `USBH_CtlSendData()` | Translate the control stage into a pipe request. Bulk helpers later use the same low-level submission path. |
| Glue `USBH_LL_SubmitURB()` → `HAL_HCD_HC_SubmitRequest()` → `USB_HC_StartXfer()` | Starts channel traffic. `USBH_LL_GetURBState()` and `USBH_LL_GetLastXferSize()` report results. Get/set toggle hooks maintain DATA0/DATA1 sequencing. |
| Core `USBH_SetCfg()`, conditional `USBH_SetFeature()` | Selects the configuration and optionally enables remote wakeup when advertised. |
| MSC `USBH_MSC_InterfaceInit()` | Finds and selects the matching interface, opens its bulk pipes, initializes BOT. |
| MSC `USBH_MSC_ClassRequest()` → `USBH_MSC_BOT_REQ_GetMaxLUN()`, then `USBH_MSC_Process()` | Discovers units and runs the SCSI readiness and capacity sequence. |
| App `usb_host_is_ready()` → `USBH_MSC_IsReady()` | Detects the class idle state. Main triggers `usb_host_test_read()` on the rising edge. Check the specific LUN separately in a disk driver. |
| MSC `USBH_MSC_Read()` → `USBH_MSC_SCSI_Read()` → `USBH_MSC_BOT_Process()` | Builds READ(10) and advances CBW, data and CSW. `USBH_MSC_FinishRdWr()` drives completion synchronously while interrupts update results. |
| Glue disconnect and port-disabled callbacks, MSC `USBH_MSC_InterfaceDeInit()` | Report loss of the device and release class pipes. Higher layers must invalidate any mount and open files. |

**Trace it yourself.** Start at `USBH_Get_DevDesc(phost, 8U)`. Follow the request until you find where the SETUP PID is selected. Then follow a sector read until both paths reach the same HAL function. Which fields are different?

## 5. Zephyr Disk Access and the missing adapter

Imagine asking for bytes 500 through 539 of a file. The application knows a filename and byte offset. The flash drive understands numbered blocks. **FatFs translates file offsets to sectors. Zephyr Disk Access routes sector requests to a named driver. The MSC adapter turns those requests into SCSI reads.** Only the filesystem needs to know where the file lives.

```text
Proposed read path                                  Unit at this boundary
────────────────────────────────────────────────────────────────────────
Application    fs_open("/USB:/TEST.BIN"), fs_read   path, offset, byte count
Zephyr VFS     routes by mount point /USB:          file handle
FatFs          f_open, f_read, FAT chain, cache     file clusters → sectors
zfs_diskio.c   disk_read(pdrv, buf, sector, count)  numeric drive, sectors
Disk Access    disk_access_read("USB", ...)         disk name, LBA, count
   ↓
[To implement] struct disk_operations.read          validate, translate errors
   ↓
ST MSC         USBH_MSC_Read(&host, 0, ...)          LUN, LBA, count
SCSI / BOT     READ(10) in CBW → data → CSW         blocks carried as bytes
USB host       bulk transactions on IN and OUT     endpoint packets
Flash drive    controller maps logical blocks to its internal storage
```

The arrows depict a cache miss. A cache hit can satisfy a file read without any USB traffic. A single file read can also require multiple disk reads for metadata and data.

### The driver contract in Zephyr 3.7

[prj.conf](prj.conf) already enables Disk Access, disks, filesystems and Elm FatFs. The project still needs to **register a disk backed by the existing MSC host**. A sensible first design is one persistent `struct disk_info` named `USB`, one `struct disk_operations` table, and LUN 0. Keep the private ST handle in the host module. Expose small operations for readiness, geometry and block reads. The driver can use those operations without knowing the HAL handle layout.

Read `../zephyr/include/zephyr/drivers/disk.h` alongside `../zephyr/subsys/disk/disk_access.c`. Follow the lookup by name before writing a callback.

| Operation | Suggested behavior for the first read-only driver |
|---|---|
| `disk_access_register()` | Register the persistent object once. Registration makes a name discoverable. It says nothing about media presence. |
| `.init` and `.ioctl(DISK_IOCTL_CTRL_INIT)` | Share a helper. Require an active class, usable LUN 0 and valid geometry. Return an error promptly if absent. Main must remain free to advance enumeration. |
| `.status` | Return `DISK_STATUS_OK` (zero) when usable. Distinguish missing media from uninitialized media with status flags. |
| `.read` | Accept a destination, starting sector and sector count. Check bounds, call MSC, return zero only on complete success. Convert failures to a negative errno such as `-EIO`. |
| `.write` | Reject writes explicitly with `-EROFS` during read-only bring-up. |
| `DISK_IOCTL_GET_SECTOR_SIZE` | Write bytes per sector into a `uint32_t`. This drive reports 512. |
| `DISK_IOCTL_GET_SECTOR_COUNT` | Write the number of addressable sectors into a `uint32_t`. Validate representability before narrowing. |
| `DISK_IOCTL_GET_ERASE_BLOCK_SZ` | Units are sectors per erase block. Never infer flash erase geometry from the USB packet size. FatFs accepts 1 when unknown. |
| `DISK_IOCTL_CTRL_SYNC` | For a usable read-only disk with no pending writes, there is nothing to flush. Revisit this before supporting writes. |
| `DISK_IOCTL_CTRL_DEINIT` | Release disk resources on the last reference. Keep host monitoring available for the next insertion. |

**Two easy traps in this checkout**

1. `disk_access_init("USB")` reaches `.init`. FatFs's `disk_initialize()` goes through `disk_ioctl(CTRL_POWER)` and `disk_access_ioctl(..., DISK_IOCTL_CTRL_INIT, ...)`, which reaches `.ioctl` on the first reference. The disk layer reference-counts both paths. Balance a standalone init with a deinit **before** testing mount. An outstanding reference can hide a missing ioctl handler. Normal `fs_unmount()` calls the corresponding deinit through Zephyr's FatFs adapter.
2. In `../zephyr/modules/fatfs/zfs_diskio.c`, `disk_status()` translates *any* nonzero status into `STA_NOINIT`. Returning only `DISK_STATUS_WR_PROTECT` for a healthy drive can therefore break reads. For a software read-only policy, enforce it in mount flags and the write callback. Preserve actual media errors.

### Bounds, buffers and time

- Validate a nonempty range with `start < total` and `count <= total - start`. This avoids overflow in `start + count`. For this drive `(30719999, 1)` is valid and `(30719999, 2)` is out of range.
- The one-block test owns a 4096-byte aligned buffer. A disk callback receives the caller's buffer, which may be unaligned. Check the low-level copy path before assuming alignment. A one-sector bounce buffer is an option if needed. Avoid a large temporary on the 4096-byte main stack.
- READ(10) has a 16-bit block count. Split large requests before the count narrows and respect any smaller transport or buffer limit. A single-sector baseline is useful, but benchmark multi-sector requests before deciding on a permanent policy.
- `USBH_MSC_Read()` blocks while its internal transfer state machine runs. Its timeout uses `phost->Timer`, advanced by SOF. Do not mask USB interrupts while waiting. A stalled timer can undermine the timeout. Start with one thread owning host processing and reads. If adding workers later, serialize access to the shared handle and account for unplug during I/O.

## 6. FAT32 on the medium and FatFs in RAM

**FAT32** describes bytes stored on a volume. **FatFs** is the library interpreting them. **Zephyr VFS** selects a mounted filesystem for a path. **USB MSC** exposes logical blocks regardless of how those blocks are formatted. A drive can pass every USB test and still contain an unsupported, damaged or empty volume.

### What lives at sector zero?

A partitioned disk may have a master boot record (MBR) at LBA 0. A volume formatted directly on the disk can have its volume boot record there instead. Both can end in `55 aa`. The bytes we saw resemble boot code, and the first 64 bytes do not include the MBR partition table. The signature alone cannot identify FAT32.

For a read-only inspection of a conventional MBR, examine the four 16-byte entries starting at byte 446. Each entry has a partition type at offset 4, a little-endian starting LBA at offset 8 and a sector count at offset 12. Check plausible bounds before following a candidate. A protective partition type `0xEE` points toward GPT and needs different handling. Let FatFs discover the volume during normal mounting.

**Keep the disk adapter addressed relative to the whole LUN.** If the adapter adds a partition offset and FatFs also follows the partition table, it reads the wrong sectors.

### Reading a file by hand

A FAT32 volume starts with a boot sector containing the BIOS Parameter Block (BPB). Inspect these little-endian fields to predict the reads you should see.

| Byte offset | Width | Meaning |
|---:|---:|---|
| 11 | 2 | Bytes per sector |
| 13 | 1 | Sectors per cluster |
| 14 | 2 | Reserved sector count |
| 16 | 1 | Number of FAT copies |
| 36 | 4 | Sectors per FAT on FAT32 |
| 44 | 4 | First cluster of the FAT32 root directory |

A cluster is the allocation unit for file data. Cluster numbers start at 2. FAT32 directories themselves occupy cluster chains. A short directory entry contains the filename, size and starting cluster. The FAT entry for a cluster gives the next cluster or an end marker. A fragmented file can jump to a distant part of the drive. FatFs determines the FAT variant from the volume geometry and cluster count.

For FAT32 with matching logical and BPB sector sizes, use these formulas. All LBA results refer to the whole disk.

```text
first_fat_lba  = volume_start_lba + reserved_sectors
first_data_lba = first_fat_lba + number_of_fats × sectors_per_fat
cluster_lba(n) = first_data_lba + (n - 2) × sectors_per_cluster
```

**Worked example with invented geometry.** Suppose the volume starts at LBA 2048, reserves 32 sectors, has two FATs of 4096 sectors each and uses eight 512-byte sectors per cluster. The data area starts at LBA 10272. A file beginning at cluster 5 starts at LBA 10296.

- A 40-byte read at file offset 500 uses 12 bytes of LBA 10296 and 28 of LBA 10297.
- At offset 4096 the first cluster is exhausted. If FAT[5] points to cluster 12, the next byte is at LBA 10352. Reading the next sequential sector after cluster 5 would be wrong.
- A 12-byte application read can require a 512-byte transfer on a cold cache. Measure both latency and RAM use before deciding how much file data to cache.

Follow `find_volume()`, `mount_volume()`, `clst2sect()`, `get_fat()` and `f_read()` in `../modules/fs/fatfs/ff.c`. Identify where an aligned multi-sector read can go directly into the caller's buffer.

## 7. First mount without writing to the drive

The build inspected for these notes has `CONFIG_FS_FATFS_MOUNT_MKFS=y` and a fixed 512-byte sector size. In `../zephyr/subsys/fs/fat_fs.c`, `fatfs_mount()` calls `f_mount(..., 1)` to probe immediately. With automatic formatting enabled, `FR_NO_FILESYSTEM` can lead to `f_mkfs()` on an unprotected mount. Treat an unexpected volume as a diagnostic result.

For the **next** milestone, apply and test these settings before mounting.

```ini
CONFIG_FS_FATFS_MOUNT_MKFS=n
CONFIG_FS_FATFS_READ_ONLY=y
```

The second setting affects all FatFs volumes. Also specify `FS_MOUNT_FLAG_READ_ONLY | FS_MOUNT_FLAG_NO_FORMAT` on the mount and refuse disk writes. Verify the generated `../build/doom/zephyr/.config` before using media containing data. Reject unsupported sector sizes initially. A 4096-byte test buffer does not imply a 4096-byte FatFs configuration.

### How the names line up

| Layer | Example | Why |
|---|---|---|
| Application | `/USB:/TEST.BIN` | Zephyr routes the path to a mount point. |
| `struct fs_mount_t` | `.type = FS_FATFS`, `.mnt_point = "/USB:"`, `.fs_data = &volume` | Keep both the mount object and its `FATFS volume` alive until unmounted. |
| FatFs | `USB:/TEST.BIN` | Zephyr's `translate_path()` removes the leading slash. |
| Physical drive index | 5 in the current `FF_VOLUME_STRS` list | `USB` is the sixth string in `../modules/fs/fatfs/include/ffconf.h`. Let the library do the mapping. |
| Zephyr Disk Access | `"USB"` | `zfs_diskio.c` maps the index back to the registered name. No colon. |
| ST MSC | LUN 0 | Selected by the proposed adapter. This number is independent of the drive index, USB address and endpoint number. |

## 8. Read-only bring-up plan

Stop at the first boundary where a known result changes. Use a spare drive with a known FAT32 volume and a known file, for example a 1025-byte `TEST.BIN` with a repeatable byte pattern.

| Step | What to try | Evidence to collect |
|---|---|---|
| 1. Baseline | Boot with the existing firmware, then unplug and reconnect. | LD3 toggles every 500 ms while the loop progresses. Each new ready transition should trigger one raw read. Silence between events is normal. |
| 2. Disk only | Register the adapter. Exercise CTRL_INIT, status, geometry, sector 0 and CTRL_DEINIT without mounting. | Compare **all 512 bytes** against a direct MSC read on the same insertion. Repeat the init path with no media. |
| 3. Boundaries | Compare one two-sector read with two single reads. Try an out-of-range request. | Byte-for-byte equality and clean rejection before issuing invalid USB I/O. |
| 4. Mount | Start with no leftover disk references. Call `fs_mount()` once after LUN readiness. List the root with `fs_opendir()`, `fs_readdir()` and `fs_closedir()`. | Verify the expected filename and size. On failure record the first failing disk operation, LBA, count and return value. |
| 5. File | Initialize `fs_file_t`, open with `FS_O_READ`, read, seek across byte 512, compare data and close. | Check the actual byte count. A positive short read is possible. Zero means EOF for a nonzero request. A negative value indicates error. |
| 6. Lifecycle | Close files, call `fs_unmount()`, remove, reinsert and repeat. Then test unexpected removal on spare media. | Invalidate stale file handles and geometry. Stop new reads on disconnect. Check cleanup results and reacquire the new medium before remounting. |
| 7. Project workload | Read the WAD header, seek to its directory, then sample a few known byte ranges. | Compare with a host reference and time cold reads, repeated seeks and sequential reads. Track worst-case latency as well as throughput. |

The green heartbeat shares main's execution context. A long blocking read delays the next toggle. An independent timer would answer a different question about system liveness.

### Quick fault isolation

- **No CMOD transition** — inspect the clock, PHY selection and HAL return path before touching the disk driver.
- **SETUP retries** — inspect port reset and channel errors. Neither a partition table nor FatFs participates yet.
- **MSC ready but raw read fails** — check LUN readiness, capacity, BOT status, sense data and transfer completion.
- **Direct MSC succeeds but Disk Access fails** — compare disk name, init reference, sector units, buffer and status conversion.
- **Disk reads match but mount fails** — check the actual volume layout, sector size and first failed ioctl. Keep formatting disabled.
- **Mount works but file open fails** — check mount prefix, directory contents and filename support. Start with an 8.3 name.

## Further reading

- [USB 2.0 specification](https://www.usb.org/document-library/usb-20-specification), chapters 5, 8 and 9 for transfers, packets, requests and descriptors.
- [USB-IF Mass Storage Bulk-Only Transport](https://www.usb.org/sites/default/files/usbmassbulk_10.pdf), sections 3–6 for class requests, CBW, data and CSW.
- [Zephyr 3.7 Disk Access](https://docs.zephyrproject.org/3.7.0/services/storage/disk/access.html) and the local `../zephyr/include/zephyr/storage/disk_access.h` for the caller-facing contract.
- [FatFs disk_read](https://elm-chan.org/fsw/ff/doc/dread.html) and [disk_ioctl](https://elm-chan.org/fsw/ff/doc/dioctl.html) for buffer handling, multi-sector requests and geometry units.
- Local ST comparison project in `~/STM32CubeF4/Projects/STM32F429I-Discovery/Applications/FatFs/FatFs_USBDisk`. Compare `Src/usbh_conf.c` and `Src/main.c` with this port. The Zephyr disk adapter will occupy a different integration point from the Cube example's disk I/O layer.

## 9. From a verified WAD header to a memory budget

**Hardware update after the first eight sections.** The disk adapter is now in place. The board mounted the USB volume read-only and read the 12-byte header of `USB:/DOOM1.WAD` at 982 ms after boot. The test used FatFs directly through `f_mount()`, `f_open()` and `f_read()`, with Zephyr Disk Access underneath. Automatic formatting was disabled. The earlier mount exercises describe the bring-up plan. This run did not establish the partition layout or FAT variant.

| Observed value | Interpretation |
|---|---|
| `IWAD` | The four-byte signature identifies a base game archive. |
| 4,196,020 bytes | File length reported by FatFs. |
| 1,264 lumps | Number of entries expected in the WAD directory. A lump is a named range of bytes, sometimes a zero-length marker. |
| 4,175,796 | Byte offset of the directory from the start of the file. |

A directory entry contains a four-byte file offset, a four-byte length and an eight-byte name. For this file, the directory ends exactly at EOF.

```text
1,264 × 16                    =    20,224 directory bytes
4,175,796 + 20,224            = 4,196,020 bytes
```

This checks the header against the file length. We still need to read the directory and validate each entry. The 982 ms timestamp includes boot and enumeration. It tells us nothing yet about how fast the entire archive will load.

### Can the whole WAD stay in memory?

Yes, the archive fits in the board's external **SDRAM**. The remaining question is how much space the game needs alongside it. The generated devicetree in `../build/doom/zephyr/zephyr.dts` describes `SDRAM2` at `0xD0000000` with length `0x00800000`. Confirm the controller works and reserve space in the linker layout before writing there.

| Resource | Capacity or use |
|---|---:|
| Internal flash | 2 MiB |
| Internal SRAM | 192 KiB |
| Core-coupled memory (CCM) | 64 KiB |
| External SDRAM | 8,388,608 bytes (8 MiB) |
| Full copy of this WAD | 4,196,020 bytes |
| External SDRAM left before other allocations | 4,192,588 bytes |

**A 4 MiB reservation would overflow by 1,716 bytes.** Use the actual file length and account for alignment, framebuffers, allocator overhead and any other sections already placed in SDRAM. The memory regions have different access properties, so budget each separately.

```text
Startup
  USB drive → MSC → Zephyr Disk Access → FatFs → reserved SDRAM image
                                                   │
Gameplay                                           ├─ directory lookup
                                                   └─ lump bytes at file offsets
```

If every later read comes from this image, the drive can be closed and unmounted after verification. Random USB read latency then drops out of the gameplay budget. Measure sequential loading time first. A random USB benchmark becomes useful again if the engine streams any assets from the drive.

## 10. Reading Doom's WAD loader and zone allocator

Start with one question. **If the WAD is already resident, what does a cache miss still allocate?** Use the original id Software source below as a reading guide. Check the actual engine revision selected for the port before relying on its ownership rules.

### Follow a single lump

1. In [w_wad.h](https://github.com/id-Software/DOOM/blob/master/linuxdoom-1.10/w_wad.h), compare the on-disk header and directory entries with the in-memory lump metadata. Which fields describe the file, and which fields belong to the loader?
2. In [w_wad.c](https://github.com/id-Software/DOOM/blob/master/linuxdoom-1.10/w_wad.c), follow `W_InitMultipleFiles()` into `W_AddFile()`. Find where the directory is read and where the cache pointer array is initialized. Estimate their RAM use separately from the raw 20,224-byte directory.
3. Trace `W_CheckNumForName()`, `W_GetNumForName()` and `W_LumpLength()`. Check the search direction and what happens when a name appears twice.
4. Compare `W_ReadLump()` with [W_CacheLumpNum() and W_CacheLumpName()](https://github.com/id-Software/DOOM/blob/master/linuxdoom-1.10/w_wad.c#L444-L478). Draw the caller's destination buffer on one side and the cache slot on the other. Who owns each?
5. Read the lifetime tags in [z_zone.h](https://github.com/id-Software/DOOM/blob/master/linuxdoom-1.10/z_zone.h). In [z_zone.c](https://github.com/id-Software/DOOM/blob/master/linuxdoom-1.10/z_zone.c), follow `Z_Init()`, `Z_Malloc()`, `Z_Free()`, `Z_FreeTags()` and `Z_ChangeTag2()`. Watch what happens to the owner's pointer when a purgeable block is reclaimed.

### Why a memory-backed file can still cost two copies

On a cache miss, the original `W_CacheLumpNum()` allocates a zone block and calls `W_ReadLump()` to fill it. A cache hit can change the block's lifetime tag. Replacing file reads with memory copies removes USB latency, but each cached lump can still occupy space twice.

```text
Reserved WAD image                 Doom zone
┌──────────────────────┐          ┌────────────────────────┐
│ Lump A bytes         │──copy───→│ Cached lump A          │
│ Lump B bytes         │          │ Level allocations      │
│ Directory            │          │ Other runtime data     │
└──────────────────────┘          └────────────────────────┘
```

A direct view into the WAD would begin at `wad_base + lump_offset`. Before trying that optimization, check the following for one real caller.

- **Bounds.** Validate `offset <= file_size` and `length <= file_size - offset` before forming the view. For the directory, check `count <= (file_size - directory_offset) / 16` after checking the offset.
- **Mutability.** Does the caller modify the lump, convert fields in place or build a different runtime representation?
- **Alignment.** Can the caller safely read the data at that byte offset on a Cortex-M4?
- **Ownership.** Can the pointer reach `Z_Free()` or `Z_ChangeTag()`? A pointer inside the archive lacks the zone allocator's block header. Passing it to those operations can corrupt memory.
- **Lifetime.** Does anything expect a purge to clear the cache slot? How long must the original archive stay at the same address?

For the first experiment, keep the allocator contract intact and measure duplicate storage. That gives a baseline for deciding whether direct access justifies changing the cache.

## 11. Choosing a storage strategy

| Approach | SDRAM cost | Gameplay I/O | First measurement |
|---|---|---|---|
| Stream through FatFs with the original cache | Zone and file buffers, no full image | Cache misses can wait on USB | Worst-case seek and read time for actual lump requests |
| Copy the whole WAD and retain the original cache | Image plus zone, including duplicate lump bytes | Memory copies on misses | Peak zone usage and largest allocation that must succeed |
| Copy the WAD and borrow selected immutable lumps | Image plus zone for writable or transformed data | Direct reads where ownership permits | Bytes saved, frame times and correctness under cache pressure |

### Suggested experiments, in order

1. **Validate external SDRAM.** Check the map file and use a reserved test area. Exercise different bit patterns and address boundaries without overwriting live buffers. A devicetree entry alone cannot establish reliable memory operation.
2. **Load the WAD sequentially.** Check `f_size()` against the reservation, read in bounded chunks and verify each return code and byte count. Time the copy separately from mount, verification and UART output. Compute MiB/s as `bytes × 1000 / (elapsed_ms × 1048576)`.
3. **Verify the image.** Compare a checksum against the same file on the host, decode the header from SDRAM and validate the directory ranges. Close and unmount, then repeat selected reads using only the image.
4. **Measure the zone.** Trace one cold miss, one cache hit and one purge. Record peak live bytes, duplicate lump bytes and the largest free block across a level transition. Total free memory can hide fragmentation.
5. **Measure contention.** Repeat the workload with LTDC fetching a framebuffer and, if used, DMA2D active. Compare worst-case frame time with the display idle and active. The CPU, display and graphics transfers may all compete for SDRAM bandwidth.
6. **Choose based on the constraint.** If the complete image and original cache fit with enough headroom and meet frame deadlines, keep that simpler design. If memory pressure dominates, identify the largest safe direct-access candidates. If the image itself crowds out runtime data, revisit streaming and benchmark the actual USB access pattern.

**Design checkpoint.** Pick one lump and explain its path from file offset to consumer, who can modify it, who can free it and what happens when a level ends. That answer tells you which cache responsibilities remain even when storage latency disappears.
