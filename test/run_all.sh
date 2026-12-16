#!/usr/bin/env bash
# Chạy toàn bộ test KHÔNG cần kit (Linux / WSL / macOS / Git Bash có g++, python3, node):
#   bash test/run_all.sh
# Mã thoát 0 = không có FAIL (KNOWN-ISSUE là lỗ hổng đã biết, không làm đỏ bộ test).
# Test trên kit thật: xem test/hil/README.md
set -u
cd "$(dirname "$0")/.."
BUILD="${BUILD_DIR:-test/build}"
mkdir -p "$BUILD"
SRC=node1_room_controller/src
CXX="${CXX:-g++}"
FLAGS="-std=c++17 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fsanitize=address,undefined -fno-sanitize-recover=undefined"
$CXX $FLAGS -x c++ /dev/null -c -o /dev/null 2>/dev/null || FLAGS="-std=c++17 -O1 -Wall"   # không có sanitizer thì bỏ

failed=()
summary=()
run() {   # run <tên> <lệnh...>
  local name=$1; shift
  echo; echo "=================== $name ==================="
  local out; out=$("$@" 2>&1); local rc=$?
  echo "$out"
  local line; line=$(echo "$out" | grep -E '^RESULT|All tests passed|check\(s\) FAILED' | tail -1)
  summary+=("$(printf '%-16s rc=%d  %s' "$name" "$rc" "$line")")
  [ $rc -ne 0 ] && failed+=("$name")
}
build() {   # build <out> <file...>; trả lỗi nếu không biên dịch được
  local out=$1; shift
  $CXX $FLAGS "$@" -o "$BUILD/$out" 2>"$BUILD/$out.log" || { cat "$BUILD/$out.log"; return 1; }
}

if build fire_logic_test -I$SRC test/fire_logic_test.cpp $SRC/fire_logic.cpp; then
  run fire_logic "$BUILD/fire_logic_test"; else failed+=("fire_logic(build)"); fi
if build fire_logic_ext -Itest/host -I$SRC test/host/fire_logic_ext_test.cpp $SRC/fire_logic.cpp; then
  run fire_logic_ext "$BUILD/fire_logic_ext"; else failed+=("fire_logic_ext(build)"); fi
if build app_logic -Itest/host/mock -Itest/host -I$SRC -Inode1_room_controller/include -Icommon \
     test/host/app_logic_test.cpp $SRC/app.cpp $SRC/fire_logic.cpp; then
  run app_logic "$BUILD/app_logic"; else failed+=("app_logic(build)"); fi
if build utf8_util -I$SRC test/utf8_util_test.cpp; then
  run utf8_util "$BUILD/utf8_util"; else failed+=("utf8_util(build)"); fi
if build room_link -Itest/host -Icommon test/host/room_link_test.cpp; then
  run room_link "$BUILD/room_link"; else failed+=("room_link(build)"); fi
if build room_ble -Itest/host -Icommon test/host/room_ble_test.cpp; then
  run room_ble "$BUILD/room_ble"; else failed+=("room_ble(build)"); fi
if build light_health -Itest/host -I$SRC test/host/light_health_test.cpp; then
  run light_health "$BUILD/light_health"; else failed+=("light_health(build)"); fi

# Custom chip DHT20 của Wokwi + thư viện DHT20 thật (cần thư viện: có sau lần pio run đầu tiên)
DHT20_DIR="${DHT20_DIR:-$(ls -d node1_room_controller/.pio/libdeps/*/DHT20 2>/dev/null | head -1)}"
if [ -n "$DHT20_DIR" ] && [ -f "$DHT20_DIR/DHT20.cpp" ]; then
  CHIP=wokwi/chips/dht20
  if ${CC:-gcc} -std=c11 -O1 -w -I$CHIP -c $CHIP/dht20.chip.c -o "$BUILD/dht20_chip.o" 2>"$BUILD/dht20_chip.log" &&
     ${CC:-gcc} -std=c11 -O1 -w -I$CHIP -c test/wokwi/mock_wokwi.c -o "$BUILD/mock_wokwi.o" 2>>"$BUILD/dht20_chip.log" &&
     build wokwi_dht20 -Itest/wokwi/mock -Itest/host -I"$DHT20_DIR" test/wokwi/dht20_chip_test.cpp "$DHT20_DIR/DHT20.cpp" \
       "$BUILD/dht20_chip.o" "$BUILD/mock_wokwi.o"; then
    run wokwi_dht20 "$BUILD/wokwi_dht20"; else cat "$BUILD/dht20_chip.log"; failed+=("wokwi_dht20(build)"); fi
else
  echo "(bỏ qua test chip DHT20 của Wokwi: chưa có thư viện DHT20, chạy pio run một lần hoặc đặt DHT20_DIR)"
fi

run static python3 test/static_checks.py
run sim_room python3 test/sim_room_test.py
if command -v node >/dev/null; then
  run n06 node tools/test_n06.js
  run n06_ext node test/n06_ext_test.js
else
  echo "(bỏ qua test N06: chưa cài node)"
fi

echo; echo "=================== TỔNG HỢP ==================="
printf '%s\n' "${summary[@]}"
if [ ${#failed[@]} -eq 0 ]; then
  echo "Không có FAIL. Xem các dòng KNOWN-ISSUE / [KNOWN Vxx] trong docs/security-review.md."
  exit 0
fi
echo "CÓ LỖI: ${failed[*]}"
exit 1
