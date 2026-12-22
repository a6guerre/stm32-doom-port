# STM32 Doom port

The first milestone for this Zephyr port is a standalone LED test on the
STM32F429I Discovery. The firmware toggles green LD3 every 500 ms for a
nominal 1 Hz blink. Hardware verification is pending.

## Prepare Ubuntu 22.04

Install the host tools, Arm GNU compiler and OpenOCD.

```sh
sudo apt update
sudo apt install --no-install-recommends git cmake ninja-build make gperf \
    device-tree-compiler python3-venv python3-pip gcc-arm-none-eabi \
    libnewlib-arm-none-eabi openocd file xz-utils
```

## Create a workspace and clone over SSH

Use an empty workspace directory. Your GitHub SSH key must already be configured.
If you use a local SSH alias, substitute it for `github.com`.

```sh
mkdir ~/doom-workspace
cd ~/doom-workspace
python3 -m venv .venv
source .venv/bin/activate
python -m pip install west==1.5.0
git clone git@github.com:a6guerre/stm32-doom-port.git
west init -l stm32-doom-port
west update --narrow -o=--depth=1
python -m pip install -r zephyr/scripts/requirements-base.txt
```

The application owns the west manifest. It pins Zephyr v3.7.0 and imports
CMSIS and the STM32 HAL. Run `west update` again after changing dependency
revisions. Keep the application, Zephyr and modules together in the workspace.

## Build

Run these commands from the workspace root in each new shell.
On an existing workspace, replace `~/doom-workspace` with its actual path.

```sh
cd ~/doom-workspace
source .venv/bin/activate
export ZEPHYR_TOOLCHAIN_VARIANT=gnuarmemb
export GNUARMEMB_TOOLCHAIN_PATH=/usr
west build -b stm32f429i_disc1 -d build/doom stm32-doom-port
```

The firmware is in `build/doom/zephyr/zephyr.elf`. To check the LED mapping
before flashing, inspect the generated device tree.

```sh
grep -A2 -E 'led0 =|green_led_3:' build/doom/zephyr/zephyr.dts
```

Expect `led0` to reference `green_led_3` on PG13. The application overlay
in `boards/stm32f429i_disc1.overlay` currently retains the board defaults.

## Flash and verify

Connect the ST-LINK USB port with a data cable. In a VM, pass the ST-LINK
device through to the guest. The following command replaces the board's
existing firmware using OpenOCD.

```sh
west flash -d build/doom --runner openocd
```

Check that LD3 turns on and off about once per second, with roughly equal
on and off times. Count ten rising edges over ten seconds to check the rate.
