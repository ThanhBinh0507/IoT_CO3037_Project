# Mô phỏng Node 1 bằng Wokwi

Chạy **chính firmware Node 1** trên ESP32-S3 giả lập, kèm cảm biến, LCD, LED, servo, relay, remote IR. Dùng để bắt lỗi trước khi có kit; số liệu Chương 4 và video demo vẫn phải lấy từ kit thật.

## Có gì trong thư mục

| File | Nội dung |
|---|---|
| `diagram.json` | Sơ đồ mạch, đúng số chân trong `node1_room_controller/include/config.h` (`static_checks.py` S37 kiểm tra) |
| `wokwi.toml` | Trỏ tới firmware build bằng env `wokwi` và custom chip DHT20 |
| `chips/dht20/` | Custom chip DHT20: mã nguồn `dht20.chip.c`, mô tả chân + thanh trượt `dht20.chip.json`, bản biên dịch `dht20.chip.wasm` |

| Linh kiện thật | Trong Wokwi | Chân |
|---|---|---|
| DHT20 | custom chip `dht20` (Wokwi không có sẵn) | SDA 11, SCL 12 |
| LCD 16x2 I2C (0x21) | `wokwi-lcd1602` chế độ I2C | SDA 11, SCL 12 |
| Cảm biến ánh sáng | `wokwi-photoresistor-sensor` | 1 |
| Mắt đọc IR + remote | `wokwi-ir-receiver` + `wokwi-ir-remote` | 5 |
| Quạt mini | LED xanh dương | 6 |
| Relay ổ cắm | `wokwi-relay-module` | 7 |
| Servo cửa sổ | `wokwi-servo` | 8 |
| 4 LED RGB | 4 `wokwi-neopixel` nối chuỗi | 9 |
| Nút BOOT | nút bấm xanh "OK / BOOT" | 0 |
| PIR của **Node 2** | `wokwi-pir-motion-sensor` nối thẳng Node 1 | 10 |

## Khác với kit thật

- **Không có Node 2, không có ESP-NOW, không có BLE.** Wokwi không mô phỏng ESP-NOW hay BLE giữa hai board; bản `wokwi` tự đặt `BLE_ENABLE 0`, nên T03 chỉ có minh chứng trên kit. Bản `wokwi` đọc PIR ở GPIO 10 và đóng gói y như gói của Node 2 (cùng `ROOM_ID`), rồi cho đi qua đúng hàm `on_link_data()`. Phần lọc phòng, `vacant_s`, RuleChain tự tắt vẫn thử được.
- **Wi-Fi là `Wokwi-GUEST`** (không cần mật khẩu, ra Internet được), không dùng `WIFI_SSID` trong `secrets.h`.
- **Serial qua UART0** (`ARDUINO_USB_CDC_ON_BOOT=0`) để hiện trong Serial Monitor của Wokwi.
- **Có lệnh thử nghiệm** (`sim`, `hang`, `reboot`) như env `yolo_uno_test`.
- **Cảm biến ánh sáng đảo chiều** (`LIGHT_INVERT=1`): module của Wokwi cho điện áp thấp hơn khi sáng hơn.
- **Không mở được web local** từ trình duyệt máy mình (cần Wokwi IoT Gateway).
- **Task Watchdog** có thể không được mô phỏng: `hang fire` có thể không làm chip khởi động lại. Watchdog mềm (`hang climate`) thì chạy được.
- Thời gian mô phỏng có thể chậm hơn thời gian thật khi máy yếu: không dùng số đo độ trễ từ Wokwi.

## Cài đặt (một lần)

1. **Build firmware cho Wokwi** (trong WSL):
   ```sh
   cd ~/smart-room-iot
   pio run -d node1_room_controller -e wokwi
   ```
   Cần `common/secrets.h` có `WEB_PASS` ≥ 10 ký tự và `COREIOT_TOKEN`. Kết quả: `node1_room_controller/.pio/build/wokwi/firmware.bin` và `firmware.elf`.

2. **Cài extension "Wokwi Simulator"** cho VS Code. Nếu mở dự án qua WSL (`code .` trong terminal WSL), cài extension trong cửa sổ WSL đó (nút "Install in WSL"). Lần đầu chạy, extension yêu cầu đăng nhập tài khoản Wokwi và kích hoạt license: làm theo hướng dẫn hiện ra.

3. **Mở thư mục `wokwi` thành một cửa sổ VS Code riêng**, để `wokwi.toml` nằm ở gốc:
   ```sh
   code ~/smart-room-iot/wokwi
   ```

4. Mở `diagram.json` để xem sơ đồ. Nhấn **F1 → "Wokwi: Start Simulator"**.

Mỗi lần sửa firmware: chạy lại bước 1, rồi khởi động lại mô phỏng.

## Kiểm tra

Trong lúc mô phỏng đang chạy, **bấm vào một linh kiện** để mở bảng điều khiển của nó (thanh trượt nhiệt độ, độ ẩm, ánh sáng; nút của PIR; bàn phím của remote). Serial Monitor nằm ở khung dưới sơ đồ, gõ lệnh được ở đó.

| # | Làm | Mong đợi | Nếu sai |
|---|---|---|---|
| 1 | Khởi động | Serial in `!! BẢN THỬ NGHIỆM`, `== smartroom-node1 ...`, `I2C scan: 0x21 0x38`, `WOKWI: bản mô phỏng...`, `Wi-Fi: ..., kênh 6`, sau ~5 s `Trạng thái phòng: NORMAL (warmup_done)` | Không có `0x38`: custom chip chưa nạp (kiểm `wokwi.toml`). Không có `0x21`: sai địa chỉ LCD |
| 2 | Nhìn LCD | Dòng 1 `29.0C 65% L....`; LED 0 xanh lá | LCD trống: xem bước 1 |
| 3 | Bấm DHT20, kéo **temperature** lên 35 | Vài giây sau LCD đổi theo | Không đổi: gửi log Serial |
| 4 | Bấm PIR → "Simulate motion" | LCD dòng 2 `Co nguoi`, rồi `Trong 0m...` khi hết chuyển động | Hiện `N2:--`: PIR chưa vào được đường xử lý Node 2 |
| 5 | Kéo **temperature** lên 60 | `Trạng thái phòng: FIRE (heat_absolute)`, `Đã ngắt ổ cắm...`; 4 LED đỏ/xanh xen kẽ; LED quạt tắt; relay nhả; servo quay 180°; LCD `!!! CO CHAY !!!` | Thiếu linh kiện nào thì ghi lại linh kiện đó |
| 6 | Kéo temperature về 29, đợi 2 s, bấm nút **OK / BOOT** giữ 2 s | `Nút BOOT: xác nhận...`, `NORMAL (local_ack)`; quạt, ổ cắm **vẫn tắt** | Xác nhận khi còn ≥ 50 °C thì báo cháy lại: đúng thiết kế |
| 7 | Remote IR: bấm lần lượt các phím | Phím chưa gán in `IR code: 0x...`. Phím `1` (0xFF30CF) bật/tắt quạt; `2` ổ cắm; `3` đèn; `4` cửa sổ | Remote của Wokwi có thể có mã khác remote thật: ghi lại mã in ra, sửa `IR_KEY_*` trong `config.h` |
| 8 | Bấm nguồn sáng (photoresistor), tăng ánh sáng mạnh và giữ nguyên | `PRE_ALARM (indicator)`, ~75 s sau `NORMAL (not_confirmed)` (V01: ánh sáng đứng yên được học làm nền) | Không lên PRE_ALARM: kiểm `LIGHT_INVERT` |
| 9 | Tăng ánh sáng rồi trong 10 s tăng temperature thêm ≥ 3 °C | `FIRE (fire_confirmed)` | |
| 10 | Bấm DHT20, đặt **fault** = 1 | ~3–4 s sau `LỖI cảm biến DHT20`, LCD `LOI DHT20`; LED 0 vàng nháy | |
| 11 | Đang PRE_ALARM vì ánh sáng, đặt **fault** = 1 | `FIRE (sensor_lost_in_alarm)` (V10) | |
| 12 | Gõ trên Serial: `status`, `sim heat 30`, `sim off`, `ack`, `hang climate` | Như khi chạy trên kit; `hang climate` → `WATCHDOG: ... khởi động lại climate`, rồi `đã phục hồi` | |
| 13 | CoreIOT | `MQTT: đã kết nối CoreIOT`; dashboard của device có token trong `secrets.h` nhận telemetry, có thêm `test_build: true`; switch Quạt trên dashboard làm LED quạt sáng | Dừng Node 1 ảo (`virtual_node1.py`) nếu nó đang dùng cùng token |

Chụp ảnh sơ đồ lúc FIRE (bước 5) và lúc NORMAL để làm hình minh họa. Ghi rõ "mô phỏng Wokwi" dưới hình.

## Kiểm tra tự động (tùy chọn)

`wokwi-cli` chạy được mô phỏng không cần giao diện, cần token Wokwi CI (tạo trên trang tài khoản Wokwi):

```sh
wokwi-cli lint wokwi                                    # kiểm sơ đồ, không cần token
export WOKWI_CLI_TOKEN=<token>
wokwi-cli --timeout 60000 --expect-text "Trạng thái phòng: NORMAL" wokwi
```

## Sửa custom chip DHT20

Mã nguồn ở `chips/dht20/dht20.chip.c`. Sau khi sửa: chạy `bash chips/dht20/build.sh` (cần `clang`, `wasi-libc`, ghi trong file), rồi `bash test/run_all.sh` để test `wokwi_dht20` (chạy chip với thư viện DHT20 thật mà firmware dùng) vẫn đạt.
