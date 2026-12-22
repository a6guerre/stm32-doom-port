#!/usr/bin/env bash
set -euo pipefail

usage() {
    local action="Build incrementally by default."
    if [[ ${0##*/} == build-flash.sh ]]; then
        action="Build incrementally by default, then flash via OpenOCD on success."
    fi
    cat <<EOF
Usage: ./${0##*/} [-c] [-h]

$action
  -c  Clean build/doom first, then rebuild from scratch.
  -h  Show this help and exit.
EOF
}

options=()
while getopts "ch" flag; do
    case "$flag" in
        c) options=(-p always) ;;
        h) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
shift "$((OPTIND - 1))"
if (( $# )); then
    usage >&2
    exit 2
fi

app_dir="$(cd -P -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$app_dir/.."

if [[ ! -f .west/config || ! -x .venv/bin/west || ! -d zephyr ]]; then
    echo "Incomplete west workspace at $PWD. Follow the one-time setup in README.md." >&2
    exit 1
fi

source .venv/bin/activate
export ZEPHYR_TOOLCHAIN_VARIANT=gnuarmemb
export GNUARMEMB_TOOLCHAIN_PATH=/usr
export CCACHE_TEMPDIR="${CCACHE_TEMPDIR:-${TMPDIR:-/tmp}}"
west build "${options[@]}" -b stm32f429i_disc1 -d build/doom "$app_dir"
