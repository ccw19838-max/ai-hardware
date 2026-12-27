#!/usr/bin/env bash
# Run in a Linux workspace. No serial ports, user accounts or publishing required.
set -eo pipefail
cd "$(dirname "$0")/.."
case "${1:-}" in
    ""|--install) ;;
    *) echo "Usage: bash tools/cloud.sh [--install]" >&2; exit 2 ;;
esac
python3 tests/run.py
sdk="${IDF_PATH:-${HOME}/.cache/miao/esp-idf-v5.5.3}"
if [[ ! -f "$sdk/export.sh" || -f "$sdk/.miao-installing" ]]; then
    if [[ "${1:-}" != --install || -n "${IDF_PATH:-}" ]]; then
        echo "Activate ESP-IDF v5.5.3 or run bash tools/cloud.sh --install in a clean shell." >&2
        exit 1
    fi
    if [[ ! -d "$sdk/.git" ]]; then
        git clone --depth 1 --branch v5.5.3 https://github.com/espressif/esp-idf.git "$sdk"
    fi
    [[ "$(git -C "$sdk" rev-parse HEAD)" == 2c211b236707889e8400c4dc5644dd5c4ee071e0 ]] || {
        echo "ESP-IDF source is not the expected release." >&2
        exit 1
    }
    touch "$sdk/.miao-installing"
    git -C "$sdk" submodule update --init --recursive --depth 1 --jobs 4
    "$sdk/install.sh" esp32s3
    rm "$sdk/.miao-installing"
fi
source "$sdk/export.sh"
python tools/firmware.py build
