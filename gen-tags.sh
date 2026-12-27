#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

# Include new application files before their first commit.
list_sources() {
    local path
    git ls-files --cached --others --exclude-standard -- . ':!build' ':!tags'
    ../.venv/bin/west list -f '{path}' | while IFS= read -r path; do
        [[ $path == "${PWD##*/}" ]] && continue
        [[ -e "../$path/.git" ]] || continue
        git -C "../$path" ls-files | sed "s|^|../$path/|"
    done
}

output=$(mktemp tags.XXXXXX)
trap 'rm -f "$output"' EXIT
list_sources | awk '
    /\/hal\/stm32\/stm32cube\/stm32/ && !/\/stm32f4xx\// {next}
    /\/stm32f4xx\/soc\/stm32f4[0-9]/ && !/\/stm32f429xx\.h$/ {next}
    /\/hal\/stm32\/dts\/st\// && !/\/st\/f4\// {next}
    /\.(c|h|cpp|hpp|s|S|dts|dtsi|overlay)$/ || /(^|\/)Kconfig(\.|$)/
' | ctags --options=NONE --languages=C,C++,Asm,DTS,Kconfig --map-DTS=+.overlay \
    --excmd=number --sort=yes -f "$output" -L -
grep -q '^USBH_MSC_Read[[:space:]]' "$output"
mv "$output" tags
