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

## Vim source navigation

Run `./gen-tags.sh` from the application root with Universal Ctags installed
and the west workspace set up. Open Vim from that directory. The local
`tags` file covers the application (including new source files), Zephyr and
checked-out west modules. STM32Cube entries focus on F4 and the F429 device
header. Generated build files are excluded.

Use `Ctrl-]` on a symbol to jump, `Ctrl-T` to return, or
`:tselect disk_access_read` to choose a match. If Vim started in another
directory, run `:set tags^=~/zephyrproject/stm32-doom-port/tags`.
Regenerate with `:!./gen-tags.sh` from the project root after edits or
`west update`, since the index stores line numbers.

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

## Vim debugging

From the project root, use an ELF matching the firmware on the board.
The existing build contains debug symbols. Optimizations can move breakpoints
and hide variables. If the ELF is missing, run `./build.sh` first.

1. Start `openocd -f board/stm32f429disc1.cfg` in another terminal, or reuse
   your existing OpenOCD server. Leave port 3333 free of other GDB clients.
2. In your existing Vim session run `:source debug.vim` from the project root.
   For a fresh session use `vim -S debug.vim src/main.c`.
3. Wait for GDB to start. Run `:StmAttach` in the source window when ready
   to halt the board. Attaching can interrupt USB timing. No flash or reset
   command is issued by this script.
4. Use `:Gdb` to enter the GDB pane. For the USB control error, try

   ```gdb
   hbreak usbh_ctlreq.c:1179
   continue
   ```

   When it stops, try `bt`, `info locals` and `x/wx 0x40040018` (GINTMSK).
   Use Ctrl-W twice to switch panes. In the source pane use `:Break` at
   the cursor, `:Clear`, `:Step`, `:Over`, `:Finish`, `:Continue`, or `:Stop`.
   Use `K` over a variable to inspect it while stopped.
5. Stop execution with `:Stop` if running, then use `:StmDetach` to release
   the target (normally resumes execution). Type `quit` in GDB to close Termdebug.

Requires Vim with +terminal and Termdebug. The script uses the local Ubuntu
GDB package first, then gdb-multiarch or arm-none-eabi-gdb on PATH.
To recreate the local debugger on Ubuntu after deleting build/vim-debug, run

```sh
mkdir -p build/vim-debug
(cd build/vim-debug && apt-get download gdb-multiarch && dpkg-deb -x gdb-multiarch*.deb .)
```
