# STM32 Doom port

The first milestone for this Zephyr port is a standalone LED test on the
STM32F429I Discovery. The firmware toggles green LD3 every 500 ms for a
nominal 1 Hz blink. Hardware verification is pending.

Already have a workspace with `.venv` and the Zephyr dependencies installed?
Skip to [one-command build](#one-command-build) or [manual build](#manual-build).

The examples use `~/zephyrproject` as the workspace root. Substitute your
workspace path if it differs. The application lives in its `stm32-doom-port/`
subdirectory.

## One-time setup

### Once per Ubuntu 22.04 machine

Install the host tools, Arm GNU compiler and OpenOCD.

```bash
sudo apt update
sudo apt install --no-install-recommends git cmake ninja-build make gperf \
    device-tree-compiler python3-venv python3-pip gcc-arm-none-eabi \
    libnewlib-arm-none-eabi openocd file xz-utils
```

### Once per fresh clone

Use an empty workspace directory. Your GitHub SSH key must already be configured.
If you use a local SSH alias, substitute it for `github.com`.

```bash
mkdir ~/zephyrproject
cd ~/zephyrproject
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

## One-command build

Run the script from the application directory.

```bash
./build.sh     # Incremental build
./build.sh -c  # Clean build/doom and rebuild from scratch
./build.sh -h  # Show help without building
```

From the workspace root, use `./stm32-doom-port/build.sh`. The script finds
the workspace from its own location, activates the workspace virtual environment,
sets the Arm toolchain variables and builds the firmware. It leaves your shell
unchanged and does not flash the board.

## Manual build

If you prefer to run west directly, activate the existing environment and
select the compiler once per shell.

```bash
cd ~/zephyrproject
source .venv/bin/activate
export ZEPHYR_TOOLCHAIN_VARIANT=gnuarmemb
export GNUARMEMB_TOOLCHAIN_PATH=/usr
```

Run this from the workspace root after each edit.

```bash
west build -b stm32f429i_disc1 -d build/doom stm32-doom-port
```

## Inspect the build

The firmware is in `build/doom/zephyr/zephyr.elf`. To check the LED mapping
before flashing, inspect the generated device tree.

```bash
cd ~/zephyrproject
grep -A2 -E 'led0 =|green_led_3:' build/doom/zephyr/zephyr.dts
```

Expect `led0` to reference `green_led_3` on PG13. The application overlay
in `boards/stm32f429i_disc1.overlay` currently retains the board defaults.

## Flash and verify

Connect the ST-LINK USB port with a data cable. In a VM, pass the ST-LINK
device through to the guest. The following commands flash the last successful build and replace the board's
existing firmware using OpenOCD.

```bash
cd ~/zephyrproject
source .venv/bin/activate
west flash --skip-rebuild -d build/doom --runner openocd
```

Check that LD3 turns on and off about once per second, with roughly equal
on and off times. Count ten rising edges over ten seconds to check the rate.
