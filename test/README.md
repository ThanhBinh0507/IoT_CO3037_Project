# Bộ test smart-room-iot

Bộ test có hai phần:

| Phần | Cần gì | Mục đích |
|---|---|---|
| **Test máy tính** (`run_all.sh`) | `g++`, `python3`, `node`; không cần kit | Kiểm logic thật của firmware, bất biến an toàn, bảo mật, N06, phòng giả lập. Chạy sau **mỗi lần sửa code** |
| **Test trên kit** (`hil/`) | Node 1 đã nạp, máy tính cùng Wi-Fi, tài khoản CoreIOT | Đo đạc và thu **minh chứng** cho Chương 4 (log + CSV) |

Lỗ hổng tìm được khi rà soát ghi trong [`docs/security-review.md`](../docs/security-review.md), mã V01–V19.

## 1. Test máy tính

```sh
bash test/run_all.sh          # Linux, WSL, macOS, Git Bash
```

Kết quả mẫu (18/11/2026, sau đợt 1–5):

```
fire_logic       rc=0  All tests passed
fire_logic_ext   rc=0  RESULT fire_logic_ext pass=44 fail=0 known=0 fixed=0
app_logic        rc=0  RESULT app_logic pass=31 fail=0 known=0 fixed=0
utf8_util        rc=0  All tests passed
wokwi_dht20      rc=0  RESULT wokwi_dht20 pass=14 fail=0 known=0 fixed=0
room_link        rc=0  RESULT room_link pass=19 fail=0 known=0 fixed=0
static           rc=0  RESULT static pass=44 fail=0 known=4 warn=3
sim_room         rc=0  RESULT sim_room pass=19 fail=0 known=0 fixed=0
n06              rc=0  All tests passed
n06_ext          rc=0  RESULT n06_ext pass=35 fail=0 known=0 fixed=0
```

Cách đọc kết quả:
- `FAIL`: bất biến bị phá. Bộ test trả mã lỗi 1, phải sửa trước khi nạp/nộp.
- `KNOWN-ISSUE [Vxx]` / `[KNOWN Vxx]`: lỗ hổng đã biết, chưa sửa. Không làm đỏ bộ test.
- `FIXED? [Vxx]`: hành vi đã đúng, lỗ hổng có vẻ đã được sửa. Đổi `KNOWN` thành `CHECK` (C++) hoặc `check` (JS) để nó thành test hồi quy, và cập nhật `docs/security-review.md`.
- `[WARN]`: cần nhóm quyết định hoặc đo trên kit.

| Test | File | Kiểm tra |
|---|---|---|
| fire_logic | `fire_logic_test.cpp` (có sẵn) | 9 kịch bản gốc |
| fire_logic_ext | `host/fire_logic_ext_test.cpp` | Nhiễu, nắng lên dần, máy sấy tóc, cháy lúc khởi động, độ trễ xác nhận chéo, ack/restore, **tràn `millis()` sau 49,7 ngày**, **fuzz 4,5 triệu bước** kiểm 7 bất biến an toàn (FIRE chỉ rời đi bằng ack, ≥ 50 °C luôn FIRE…), 1000 kịch bản một-nguồn không bao giờ FIRE; V01, V10 |
| app_logic | `host/app_logic_test.cpp` + `host/mock/` | Biên dịch **`app.cpp` thật** với Arduino/FreeRTOS giả: khóa liên động khi cháy, `allOff`, kẹp giá trị cửa sổ, thời gian phòng trống, RTC RAM qua reset + checksum, vòng nhật ký 32 bản / hàng đợi 16 bản; V13, V14 |
| room_link | `host/room_link_test.cpp` | Bố cục 18 byte của gói ESP-NOW phiên bản 2, từ chối gói sai và gói phiên bản 1, lọc theo `room_id`, fuzz 1 triệu gói + 200 000 gói khác phòng; V02 |
| light_health | `host/light_health_test.cpp` | V09: phòng tối (kể cả 8 giờ liền) không bị coi là lỗi; dính trần phía sáng 60 s mới là lỗi; chập chờn không tính; chiều `LIGHT_INVERT` |
| room_ble | `host/room_ble_test.cpp` | T03: gói quảng bá mang `ROOM_ID` (Node 1 chỉ kết nối Node 2 đúng phòng), gói vừa 31 byte, gói PRESENCE vừa một notify (≤ 20 byte), UUID, tên `KTX-N2-<phòng>`, fuzz 500 000 mẫu |
| static | `static_checks.py` | Bất biến an toàn của `docs/fix-plan.md` mục 0.3 (không đường từ xa nào tắt được báo cháy, lõi an toàn không gọi mạng, phân core/ưu tiên, OTA khi cháy), không lộ token, mọi route web có đăng nhập, chân GPIO hợp lệ trên ESP32-S3, ngưỡng thời gian hợp lý, câu nhật ký quá dài |
| wokwi_dht20 | `wokwi/dht20_chip_test.cpp` + `wokwi/mock_wokwi.c` | Custom chip DHT20 của Wokwi chạy với thư viện DHT20 thật: đọc đúng nhiệt độ/độ ẩm (−10…120 °C) và CRC, bit đang đo 80 ms, giả lập hỏng I2C. Cần thư viện DHT20 (có sau `pio run`) |
| sim_room | `sim_room_test.py` | RPC của phòng giả lập A102 giống firmware; telemetry đủ khóa để dùng chung dashboard (T11) |
| n06 / n06_ext | `tools/test_n06.js` (có sẵn), `n06_ext_test.js` | Chống XSS, mọi câu `event_log` của firmware được phân loại, V04 (cửa sổ trượt), V05 (phân trang với API giả, 24 giờ / 7 ngày, gộp dữ liệu tăng dần, không tràn ngăn xếp) |

Có `-fsanitize=address,undefined` thì `run_all.sh` tự bật để bắt tràn bộ nhớ và hành vi không xác định trong lúc chạy test C++.

## 2. Test trên kit (HIL)

Mọi script ghi vào `test/hil/results/<tên>-<thời điểm>/`:
- `log.txt`: toàn bộ Serial / HTTP / RPC có dấu thời gian. Đưa vào phụ lục.
- `results.csv`: mỗi kiểm tra một dòng (mã TC, kết quả, số đo min / trung bình / p95 / max). Dùng làm bảng Chương 4.

Nên quay màn hình lúc chạy, kèm camera quay kit, để làm video minh chứng.

```sh
pip install pyserial          # chỉ serial_tc.py cần; hai script còn lại dùng thư viện chuẩn
cd test/hil

# Serial: TC1 độ trễ báo cháy (10 lần), TC1b, TC3 watchdog mềm, TC5 ESP-NOW, V01
python serial_tc.py --port COM5 --repeat 10
python serial_tc.py --port COM5 --reboot           # + TC4: treo luồng lõi -> reset -> khôi phục FIRE
python serial_tc.py --port COM5 --interactive      # + PIR (đi qua cửa), V09 (che cảm biến)
python serial_tc.py --port COM5 --skip-long --node2-port COM6   # + T03: tắt riêng ESP-NOW / BLE trên Node 2 (TC5c)

# Web local: TC10 bảo mật, T07 điều khiển, TC8 độ trễ
python web_tc.py --host smartroom.local --password <WEB_PASS>
python web_tc.py --host smartroom.local --password <WEB_PASS> --fire --serial COM5    # TC2 qua web
python web_tc.py --host smartroom.local --password <WEB_PASS> --no-internet --latency 100   # rút WAN router (V06)
python web_tc.py --host smartroom.local --password <WEB_PASS> --brute --dos           # V15, V07

# CoreIOT: T11 RPC + telemetry, TC2 khóa liên động, T12 alarm, TC7.5 otaUrl sai tham số, TC11
python coreiot_rpc_tc.py --user <email> --password <mk> --device <ID A101>
python coreiot_rpc_tc.py --user <email> --password <mk> --device <ID A101> --fire --serial COM5
python coreiot_rpc_tc.py --user <email> --password <mk> --device <ID A101> --a102 <ID A102>
```

Lưu ý:
- **Không đốt lửa thật.** Mọi kịch bản cháy dùng `sim heat` / `sim light` qua Serial.
- Serial Monitor của PlatformIO phải **đóng** khi chạy `serial_tc.py` (một cổng chỉ mở được một lần).
- ESP32-S3 dùng USB native: khi chip khởi động lại, cổng COM biến mất vài giây; script tự mở lại.
- `coreiot_rpc_tc.py` không bao giờ gửi lệnh `otaUrl` hợp lệ. OTA thật (TC7.1–7.3) vẫn làm tay theo `docs/coreiot-setup.md` và quay video.
- Các script đã được thử với Node 1 và CoreIOT **giả lập**, chưa chạy trên kit thật. Lần chạy đầu trên kit có thể cần chỉnh regex hoặc thời gian chờ.

### Ánh xạ sang `docs/test-plan.md` và báo cáo

| TC | Script | Số đo đưa vào Chương 4 |
|---|---|---|
| TC1 | `serial_tc.py` | Thời gian từ lệnh tới FIRE; thời gian từ FIRE tới khi ngắt điện (mục tiêu ≤ 100 ms) |
| TC2 | `web_tc.py --fire`, `coreiot_rpc_tc.py --fire` | Mọi lệnh bật bị `fire_alarm_lock`; `allOff` được nhận; không đường nào tắt được báo cháy |
| TC3 | `serial_tc.py` | Thời gian phát hiện treo và phục hồi cho climate / light / ui |
| TC4 | `serial_tc.py --reboot` | Thời gian reset và khôi phục FIRE cho fire / act / fault |
| TC5 | `serial_tc.py` | Gói/s, tỉ lệ mất gói ESP-NOW và BLE |
| TC5c | `serial_tc.py --node2-port` | T03: tắt một đường, Node 2 vẫn online; thời gian hai đường hoạt động lại |
| TC6 | (làm tay) | RuleChain tắt thiết bị: xem `docs/test-plan.md` |
| TC7 | `coreiot_rpc_tc.py` (mục 5) + làm tay | `otaUrl` sai tham số bị từ chối |
| TC8 | `web_tc.py --latency`, `--no-internet` | Độ trễ web có và không có Internet |
| TC10 | `web_tc.py` | 401 khi không đăng nhập, GET bị từ chối, 403 khi thiếu header, không có CORS |
| TC11 | `coreiot_rpc_tc.py --a102` | Hai phòng dùng chung dashboard; độ trễ RPC; chu kỳ telemetry |
| TC9 | `run_all.sh` | Chụp phần TỔNG HỢP |

## 3. Nghiệm thu theo đợt sửa

Testcase cho từng đợt sửa (đợt 1–5 trong [`docs/README-sua-loi.md`](../docs/README-sua-loi.md)) nằm trong [`TESTCASES.md`](TESTCASES.md). Kiểm tự động phần máy tính:

```sh
python3 test/batch_check.py 1      # một đợt
python3 test/batch_check.py all    # mọi đợt
```
