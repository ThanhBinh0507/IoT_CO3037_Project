# Phòng KTX thông minh

Bài tập lớn môn **Internet of Things** (HCMUT, HK 261, GVHD TS. Lê Trọng Nhân), đề tài B. Hệ thống giám sát và điều khiển một phòng ký túc xá trên nền tảng **CoreIOT**, phần cứng là bộ kit AIoT của trường với **YoloUNO (ESP32-S3)**.

Hệ thống giải quyết ba việc:

1. **Phát hiện cháy và ngắt điện tại chỗ.** Node 1 theo dõi nhiệt độ và ánh sáng. Khi phát hiện cháy, nó ngắt ổ cắm và tắt quạt mà không cần chờ mạng.
2. **Tự tắt thiết bị khi phòng trống.** Node 2 đặt ở cửa báo có người hay không. RuleChain trên CoreIOT tắt các thiết bị còn bật khi phòng trống quá lâu.
3. **Giám sát, điều khiển từ xa và tại chỗ.** Có dashboard CoreIOT, trang web chạy ngay trên thiết bị, cảnh báo, thông báo, cập nhật firmware OTA, cùng một trang riêng ghi nhật ký sự cố.

> Đây là hệ thống minh họa cho môn học, không thay thế đầu báo cháy đạt chuẩn. Xem [Hạn chế](#hạn-chế).

---

## Mục lục

- [Kiến trúc](#kiến-trúc)
- [Yếu tố công nghệ](#yếu-tố-công-nghệ)
- [Tính năng](#tính-năng)
- [Phần cứng và đấu nối](#phần-cứng-và-đấu-nối)
- [Bắt đầu nhanh](#bắt-đầu-nhanh)
- [CoreIOT](#coreiot)
- [Kiểm thử](#kiểm-thử)
- [Trạng thái kiểm chứng](#trạng-thái-kiểm-chứng)
- [Hạn chế](#hạn-chế)
- [Cấu trúc thư mục](#cấu-trúc-thư-mục)
- [Tài liệu](#tài-liệu)
- [Tham khảo và kế thừa](#tham-khảo-và-kế-thừa)

---

## Kiến trúc

| Node | Mạch | Vai trò |
|---|---|---|
| **Node 1**, bộ điều khiển phòng | YoloUNO (ESP32-S3) | DHT20, cảm biến ánh sáng, LCD 16x2, mắt đọc IR, nút xác nhận; điều khiển quạt, relay (ổ cắm), servo (cửa sổ), 4 LED RGB; kết nối CoreIOT qua MQTT; chạy webserver local |
| **Node 2**, cảm biến cửa | Yolo:Bit (ESP32) | PIR ở cửa phòng; gửi dữ liệu sang Node 1 qua **BLE** và **ESP-NOW** song song; buzzer có sẵn kêu tại cửa khi có cháy |

Node 2 không kết nối CoreIOT. Node 1 chuyển tiếp dữ liệu của Node 2 lên (mô hình kết nối "kết hợp").

```mermaid
flowchart LR
  subgraph N2["Node 2 — Yolo:Bit"]
    PIR[PIR] --> N2FW[firmware<br/>TWDT]
    N2FW --> BZ[buzzer cửa]
  end
  subgraph N1["Node 1 — YoloUNO"]
    subgraph C1["Core 1: lõi an toàn"]
      CL[climate<br/>DHT20] --> FI[fire<br/>máy trạng thái]
      LI[light<br/>ADC] --> FI
      UI[ui<br/>LCD, IR, nút BOOT] --> FI
      FI --> AC[act<br/>relay, quạt, servo, LED]
      FA[fault<br/>watchdog] -.giám sát.-> CL & LI & UI
    end
    subgraph C0["Core 0: mạng"]
      CO[comm<br/>Wi-Fi, MQTT, OTA, web, ESP-NOW]
      BL[ble<br/>GATT client]
    end
    FI --> CO
  end
  N2FW <-- "BLE GATT (T03)<br/>notify PIR / ghi trạng thái" --> BL --> CO
  N2FW <-- "ESP-NOW (T06)<br/>PIR 1 s / trạng thái 2 s" --> CO
  CO <-- "MQTT<br/>telemetry, RPC, OTA" --> CORE[(CoreIOT<br/>RuleChain, alarm,<br/>notification, OTA)]
  CORE --> DB[Dashboard Phòng KTX]
  CORE --> N06[Trang N06<br/>nhật ký sự cố]
  PHONE[Trình duyệt trong LAN] -- "HTTP (T07)" --> CO
```

**Nguyên tắc thiết kế**

- **Lõi an toàn tách khỏi mạng.** Đọc cảm biến, quyết định và chấp hành chạy trên core 1 với ưu tiên cao. Wi-Fi, MQTT, BLE, OTA và web chạy trên core 0. Mạng chậm hay mất không làm chậm việc phát hiện cháy.
- **Báo cháy được chốt.** Chỉ xác nhận tại chỗ (giữ nút BOOT 1,5 s, phím OK trên remote IR, hoặc lệnh `ack` qua cáp USB) mới tắt được báo cháy. Dashboard, web, RuleChain và RPC đều bị khóa liên động trong lúc cháy.
- **Không mất trạng thái khi reset.** Trạng thái báo cháy lưu trong RTC RAM. Watchdog reset chip giữa lúc đang cháy thì Node 1 khôi phục ngay trạng thái FIRE.
- **Cảm biến hỏng thì nhạy hơn, không kém đi.** Cảm biến ánh sáng lỗi (dính trần phía sáng 60 s) thì chỉ cần nhiệt tăng nhanh là báo cháy. DHT20 hỏng giữa lúc đang có dấu hiệu ánh sáng thì cũng báo cháy. Phòng tối là số đo hợp lệ, không bị coi là lỗi.
- **Hai đường tới Node 2.** BLE và ESP-NOW chở cùng một gói tin. Node 2 chỉ bị coi là mất khi cả hai đường cùng im lặng.
- **Logic phát hiện cháy là C++ thuần** (`fire_logic.cpp`), nhận thời gian làm tham số, nên chạy được unit test trên máy tính và dùng lại trong Node 1 ảo.

### Máy trạng thái phát hiện cháy

```mermaid
stateDiagram-v2
  [*] --> WARMUP
  WARMUP --> NORMAL: 5 s, dựng nền ánh sáng
  NORMAL --> PRE_ALARM: một dấu hiệu (ánh sáng tăng đột ngột hoặc nhiệt tăng nhanh)
  PRE_ALARM --> NORMAL: hết dấu hiệu / đèn được học làm nền
  PRE_ALARM --> FIRE: dấu hiệu thứ hai xác nhận trong 15 s
  NORMAL --> FIRE: nhiệt ≥ 50 °C
  WARMUP --> FIRE: nhiệt ≥ 50 °C
  FIRE --> NORMAL: xác nhận tại chỗ (nút BOOT / remote / ack)
  [*] --> FIRE: khởi động lại khi đang cháy
```

### Luồng và watchdog (Node 1)

| Luồng | Core | Ưu tiên | Chu kỳ | Giám sát | Khi treo |
|---|---|---|---|---|---|
| `fault` | 1 | 7 | 250 ms | TWDT 5 s | Reset chip |
| `act` | 1 | 6 | 50 ms | TWDT 5 s | Reset chip |
| `fire` | 1 | 5 | 200 ms | TWDT 5 s | Reset chip, khôi phục FIRE từ RTC RAM |
| `climate` (DHT20) | 1 | 3 | 1,1 s | Mềm 4 s | Cô lập, khởi động lại luồng (tối đa 3 lần) |
| `light` | 1 | 3 | 200 ms | Mềm 1 s | Cô lập, khởi động lại luồng |
| `ui` (LCD, IR, nút) | 1 | 2 | 50 ms | Mềm 3 s | Khởi động lại luồng |
| `comm` | 0 | 1 | 10 ms | — | MQTT, OTA; mạng chậm không được reset lõi an toàn |
| `ble` | 0 | 1 | 100 ms | — | Quét, kết nối Node 2 qua BLE |
| esp_timer `espnow_tick` | 0 | — | 200 ms | — | Gửi trạng thái phòng sang Node 2 |

---

## Yếu tố công nghệ

Theo thang điểm của thông báo BTL: `min(8; Σ công nghệ) + báo cáo (≤ 2) + min(1; Σ nâng cao)`.

| Mã | Yếu tố | Hiện thực trong dự án | Điểm |
|---|---|---|---|
| T03 | Cảm biến kết nối BLE với thiết bị khác | Node 2 (GATT server) notify gói PIR; Node 1 (GATT client) tìm Node 2 theo `ROOM_ID` trong gói quảng bá; trạng thái phòng ghi ngược lại | 1.5 |
| T06 | ESP-NOW | PIR từ Node 2 sang Node 1 mỗi giây; trạng thái báo cháy từ Node 1 sang Node 2; gói lọc theo mã phòng | 1.5 |
| T07 | Webserver trên thiết bị | Trang web có đăng nhập trên Node 1 (`http://smartroom.local`): số đo, điều khiển, nhật ký; chạy khi mất Internet | 1.0 |
| T11 | Template, dashboard | Device profile `KTX_Room` dùng chung cho nhiều phòng; dashboard "Phòng KTX" (cảm biến, công tắc RPC, cửa sổ, liên kết Node 2, biểu đồ, alarm, nhật ký) | 1.0 |
| T12 | RuleChain | Tạo/xóa alarm Fire, High temperature, Sensor fault; gửi RPC `allOff` khi phòng trống quá `vacant_off_s` | 1.0 |
| T13 | Notification | Đã cấu hình (thông báo khi có alarm Fire, High temperature, Sensor fault), **không đăng ký điểm** | — |
| T14 | OTA | Nhận firmware từ CoreIOT, tải theo luồng, kiểm SHA-256 trước khi chuyển phân vùng, hoãn khi đang báo cháy | 2.0 |
| | **Tổng công nghệ** | | **8** |
| N06 | Dashboard riêng phát hiện và ghi nhận sự kiện | `n06-dashboard/`: đọc telemetry và alarm từ CoreIOT, tự phát hiện sự cố, lưu, xuất CSV, ghi ngược `incident` lên CoreIOT | +1.0 |

Không làm: T01 (Tasmota), T02 (kit không có RS485), T04/T05 (TinyML), T08/T09/T10/T15 (gateway).

---

## Tính năng

| Mã | Tính năng | Ở đâu | Yếu tố |
|---|---|---|---|
| F01 | Đo nhiệt độ, độ ẩm (~1 s), ánh sáng (5 lần/s); gửi CoreIOT mỗi 5 s, mỗi 1 s khi có cảnh báo, gửi ngay khi đổi trạng thái | Node 1 | T11 |
| F02 | PIR gửi trạng thái có người mỗi 1 s qua BLE và ESP-NOW; Node 1 tính thời gian phòng trống `vacant_s` và tỉ lệ mất gói từng đường | Node 2 → Node 1 | T03, T06 |
| F03 | Phát hiện cháy: nhiệt ≥ 50 °C; hoặc ánh sáng tăng đột ngột **và** nhiệt tăng nhanh, xác nhận chéo trong 15 s. Một dấu hiệu đơn lẻ chỉ gây cảnh báo sớm (PRE_ALARM). Ánh sáng tăng rồi đứng yên 60 s (bật đèn) được học làm nền | Node 1 | — |
| F04 | Khi cháy: ngắt ổ cắm, tắt quạt, đặt cửa sổ theo `FIRE_WINDOW_PCT`, LED nháy đỏ, LCD báo cháy, buzzer kêu ở cửa. Báo cháy chốt, chỉ tắt bằng xác nhận tại chỗ | Node 1, Node 2 | — |
| F05 | Watchdog hai mức: luồng cảm biến treo thì cô lập và khởi động lại; luồng lõi treo thì reset chip và khôi phục báo cháy | Node 1, Node 2 | — |
| F06 | Bật/tắt quạt, ổ cắm, đèn, đóng/mở cửa sổ từ dashboard, web local, remote IR | Node 1 | T07, T11 |
| F07 | Trang web trên Node 1, có đăng nhập, chạy khi mất Internet | Node 1 | T07 |
| F08 | Dashboard dùng chung cho nhiều phòng (Phong_A101 là kit thật, Phong_A102 là phòng giả lập) | CoreIOT | T11 |
| F09 | RuleChain: phòng trống quá lâu mà thiết bị còn bật thì gửi `allOff`; tạo/xóa alarm | CoreIOT | T12 |
| F10 | Thông báo khi cháy, nhiệt > 35 °C, cảm biến lỗi | CoreIOT | — (T13 đã cấu hình, không đăng ký điểm) |
| F11 | Cập nhật firmware OTA, kiểm SHA-256, từ chối khi đang báo cháy | Node 1 | T14 |
| F12 | Trang "Nhật ký sự cố": tự phát hiện cháy, nhiệt tăng nhanh, lỗi cảm biến, quên tắt thiết bị, OTA lỗi, mất kết nối…; lưu và xuất CSV | Trình duyệt | N06 |

---

## Phần cứng và đấu nối

Linh kiện trong bộ kit AIoT của trường: YoloUNO + mạch mở rộng Grove, Yolo:Bit + mạch mở rộng, DHT20, cảm biến ánh sáng, LCD 16x2 I2C, mắt đọc IR và remote, quạt mini + module USB đóng ngắt, relay, servo MG90, 4 LED RGB, PIR.

### Node 1: YoloUNO

Mỗi cổng Grove mang hai chân; module dùng **dây vàng**, tức chân ghi phía sau trong nhãn (ví dụ `D4-D3` → D3).

| Module | Cổng trên mạch mở rộng | Chân | GPIO | Hằng trong `config.h` |
|---|---|---|---|---|
| DHT20 | `I2C1` | SDA/SCL | 11 / 12 | `PIN_I2C_SDA`, `PIN_I2C_SCL` |
| LCD 16x2 (I2C, 0x21) | `I2C2` | SDA/SCL | 11 / 12 | `LCD_I2C_ADDR` |
| Cảm biến ánh sáng | `A1-A0` | A0 | 1 | `PIN_LIGHT` |
| Quạt (qua USB đóng ngắt) | `D4-D3` | D3 | 6 | `PIN_FAN` |
| Relay (ổ cắm) | `D6-D5` | D5 | 8 | `PIN_OUTLET` |
| Servo MG90 (cửa sổ) | hàng G-V-S cạnh D11 | D11 | 38 | `PIN_SERVO` |
| 4 LED RGB | `D10-D9` | D9 | 18 | `PIN_RGB_LEDS` |
| Mắt đọc IR | `A3-A2` | A2 | 3 | `PIN_IR_RX` |
| Nút xác nhận | nút **BOOT** có sẵn | — | 0 | `PIN_ACK_BUTTON` |

- Không cắm gì vào cổng `A5-A4`: A4/A5 chính là bus I2C (GPIO 11/12).
- Không dùng GPIO 19, 20 (USB) và 26–32 (flash/PSRAM) của ESP32-S3. `test/static_checks.py` (S30) báo nếu cấu hình chạm các chân này.
- Servo kéo dòng lớn: nếu YoloUNO tự khởi động lại khi servo quay, cấp thêm nguồn 6–12 V vào jack DC.

### Node 2: Yolo:Bit

| Module | Cổng | GPIO | Hằng trong `config.h` |
|---|---|---|---|
| PIR | `P0` trên mạch mở rộng | 32 | `PIN_PIR` |
| Buzzer | có sẵn trên Yolo:Bit | 25 | `PIN_BUZZER` |

Số chân đối chiếu với định nghĩa board chính thức của OhStem ([`AITT-VN/ohstem_arduino_board`](https://github.com/AITT-VN/ohstem_arduino_board)). Firmware Node 2 dùng **Yolo:Bit đời ESP32** (chip USB CH340, VID:PID `1a86:7523`). Bản Yolo:Bit dùng ESP32-S3 không nạp được firmware này.

Hướng dẫn đấu nối từng bước, ảnh và cách xử lý lỗi: [`docs/huong-dan-kit.md`](docs/huong-dan-kit.md).

---

## Bắt đầu nhanh

### 1. Cài đặt

- VS Code + PlatformIO (hoặc PlatformIO Core: `pipx install platformio`).
- Python 3 cho công cụ và test (`pip install paho-mqtt pyserial`), Node.js cho test của N06, `g++` cho unit test.
- Trên Windows dùng WSL: chuyển cổng USB vào WSL bằng [`usbipd-win`](https://github.com/dorssel/usbipd-win) (`usbipd bind --busid <id> --force`, rồi `usbipd attach --wsl --busid <id> --auto-attach`).

### 2. Cấu hình

```sh
cp common/secrets.h.example common/secrets.h
```

Điền vào `common/secrets.h`:
- `WIFI_SSID`, `WIFI_PASS`: mạng **2.4 GHz**.
- `COREIOT_TOKEN`: access token của thiết bị Phong_A101 trên CoreIOT.
- `WEB_PASS`: mật khẩu trang web, ít nhất 10 ký tự. Firmware từ chối biên dịch nếu để trống, quá ngắn hoặc còn là mật khẩu mẫu.

`secrets.h` đã có trong `.gitignore`. **Không commit file này.**

Đặt `ROOM_ID` **giống nhau** ở `node1_room_controller/include/config.h` và `node2_door_sensor/include/config.h` (mặc định 101).

### 3. Build và nạp

```sh
# Node 2 (Yolo:Bit, thường là /dev/ttyUSB0)
pio run -d node2_door_sensor -t upload --upload-port /dev/ttyUSB0

# Node 1 (YoloUNO, thường là /dev/ttyACM0)
pio run -d node1_room_controller -e yolo_uno -t upload --upload-port /dev/ttyACM0

# Xem log
pio device monitor -b 115200 -p /dev/ttyACM0 --echo
```

| Env Node 1 | Dùng khi |
|---|---|
| `yolo_uno` | **Bản chính thức** để nộp và demo. Chỉ có lệnh Serial `status`, `ack` |
| `yolo_uno_test` | Bản thử nghiệm cho Chương 4: thêm `sim heat`, `sim light`, `hang <luồng>`, `reboot`. Khi giả lập, LCD và dashboard hiện nhãn `SIM` |
| `wokwi` | Chạy trong mô phỏng Wokwi (xem [`wokwi/README.md`](wokwi/README.md)); không có BLE |

Node 1 build cho flash **4 MB** của YoloUNO với bảng phân vùng `min_spiffs.csv` (hai vùng app 1,9 MB cho OTA). Lần nạp đầu sau khi đổi bảng phân vùng phải qua cáp USB.

Tắt BLE để đo riêng ESP-NOW: `PLATFORMIO_BUILD_FLAGS="-DBLE_ENABLE=0" pio run -d node1_room_controller -e yolo_uno_test -t upload …`

### 4. Kiểm tra

Gõ `status` trong monitor Node 1:

```
state=NORMAL cause=warmup_done ind=0x0 T=27.1 H=44 L=1589 motion=1 vacant=0
fan=0 outlet=1 lamp=0 curtain=0 faults=- node2 rx=9 lost=106 foreign=0 room=101
link: espnow=off ble=on (connected=1 rx=125 lost=0)
```

`faults=-` và `ble=on` nghĩa là hai node đã liên lạc được với nhau. Trang web: mở `http://smartroom.local` (hoặc IP trong dòng `Wi-Fi: …` lúc khởi động), đăng nhập `admin` / `WEB_PASS`.

### Lệnh Serial

| Lệnh | Bản | Tác dụng |
|---|---|---|
| `status` | mọi bản | Số đo, trạng thái, thiết bị, lỗi, số gói từng đường |
| `ack` | mọi bản | Xác nhận tại chỗ (như giữ nút BOOT) |
| `sim heat <0..60>` / `sim light <n>` / `sim off` | test | Giả lập nhiệt/ánh sáng. Không nhận giá trị âm |
| `hang <climate\|light\|ui\|fire\|act\|fault>` | test | Treo một luồng để thử watchdog |
| `link espnow\|ble on\|off` | Node 2 | Tắt riêng một đường để thử chuyển đường |

**Không đốt lửa thật.** Dùng `sim heat`, hoặc máy sấy tóc thổi vào DHT20 kèm đèn pin chớp trước cảm biến ánh sáng.

---

## CoreIOT

Hướng dẫn chi tiết: [`docs/coreiot-setup.md`](docs/coreiot-setup.md). Đã thử trên CoreIOT **4.3.1.9**.

| Thành phần | Cấu hình |
|---|---|
| Device profile | `KTX_Room`; thiết bị `Phong_A101` (kit) và `Phong_A102` (giả lập) |
| Dashboard | Import [`coreiot/dashboard_phong_ktx.json`](coreiot/dashboard_phong_ktx.json) (sinh bằng `coreiot/make_dashboard.py`). Sau khi import, đặt alias "Phòng" lọc theo tên `Phong_A101` để dashboard không tự quay về thiết bị đầu tiên khi tải lại |
| Rule chain | `KTX_Room`: phân loại cảnh báo → create/clear alarm; "Phòng trống quá lâu" → RPC `allOff`. Ngưỡng là server attribute `vacant_off_s` (60 s khi demo, 1800 s khi dùng thật) |
| Notification | Rule "Cảnh báo phòng KTX": alarm Fire, High temperature, Sensor fault → nhóm quản trị |
| OTA | Package title `smartroom-node1`, version khớp `FW_VERSION` trong file, checksum **SHA-256** |

**Telemetry** chính: `temperature`, `humidity`, `light`, `state`, `cause`, `fire`, `fan`, `outlet`, `lamp`, `curtain`, `faults`, `fault_names`, `motion`, `vacant_s`, `node2_online`, `espnow_online`, `ble_online`, `node2_rx`, `node2_lost`, `ble_rx`, `event`, `sim`, `rssi`.

**RPC**: `setFan`/`getFan`, `setOutlet`/`getOutlet`, `setLamp`/`getLamp`, `setCurtain`/`getCurtain`, `allOff`, `getState`. Không có RPC nào tắt được báo cháy.

**Phòng giả lập A102**:

```sh
COREIOT_TOKEN_A102=<token Phong_A102> python3 tools/sim_room.py
```

**Trang N06**:

```sh
cd n06-dashboard && python3 -m http.server 8000
# mở http://localhost:8000, đăng nhập CoreIOT, dán Device ID (nút "Copy device Id", không phải access token)
```

Tài khoản CoreIOT đăng nhập bằng Google không có mật khẩu: dán **JWT token** (Hồ sơ → Copy JWT token) vào ô "hoặc JWT token". `?demo=1` chỉ hiển thị dữ liệu mẫu, không dùng làm minh chứng.

---

## Kiểm thử

```sh
bash test/run_all.sh          # unit test, kiểm tra tĩnh, mô phỏng; cần g++, python3, node
python3 test/batch_check.py all
```

| Bộ test | Nội dung | Kết quả |
|---|---|---|
| `fire_logic` + `fire_logic_ext` | Logic phát hiện cháy: ngưỡng, xác nhận chéo, học đèn, cảm biến hỏng, khôi phục sau reset | 9 + 44 đạt |
| `app_logic` | Khóa liên động, thời gian phòng trống, RTC RAM, nhật ký, gói PIR qua hai đường | 44 đạt |
| `room_link`, `room_ble` | Gói ESP-NOW/BLE, lọc mã phòng, gói quảng bá BLE, fuzz | 19 + 16 đạt |
| `light_health` | Phòng tối không bị coi là cảm biến hỏng (V09); chỉ dính trần phía sáng 60 s mới là lỗi | 14 đạt |
| `wokwi_dht20` | Custom chip DHT20 của Wokwi với thư viện DHT20 thật | 14 đạt |
| `static_checks.py` | Bất biến an toàn và cấu hình (chân, watchdog, khóa liên động, BLE, phân vùng, sơ đồ Wokwi khớp `config.h`…) | Không lỗi; 4 mục đã biết (V11, V15, V18, V20) |
| `sim_room`, `n06`, `n06_ext` | Phòng giả lập, logic phát hiện sự cố của N06 | 19 + 35 đạt |
| `tools/test_virtual_node1.py` | Node 1 ảo với broker MQTT: cháy, khóa liên động, OTA, watchdog, chuyển đường BLE/ESP-NOW | 40/40 |

Kiểm thử trên kit (Chương 4) bằng các script trong [`test/hil/`](test/hil/): `serial_tc.py` (độ trễ báo cháy, watchdog, chất lượng liên kết), `web_tc.py` (web local, mất Internet), `coreiot_rpc_tc.py` (RPC, RuleChain). Kịch bản đo: [`docs/test-plan.md`](docs/test-plan.md).

**Node 1 ảo** (`tools/virtual_node1.py`) thay Node 1 trên MQTT khi chưa có kit. Nó chạy đúng `fire_logic.cpp` của firmware và trả lời cùng RPC, cùng quy trình OTA. Mọi bản tin có `simulated: true`.

---

## Trạng thái kiểm chứng

| Phần | Đã chạy trên kit + CoreIOT thật | Ghi chú |
|---|---|---|
| Cảm biến lên dashboard (F01, T11) | ✅ | Nhiệt độ, độ ẩm, ánh sáng cập nhật theo thời gian thực |
| Điều khiển từ dashboard (T11) | ✅ | Quạt, ổ cắm, đèn, servo cửa sổ |
| BLE Node 2 → Node 1 (T03) | ✅ | 305/305 gói (100 %); đọc được gói PIR bằng nRF Connect |
| ESP-NOW (T06) | ✅ | 100 % gói ở bản `BLE_ENABLE=0`; chỉ ~9 % khi chạy chung BLE (xem Hạn chế) |
| Webserver (T07) | ✅ | |
| RuleChain, alarm (T12) | ✅ | |
| Notification (T13) | — | Đã cấu hình, không đăng ký điểm |
| OTA (T14) | ✅ | 1.0.1 → 1.0.2 qua CoreIOT, kiểm SHA-256 |
| Nhật ký sự cố (N06) | ✅ | Đăng nhập bằng JWT, dữ liệu thật |
| Số đo Chương 4 trên kit | ⏳ | Script đã có trong `test/hil/` |
| Mô phỏng Wokwi | ⏳ | Đã build và lint; chưa chạy mô phỏng |

Dung lượng firmware (Arduino-ESP32 2.0.17, NimBLE-Arduino 1.4.3): Node 1 1 240 121 byte, 63,1 % vùng app 1,9 MB; Node 2 77,2 % vùng app 1,25 MB.

---

## Hạn chế

Tóm tắt; bản đầy đủ cho báo cáo ở [`docs/bao-cao-5.2-han-che.md`](docs/bao-cao-5.2-han-che.md), rà soát bảo mật V01–V20 ở [`docs/security-review.md`](docs/security-review.md).

- **Không có cảm biến khói/khí.** Phát hiện cháy chỉ dựa trên nhiệt và ánh sáng; DHT20 phản hồi chậm, nên đám cháy âm ỉ nhiều khói có thể không được phát hiện kịp.
- **ESP-NOW mất phần lớn gói khi chạy chung BLE.** Wi-Fi và BLE dùng chung radio; khi bật BLE, Wi-Fi phải ở modem sleep. Hệ thống vẫn đúng nhờ BLE, nhưng ESP-NOW chưa làm được vai trò dự phòng ở bản chính.
- **Liên lạc không mã hóa.** BLE, ESP-NOW (V11, V20) và MQTT cổng 1883 (V18) chưa mã hóa; web dùng HTTP Basic, chưa giới hạn số lần đăng nhập sai (V15). Lõi báo cháy không dùng dữ liệu từ Node 2.
- **"Phòng trống" chỉ dựa vào PIR.** Người ngồi yên có thể bị coi là phòng trống.
- **OTA chưa ký số, không có rollback.** Package khai báo sai phiên bản so với file làm thiết bị tải lại liên tục.
- **Demo cháy dùng giả lập** (`sim heat`, có nhãn SIM) vì lý do an toàn. Bản chính thức không có lệnh này.

---

## Cấu trúc thư mục

```
smart-room-iot/
├── common/
│   ├── room_link.h            Gói tin dùng chung cho ESP-NOW và BLE (có room_id)
│   ├── room_ble.h             UUID BLE, gói quảng bá mang ROOM_ID
│   └── secrets.h.example      Mẫu Wi-Fi, token, mật khẩu web
├── node1_room_controller/     PlatformIO, YoloUNO
│   ├── include/config.h       Chân, ngưỡng, watchdog, mã phím IR, BLE
│   └── src/
│       ├── main.cpp           Khởi động, lệnh Serial
│       ├── app.*              Dữ liệu dùng chung, nhật ký, I2C, RTC RAM, xử lý gói PIR
│       ├── fire_logic.*       Phát hiện cháy (C++ thuần, có unit test)
│       ├── fire_task.cpp      Luồng chạy fire_logic
│       ├── sensors.cpp        DHT20, cảm biến ánh sáng
│       ├── actuators.cpp      Relay, quạt, servo, LED
│       ├── ui.cpp             LCD, remote IR, nút BOOT
│       ├── watchdog.*         TWDT, watchdog mềm, quản lý lỗi
│       ├── comm.*             Wi-Fi, MQTT, RPC, OTA, ESP-NOW
│       ├── ble_link.*         BLE GATT client tới Node 2
│       └── web.*              Webserver local
├── node2_door_sensor/         PlatformIO, Yolo:Bit: PIR, buzzer, ESP-NOW, BLE GATT server
├── coreiot/                   Dashboard JSON + script sinh, hướng dẫn export
├── n06-dashboard/index.html   Trang nhật ký sự cố (N06)
├── tools/                     Node 1 ảo, phòng giả lập A102, test N06
├── wokwi/                     Mô phỏng Node 1 (sơ đồ, custom chip DHT20)
├── test/                      Unit test, kiểm tra tĩnh, script đo trên kit (hil/)
└── docs/                      Hướng dẫn kit, CoreIOT, kịch bản video, kế hoạch đo, rà soát bảo mật
```

---

## Tài liệu

| Tài liệu | Nội dung |
|---|---|
| [`docs/huong-dan-kit.md`](docs/huong-dan-kit.md) | Linh kiện, đấu nối, nạp firmware từ WSL, bảng kiểm chức năng trên kit |
| [`docs/coreiot-setup.md`](docs/coreiot-setup.md) | Device profile, dashboard, RuleChain, notification, OTA |
| [`docs/kich-ban-video.md`](docs/kich-ban-video.md) | Kịch bản quay video minh chứng theo từng mã T/N |
| [`docs/test-plan.md`](docs/test-plan.md) | Kịch bản đo cho Chương 4 |
| [`docs/bao-cao-5.2-han-che.md`](docs/bao-cao-5.2-han-che.md) | Mục 5.2 Hạn chế cho báo cáo |
| [`docs/security-review.md`](docs/security-review.md) | Rà soát lỗ hổng V01–V20 và trạng thái sửa |
| [`docs/report-notes.md`](docs/report-notes.md) | Ghi chú báo cáo: kế thừa, khai báo AI, bảng tự đánh giá |
| [`docs/fix-plan.md`](docs/fix-plan.md), [`docs/README-sua-loi.md`](docs/README-sua-loi.md) | Kế hoạch và nhật ký sửa lỗi |
| [`test/README.md`](test/README.md), [`test/TESTCASES.md`](test/TESTCASES.md) | Bộ test và danh sách test case |
| [`wokwi/README.md`](wokwi/README.md) | Mô phỏng Wokwi |

---

## Tham khảo và kế thừa

- **FireGuard-RT** (https://github.com/kanekinori123-ctrl/fire-guard-rt): kế thừa ý tưởng kiến trúc an toàn: tổng hợp nhiều cảm biến với cửa sổ xác nhận chéo, báo động chốt chỉ tắt tại chỗ, watchdog hai mức, lưu trạng thái báo động qua reset, tách lõi an toàn khỏi mạng. Mã nguồn trong repo được viết mới cho Arduino-ESP32/FreeRTOS và bộ kit của trường. Chi tiết phần kế thừa: [`docs/report-notes.md`](docs/report-notes.md).
- ThingsBoard documentation: MQTT Device API, RPC, OTA updates, Rule Engine, Notification center.
- Espressif ESP-IDF Programming Guide: ESP-NOW, Bluetooth LE (NimBLE), Task Watchdog Timer.
- OhStem: định nghĩa board YoloUNO và Yolo:Bit (`AITT-VN/ohstem_arduino_board`).
- Thư viện: PubSubClient, ArduinoJson, Adafruit NeoPixel, DHT20 (Rob Tillaart), LiquidCrystal_I2C, IRremoteESP8266, ESPAsyncWebServer, AsyncTCP, NimBLE-Arduino.

**Sử dụng công cụ AI:** theo Mục 6 của thông báo BTL, nhóm khai báo phạm vi dùng công cụ AI trong báo cáo; mẫu khai báo ở [`docs/report-notes.md`](docs/report-notes.md).
