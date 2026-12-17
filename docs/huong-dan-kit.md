# Hướng dẫn đấu nối bộ kit AIoT và chạy thử trên phần cứng

Tài liệu này đi từ hộp kit tới lúc có minh chứng cho Chương 4: chọn linh kiện, đấu nối, nạp firmware từ WSL, rồi kiểm từng chức năng theo yêu cầu (F01–F12, T03, T06, T07, T11–T14, N06).

Số chân lấy từ **định nghĩa board chính thức của OhStem** (`AITT-VN/ohstem_arduino_board`, các file `variants/yolo_uno/pins_arduino.h` và `variants/yolobit/pins_arduino.h`). Nhãn in trên cổng Grove của kit có thể khác cách ghi trong tài liệu này. Trước khi cắm, đối chiếu tên chân (D2, A0, P0…) in trên mạch.

---

## 1. Linh kiện cần dùng

| Linh kiện trong kit | Gắn vào | Vai trò | Mã |
|---|---|---|---|
| YoloUNO (ESP32-S3) | — | Node 1, bộ điều khiển phòng | bắt buộc |
| Yolo:Bit + mạch mở rộng | — | Node 2, cảm biến ở cửa | T03, T06 |
| DHT20 | Node 1 | Nhiệt độ, độ ẩm (phát hiện cháy) | F01, F03 |
| Cảm biến ánh sáng | Node 1 | Dấu hiệu ngọn lửa | F01, F03 |
| Màn hình LCD 16x2 (I2C) | Node 1 | Hiển thị trạng thái | F04 |
| Mắt đọc IR + remote | Node 1 | Điều khiển, xác nhận báo cháy | F04, F06 |
| Quạt mini + USB đóng ngắt 2 kênh | Node 1 | Thiết bị điện được điều khiển | F06 |
| Relay | Node 1 | Mô phỏng ổ cắm, bị ngắt khi cháy | F04, F06 |
| Servo MG90 | Node 1 | Cửa sổ / rèm | F04, F06 |
| 4 LED RGB | Node 1 | Đèn phòng, nháy đỏ khi cháy | F04, F06 |
| PIR | Node 2 | Có người / phòng trống | F02 |
| 2 cáp USB-C, dây Grove | — | Nạp, cấp nguồn | — |

**Không dùng:** cảm biến độ ẩm đất, máy bơm mini, cảm biến khoảng cách (đề tài không chọn T04/T05). Buzzer báo cháy tại cửa dùng **buzzer có sẵn trên Yolo:Bit**, không cần linh kiện rời.

---

## 2. Sơ đồ đấu nối

### 2.1. Node 1 — YoloUNO

| Linh kiện | Chân linh kiện | Chân YoloUNO | GPIO | Hằng trong `config.h` |
|---|---|---|---|---|
| DHT20 | SDA / SCL / VCC / GND | cổng **I2C** (SDA = A4, SCL = A5) | 11 / 12 | `PIN_I2C_SDA`, `PIN_I2C_SCL` |
| LCD 16x2 I2C | SDA / SCL / VCC / GND | cổng **I2C** thứ hai (chung bus với DHT20) | 11 / 12 | `LCD_I2C_ADDR` (0x21 hoặc 0x27) |
| Cảm biến ánh sáng | OUT (analog) | cổng **A0** | 1 | `PIN_LIGHT` |
| Mắt đọc IR | OUT | cổng **A3-A2** (A2) | 3 | `PIN_IR_RX` |
| USB đóng ngắt, kênh 1 (quạt) | IN1 | cổng **D4-D3** (D3) | 6 | `PIN_FAN` |
| Relay | IN | cổng **D6-D5** (D5) | 8 | `PIN_OUTLET` |
| Servo MG90 | nâu-G, đỏ-V, cam-S | hàng chân **G-V-S của D11** | 38 | `PIN_SERVO` |
| 4 LED RGB | DIN | cổng **D10-D9** (D9) | 18 | `PIN_RGB_LEDS` |
| Nút xác nhận | — | nút **BOOT** có sẵn | 0 | `PIN_ACK_BUTTON` |

```
                     ┌──────────── YoloUNO (Node 1) ────────────┐
 DHT20 ──────I2C────►│ SDA=A4 (11) / SCL=A5 (12)                │
 LCD 16x2 ───I2C────►│   (chung bus I2C)                        │
 Ánh sáng ──────────►│ A0 (1)                                   │
 Mắt IR ────────────►│ A2 (3)                                   │
                     │ D3 (6) ─────► USB đóng ngắt kênh 1 ─► Quạt│
                     │ D5 (8) ─────► Relay (ổ cắm mô phỏng)     │
                     │ D11 (38) ───► Servo MG90 (cửa sổ)        │
                     │ D9 (18) ────► 4 LED RGB                  │
                     │ BOOT (0): giữ 1,5 s = xác nhận báo cháy  │
                     └──────────────────────────────────────────┘
                            ▲  ESP-NOW (T06) + BLE (T03)  │
                            │                             ▼
                     ┌──────── Yolo:Bit (Node 2) ───────────────┐
 PIR ───────────────►│ P0 (GPIO 32)                             │
                     │ Buzzer có sẵn (GPIO 25): kêu khi cháy    │
                     └──────────────────────────────────────────┘
```

Lưu ý khi đấu:
- **Quạt không nối thẳng vào chân GPIO.** Chân D3 chỉ điều khiển module USB đóng ngắt; quạt cắm vào cổng USB của module.
- **Servo dễ làm sụt nguồn.** MG90 kéo dòng lớn lúc khởi động. Nếu YoloUNO tự khởi động lại mỗi khi servo quay, cấp thêm nguồn qua jack DC của YoloUNO thay vì chỉ cấp từ cổng USB của laptop.
- **Cổng Grove mang hai tín hiệu.** Mỗi linh kiện dùng chân tín hiệu chính của cổng (chân Dx in trên nhãn). Nếu kit chỉ còn cổng mang số chân khác, sửa hằng tương ứng trong `node1_room_controller/include/config.h`, rồi chạy `python3 test/static_checks.py` (S30 bắt chân trùng hoặc chân cấm) và build lại.
- **Không dùng GPIO 19, 20** (USB) **và 26–32** (flash/PSRAM) của ESP32-S3. S30 sẽ báo nếu lỡ dùng.

### 2.2. Node 2 — Yolo:Bit

| Linh kiện | Chân linh kiện | Chân Yolo:Bit | GPIO | Hằng trong `config.h` |
|---|---|---|---|---|
| PIR | OUT | cổng **P0** trên mạch mở rộng | 32 | `PIN_PIR` |
| Buzzer | — | có sẵn trên Yolo:Bit | 25 | `PIN_BUZZER` |

Cắm Yolo:Bit vào mạch mở rộng, rồi cắm PIR vào cổng P0. Đặt Node 2 ở cửa phòng, PIR hướng vào lối đi. Vị trí đặt PIR vẫn là mục **D1 chờ nhóm quyết** (`docs/fix-plan.md`).

---

## 3. Cấu hình trước khi nạp

### 3.1. `common/secrets.h`

```c
#define WIFI_SSID      "..."        // Wi-Fi 2.4 GHz (ESP32 không bắt được 5 GHz)
#define WIFI_PASS      "..."
#define COREIOT_TOKEN  "..."        // access token của Phong_A101 (Devices -> Phong_A101 -> Copy access token)
#define WEB_PASS       "..."        // ≥ 10 ký tự, khác mật khẩu mẫu
```

Kiểm tra lại bằng `python3 test/static_checks.py`. Hai dòng `S12` (token, tên Wi-Fi) phải là `PASS`. Nếu còn `FAIL` thì file vẫn đang giữ giá trị mẫu, và kit sẽ không vào được Wi-Fi hoặc CoreIOT. **Không commit file này.**

### 3.2. Mã phòng

`ROOM_ID` trong `node1_room_controller/include/config.h` và `node2_door_sensor/include/config.h` phải **giống nhau** (mặc định 101). Cả ESP-NOW lẫn BLE chỉ nhận gói mang đúng mã phòng (S36 kiểm tra).

### 3.3. Flash 4 MB và bảng phân vùng

Theo định nghĩa board của OhStem, YoloUNO có **4 MB flash**. `platformio.ini` của Node 1 đã đặt `board_upload.flash_size = 4MB` và bảng phân vùng `min_spiffs.csv` (hai vùng app 1,9 MB cho OTA; firmware có BLE nặng khoảng 1,24 MB). Vì đổi bảng phân vùng, **lần nạp đầu tiên phải qua cáp USB**, không qua OTA.

---

## 4. Nạp firmware từ WSL

WSL không thấy cổng USB của Windows nếu chưa chuyển cổng sang. Dùng `usbipd-win`:

```powershell
# PowerShell (Run as Administrator), làm một lần
winget install usbipd
usbipd list                                   # tìm BUSID của YoloUNO / Yolo:Bit
usbipd bind --busid 2-3                       # thay 2-3 bằng BUSID thật
usbipd attach --wsl --busid 2-3 --auto-attach # tự gắn lại khi board khởi động lại
```

```sh
# Ubuntu (WSL)
sudo usermod -aG dialout $USER      # một lần, rồi đóng/mở lại terminal
ls /dev/ttyACM* /dev/ttyUSB*        # YoloUNO (USB native) thường là ttyACM0, Yolo:Bit thường là ttyUSB0

cd ~/smart-room-iot
# Bản thử nghiệm (có lệnh sim/hang) để đo Chương 4; bản nộp/demo dùng -e yolo_uno
pio run -d node1_room_controller -e yolo_uno_test -t upload --upload-port /dev/ttyACM0
pio run -d node2_door_sensor -t upload --upload-port /dev/ttyUSB0

pio device monitor -b 115200 -p /dev/ttyACM0   # Node 1 (Ctrl+C để thoát)
pio device monitor -b 115200 -p /dev/ttyUSB0   # Node 2, ở terminal khác
```

Nếu nạp báo `Failed to connect` hoặc `No serial data received`: giữ nút **BOOT**, nhấn rồi thả **RESET**, thả **BOOT**, rồi nạp lại. Nạp xong nhấn RESET một lần.

---

## 5. Kiểm tra khởi động (5 phút)

Bật Node 2 trước, rồi Node 1. Dòng log mong đợi:

**Node 2**
```
ESP-NOW chạy trên kênh 6
BLE: quảng bá KTX-N2-101
Node 2 sẵn sàng, phòng 101. Lệnh: hang | link espnow|ble on|off
BLE: thiết bị đã kết nối (1)
PIR: có chuyển động
```

**Node 1**
```
== smartroom-node1 1.0.0, boot #1, reset reason 1 ==
I2C scan: 0x21 0x38                    <- 0x38 là DHT20, 0x21/0x27 là LCD
[    1234] Wi-Fi: 192.168.1.50, kênh 6
[    3456] BLE: đã kết nối Node 2 aa:bb:cc:dd:ee:ff
[    5041] Trạng thái phòng: NORMAL (warmup_done) T=28.9 L=1795
```

Gõ `status` vào Serial của Node 1:
```
state=NORMAL cause=warmup_done ind=0x0 T=28.9 H=65 L=1795 motion=0 vacant=12
fan=0 outlet=1 lamp=0 curtain=0 faults=- node2 rx=40 lost=0 foreign=0 room=101
link: espnow=on ble=on (connected=1 rx=38 lost=0)
```

| Không thấy | Kiểm tra |
|---|---|
| Serial không in gì | `platformio.ini`: đổi `-DARDUINO_USB_CDC_ON_BOOT=1` thành `0` (board của OhStem đặt 0), build và nạp lại |
| Khởi động lại liên tục, log có `Detected size ... smaller` | Firmware build sai cỡ flash. Kiểm tra `board_upload.flash_size = 4MB` (S39) |
| Chip dừng với `Should enable WiFi modem sleep when both WiFi and Bluetooth are enabled` | Ai đó đã sửa thành `WiFi.setSleep(false)`. S38 bắt lỗi này |
| Không có `0x38` trong dòng `I2C scan` | Dây SDA/SCL của DHT20 đảo hoặc lỏng |
| LCD sáng nhưng không có chữ | Địa chỉ sai (đổi `LCD_I2C_ADDR` theo dòng I2C), hoặc vặn biến trở tương phản sau LCD |
| `faults=LIGHT` | Giá trị ánh sáng dính trần (≥ 4090) liên tục 60 s: cảm biến chập hoặc bị đèn chiếu thẳng quá lâu. Phòng tối **không** còn gây lỗi này (V09 đã sửa) |
| `link: ... ble=off` | `ROOM_ID` hai node lệch nhau; Node 2 chưa chạy; hoặc dùng điện thoại xem `KTX-N2-101` có quảng bá không (mục 6.3) |
| `espnow=off` nhưng `ble=on` | Node 2 đang lệch kênh Wi-Fi (router đổi kênh). Node 2 tự dò lại sau 10 s; BLE vẫn giữ dữ liệu PIR trong lúc đó |

### Điền mã phím remote

Bấm từng phím trên remote. Phím chưa gán in ra `IR code: 0x... (chưa gán phím)`. Chép mã vào `IR_KEY_ACK` (phím OK), `IR_KEY_FAN` (1), `IR_KEY_OUTLET` (2), `IR_KEY_LAMP` (3), `IR_KEY_CURTAIN` (4) trong `config.h`, rồi build và nạp lại.

---

## 6. Kiểm tra từng chức năng theo yêu cầu

Mỗi bước nên quay video kèm màn hình Serial/dashboard để làm minh chứng. **Không đốt lửa thật**: mọi kịch bản cháy dùng lệnh `sim heat` trên bản `yolo_uno_test`.

### 6.1. Bảng kiểm nhanh

| # | Yêu cầu | Thao tác | Kết quả mong đợi | Minh chứng |
|---|---|---|---|---|
| 1 | F01 cảm biến | Hà hơi vào DHT20; che cảm biến ánh sáng | `status`: T, H tăng; L giảm. LCD đổi số. Dashboard cập nhật ≤ 5 s | video |
| 2 | F06 điều khiển tại chỗ | Remote phím 1–4 | Quạt, relay, LED, servo đổi trạng thái; nhật ký `remote IR: fan = 1` | video |
| 3 | F03 + F04 báo cháy | Serial: `sim heat 30` | ≤ 1,5 s: `Trạng thái phòng: FIRE (heat_absolute)`; relay ngắt, quạt tắt, servo theo `FIRE_WINDOW_PCT`, LED đỏ/xanh, LCD "Ra ngoai ngay"; **buzzer Yolo:Bit kêu**; log `Đã ngắt ổ cắm ...: N ms sau phát hiện` (mục tiêu ≤ 100 ms) | log + video |
| 4 | F04 khóa liên động | Khi đang FIRE: bấm phím 1 trên remote, bật quạt trên web và dashboard | Bị từ chối: `Từ chối fan=1 từ ...: đang báo cháy` | log |
| 5 | F04 xác nhận tại chỗ | `sim off`, rồi phím OK (hoặc giữ BOOT 1,5 s) | Về NORMAL; buzzer tắt; CoreIOT xóa alarm Fire | video |
| 6 | F02 + T06 ESP-NOW | Đi qua trước PIR | Node 2 `PIR: có chuyển động`; Node 1 `motion=1`, `vacant=0`; `link: espnow=on` | log |
| 7 | **T03 BLE** | Node 2 gõ `link espnow off`, chờ 10 s, `status` trên Node 1 | `link: espnow=off ble=on`; `motion`/`vacant` vẫn đúng khi đi qua PIR; nhật ký `ESP-NOW: không nhận được gói của Node 2`, **không** có "Mất liên lạc với Node 2" | log + video |
| 8 | T03 chiều ngược | Vẫn tắt ESP-NOW, Node 1 `sim heat 30` | Buzzer ở cửa vẫn kêu: trạng thái FIRE tới Node 2 qua BLE | video |
| 9 | T03 đường ngược lại | Node 2 `link espnow on`, `link ble off` | Node 1: `BLE: mất kết nối Node 2`, `link: espnow=on ble=off`, Node 2 vẫn online | log |
| 10 | Mất Node 2 | Rút điện Node 2 | Sau ~5 s: `Mất liên lạc với Node 2 (cả ESP-NOW và BLE)`; `faults=NODE2`; dashboard không còn `vacant_s` | log |
| 11 | F05 watchdog | `hang climate`, sau đó `hang fire` | Luồng climate khởi động lại; `hang fire` làm chip reset, khôi phục FIRE nếu đang cháy | log (TC3, TC4) |
| 12 | T07 web local | Trình duyệt cùng Wi-Fi mở `http://smartroom.local` (hoặc IP), đăng nhập | Thấy số đo, bật/tắt thiết bị; rút dây WAN router vẫn dùng được | video, `web_tc.py` |
| 13 | T11 dashboard | Dashboard "Phòng KTX", chọn Phong_A101 | Thẻ trạng thái + switch Quạt/Ổ cắm điều khiển được kit thật | video |
| 14 | T12 RuleChain | Bật quạt; đứng ngoài tầm PIR > `vacant_off_s` (60 s khi thử) | Nhật ký `RuleChain: tắt toàn bộ thiết bị`; quạt tắt | video |
| 15 | Notification (T13, đã cấu hình, không đăng ký điểm) | Bước 3 trên kit thật | Chuông CoreIOT có thông báo Fire, High temperature | không bắt buộc |
| 16 | T14 OTA | Mục 6.4 | Kit tải, kiểm SHA-256, khởi động vào 1.0.1 | video |
| 17 | N06 | Mở `n06-dashboard/index.html`, đăng nhập CoreIOT | Các sự cố ở bước 3, 7, 10 xuất hiện đúng nhóm | ảnh |

### 6.2. Script đo tự động (Chương 4)

Đóng mọi Serial Monitor trước khi chạy (một cổng chỉ mở được một lần):

```sh
cd ~/smart-room-iot && source .venv/bin/activate && pip install pyserial
cd test/hil
python3 serial_tc.py --port /dev/ttyACM0 --repeat 10 --skip-long                       # TC1, TC1b, TC3, TC5
python3 serial_tc.py --port /dev/ttyACM0 --skip-long --node2-port /dev/ttyUSB0         # + T03: chuyển đường ESP-NOW <-> BLE
python3 serial_tc.py --port /dev/ttyACM0 --interactive                                 # + PIR, V09, V01 (~3 phút)
python3 web_tc.py --host smartroom.local --password '<WEB_PASS>'                       # T07, TC10
python3 coreiot_rpc_tc.py --user <email> --password '<mk>' --device <Device ID A101>   # T11, T12, TC11
```

Kết quả nằm trong `test/hil/results/<tên>-<thời điểm>/` (`log.txt` cho phụ lục, `results.csv` cho bảng Chương 4). Sau khi có kết quả, chạy `python3 test/batch_check.py all`: đợt 5 (V06, V07) chỉ đạt khi đã có số đo trên kit.

### 6.3. Minh chứng T03 bằng điện thoại

Cài **nRF Connect for Mobile**, quét và tìm `KTX-N2-101`. Node 2 cho tối đa 2 kết nối, nên Node 1 vẫn giữ kết nối trong lúc điện thoại vào. Vào dịch vụ `6b74785f-0001-…`, đặc tính `6b74785f-0002-…`, bật notify. Mỗi giây có một gói 18 byte:

| Byte | Ý nghĩa | Ví dụ |
|---|---|---|
| 0–1 | magic `0xB17E` | `7E-B1` |
| 2, 3, 4 | phiên bản 2, loại 1 (PRESENCE), node 2 | `02-01-02` |
| 5 | có chuyển động | `01` khi đi qua PIR |
| 8–11 | số thứ tự gói | tăng 1 mỗi giây |
| 16–17 | ROOM_ID | `65-00` = 101 |

Chụp màn hình lúc byte 5 đổi `00` → `01` khi có người đi qua: đây là minh chứng "cảm biến dùng kết nối BLE với thiết bị khác".

### 6.4. OTA trên kit thật

1. Nạp bản 1.0.0 qua USB (bước 4).
2. Đổi `FW_VERSION` trong `config.h` thành `"1.0.1"`, build `pio run -d node1_room_controller -e yolo_uno`.
3. CoreIOT → Advanced features → OTA updates → thêm package: title `smartroom-node1`, version `1.0.1`, file `node1_room_controller/.pio/build/yolo_uno/firmware.bin`, checksum SHA-256.
4. Gán package cho Phong_A101 (hoặc profile KTX_Room). Node 1 log `OTA: bắt đầu tải`, `VERIFIED`, rồi khởi động lại với `OTA: đang chạy phiên bản mới 1.0.1`.
5. Thử thêm: gán OTA trong lúc `sim heat 30` → `OTA: hoãn vì đang báo cháy`.

Xong thì đổi `FW_VERSION` về giá trị nhóm muốn nộp.

---

## 7. Giới hạn cần nói khi demo

- **BLE và Wi-Fi dùng chung radio.** Khi bật BLE, ESP-IDF bắt buộc bật modem sleep của Wi-Fi, nên Node 1 có thể nhận ít gói ESP-NOW hơn trước. Đây là lý do giữ cả hai đường: Node 2 chỉ bị coi là mất khi cả hai cùng im lặng. Đo tỉ lệ mất gói từng đường bằng `serial_tc.py` (TC5) để đưa vào báo cáo.
- **BLE không ghép cặp, không mã hóa (V20)**, giống ESP-NOW (V11). Một thiết bị cố ý giả Node 2 cùng `ROOM_ID` có thể gửi "có người" giả, làm RuleChain không tắt thiết bị. Báo cháy **không** phụ thuộc dữ liệu từ Node 2.
- **Wokwi không mô phỏng BLE.** Bản `-e wokwi` tự tắt BLE; T03 chỉ có minh chứng trên kit.
- **Node 2 dùng Yolo:Bit** (mục H2, chờ nhóm hỏi thầy).
