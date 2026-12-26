# Debugging USB host interrupts on STM32F429I-DISC1

Use this when the drive appears connected but the firmware's USB IRQ counter stays at zero. The board uses OTG_HS with the embedded full-speed PHY. These steps read registers while firmware runs. No flash, reset, halt or register writes are needed.

## Start a session

1. Connect the onboard ST-LINK USB port to the computer. Leave the drive unplugged from the board's USB OTG port for the first snapshot.
2. In terminal 1, from the project root, start OpenOCD. If an existing instance already owns the probe and listens on port 4444, reuse it.

   ```sh
   openocd -f board/stm32f429disc1.cfg
   ```

3. Leave terminal 1 running. Once OpenOCD reports the target and its Telnet listener, open terminal 2 and run

   ```sh
   telnet 127.0.0.1 4444
   ```

4. At the OpenOCD `>` prompt, use the raw commands or the decoder below. Capture a baseline, plug the drive into the OTG port, repeat, then unplug and repeat. Compare with the UART IRQ and SOF counters. Reads are sequential, so transient flags may change between reads.
5. Type `exit` to close Telnet. To stop an OpenOCD instance you started, use Ctrl+C in terminal 1.

## Raw reads

Each `mdw` reads one 32-bit word. Avoid writing status values back. Several bits clear when written with a one.

```tcl
mdw 0x40040008
mdw 0x4004000C
mdw 0x40040014
mdw 0x40040018
mdw 0x40040414
mdw 0x40040418
mdw 0x40040440
```

## Automatic decoder

In the Telnet session, load the helper once per OpenOCD process and run it. Repeat just `otg429` for subsequent snapshots.

```tcl
source /tmp/otg429.tcl
otg429
```

If the temporary file is gone, recreate it from this guide in a **shell** at the project root, then retry the commands above. This helper uses OpenOCD 0.11's `mem2array`.

```sh
sed -n '/^proc otg429 /,/^}$/p' usb_interrupts_debug.md > /tmp/otg429.tcl
```

## Trace the connection interrupt

Follow the event from the port to the handler. The firmware's "USB device connected" log comes after port reset and enable, so its absence alone cannot tell you whether the port detected attachment.

| Stage | What to look for |
|---|---|
| HPRT.PCSTS and PCDET | The device is present and an attachment event is latched. |
| GINTSTS.HPRTINT | The core reports a pending host port event. |
| GINTMSK.PRTIM | A one lets the port interrupt through. |
| GAHBCFG.GINT | A one enables global USB interrupt delivery. |
| NVIC IRQ 77 | Check whether the CPU interrupt is enabled and pending. |
| usb_hcd_isr() | The USB IRQ counter increments on entry. |

The decoder prints `GINTSTS & GINTMSK`. Bit 24 (0x01000000) in this result indicates an unmasked port event. If it persists with GINT set and the IRQ count stays zero, check the NVIC. IRQ 77 is bit 13 of bank 2 (mask 0x00002000).

```tcl
mdw 0xE000E108
mdw 0xE000E208
mdw 0xE000E308
```

In order these read ISER2 (enabled), ISPR2 (pending) and IABR2 (active). A short ISR may finish between samples. A zero active bit alone proves little.

## Register reference

| Register | Address | Relevant fields |
|---|---|---|
| GAHBCFG | 0x40040008 | Bit 0 GINT should be 1. Bit 5 DMAEN should be 0 for this driver. |
| GUSBCFG | 0x4004000C | Bit 6 PHYSEL = 1 selects the embedded PHY. Bit 29 FHMOD = 1 forces host mode. Bit 30 FDMOD should be 0. |
| GINTSTS | 0x40040014 | Bit 0 CMOD = 1 confirms host mode. Other status bits are below. |
| GINTMSK | 0x40040018 | A one enables the corresponding interrupt source. |
| HAINT | 0x40040414 | Bit n indicates a pending interrupt on host channel n. |
| HAINTMSK | 0x40040418 | Bit n enables host channel n. Both channel registers can be zero before transfers begin. |
| HPRT | 0x40040440 | Port state and latched changes are decoded below. |

### Global interrupt status and masks

| Bit | GINTSTS | GINTMSK | Event |
|---:|---|---|---|
| 1 | MMIS | MMISM | Mode mismatch |
| 3 | SOF | SOFM | Start of frame |
| 4 | RXFLVL | RXFLVLM | Receive FIFO nonempty |
| 24 | HPRTINT | PRTIM | Host port change |
| 25 | HCINT | HCIM | Host channel interrupt |
| 29 | DISCINT | DISCINT | Disconnect |

### HPRT

| Bits | Field | Meaning |
|---:|---|---|
| 0 | PCSTS | Device currently connected |
| 1 | PCDET | Connection detected event |
| 2 | PENA | Port enabled |
| 3 | PENCHNG | Port enable state changed |
| 4 | POCA | Overcurrent active |
| 5 | POCCHNG | Overcurrent state changed |
| 7 | PSUSP | Port suspended |
| 8 | PRST | Port reset asserted |
| 11–10 | PLSTS | Line state, D− in bit 11 and D+ in bit 10 |
| 12 | PPWR | Port power enabled |
| 18–17 | PSPD | 0 high speed, 1 full speed, 2 low speed. Confirm after reset and enable. |

The earlier capture changed from `0x00001400` to `0x00021403` while IRQ and SOF counts remained zero. The latter has PCSTS, PCDET and PPWR set, PENA clear, PLSTS = 1 and PSPD = 1. The controller saw attachment. This leaves interrupt delivery and actual USB transfers to verify.

## Decoder source

```tcl
proc otg429 {} {
    foreach {name addr fields} {
        GAHBCFG 0x40040008 {GINT 0 DMAEN 5}
        GUSBCFG 0x4004000C {PHYSEL 6 FHMOD 29 FDMOD 30}
        GINTSTS 0x40040014 {CMOD 0 MMIS 1 SOF 3 RXFLVL 4 HPRTINT 24 HCINT 25 DISCINT 29}
        GINTMSK 0x40040018 {SOFM 3 RXFLVLM 4 PRTIM 24 HCIM 25 DISCINT 29}
        HAINT 0x40040414 {}
        HAINTMSK 0x40040418 {}
        HPRT 0x40040440 {PCSTS 0 PCDET 1 PENA 2 PENCHNG 3 POCA 4 POCCHNG 5 PSUSP 7 PRST 8 PPWR 12}
    } {
        mem2array word 32 $addr 1
        set v $word(0)
        set reg($name) $v
        set line [format "%-8s 0x%08X" $name $v]
        foreach {label bit} $fields {
            append line " $label=[expr {($v >> $bit) & 1}]"
        }
        echo $line
    }
    echo "PLSTS=[expr {($v >> 10) & 3}] PSPD=[expr {($v >> 17) & 3}]"
    echo [format "Unmasked global=0x%08X channels=0x%04X" [expr {$reg(GINTSTS) & $reg(GINTMSK)}] [expr {$reg(HAINT) & $reg(HAINTMSK)}]]
}
```
