#!/usr/bin/env bash
set -euo pipefail

# Share argument parsing, workspace setup and build. Help and errors exit here.
source "$(dirname -- "${BASH_SOURCE[0]}")/build.sh" "$@"
west flash --skip-rebuild -d build/doom --runner openocd
