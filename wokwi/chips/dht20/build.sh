#!/usr/bin/env bash
# Biên dịch lại custom chip DHT20 thành WebAssembly (chỉ cần khi sửa dht20.chip.c).
# Ubuntu / WSL:  sudo apt install clang lld wasi-libc libclang-rt-18-dev-wasm32
set -e
cd "$(dirname "$0")"
clang --target=wasm32-wasi --sysroot=/usr -I/usr/include/wasm32-wasi -L/usr/lib/wasm32-wasi \
  -nostartfiles -Wl,--import-memory -Wl,--export-table -Wl,--no-entry -Werror -O2 \
  -o dht20.chip.wasm dht20.chip.c
echo "OK: $(pwd)/dht20.chip.wasm"
