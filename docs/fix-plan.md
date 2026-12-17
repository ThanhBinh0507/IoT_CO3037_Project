# Kế hoạch sửa lỗi — smart-room-iot (BTL IoT, HK 261)

Tài liệu này dành cho người hoặc agent tiếp tục sửa dự án. Đọc hết **Mục 0** trước khi đụng vào code.
Mỗi lỗi có: mức độ, vị trí, mô tả, hướng sửa, tiêu chí nghiệm thu. Các mục đánh dấu **[CẦN NHÓM QUYẾT]**
không được tự ý thay đổi hành vi — chỉ chuẩn bị code/cấu hình và để nhóm chọn.

---

## 0. Bối cảnh cho agent

### 0.1 Đề bài (tóm tắt từ `ThongBao_BaiTapLon_IoT.docx`)

- Nhóm ≤ 3 SV. Nền tảng **bắt buộc**: server **CoreIOT** (dựa trên ThingsBoard) + mạch **YoloUNO (ESP32-S3)**.
- Hệ thống phải có nhiều thiết bị cùng hoạt động; chọn mô hình **kết nối trực tiếp** (mỗi thiết bị lên CoreIOT,
  thông minh bằng RuleChain), **qua IoT Gateway**, hoặc **kết hợp**.
- Mỗi tính năng F0x phải ánh xạ vào mã yếu tố công nghệ T01–T15, N01–N07. Công nghệ ngoài danh sách phải mô tả ở Mục 2.5 báo cáo.
- Điểm = min(8, Σ công nghệ) + báo cáo (≤ 2) + min(1, Σ nâng cao). **Yếu tố không có minh chứng (ảnh, log, video, mã nguồn) không được tính**; làm một phần thì chấm một phần.
- Nộp: báo cáo PDF theo mẫu (`BaoCaoMau_BaiTapLon_IoT.docx`), GitHub có README và **lịch sử commit thể hiện công việc từng thành viên**, video demo 5–10 phút.
- Báo cáo phải có ≥ 5 tài liệu tham khảo chất lượng, bảng tự đánh giá, bảng phân công; phải **ghi rõ phạm vi dùng công cụ AI** và phần kế thừa từ dự án khác.

Bảng yếu tố liên quan tới dự án này:

| Mã | Yếu tố | Điểm | Dự án đăng ký? |
|---|---|---|---|
| T03 | Cảm biến kết nối BLE với thiết bị khác | 1.5 | Có (thêm 04/12/2026) |
| T06 | ESP-NOW | 1.5 | Có |
| T07 | Webserver trên thiết bị (tự hiện thực) | 1.0 | Có |
| T11 | Template, dashboard, giám sát + điều khiển từ xa | 1.0 | Có (rủi ro) |
| T12 | RuleChain | 1.0 | Có |
| T13 | Notification khi vượt ngưỡng | 0.5 | Không (đã cấu hình, không đăng ký điểm) |
| T14 | OTA firmware | 2.0 | Có (rủi ro, có lỗi) |
| N06 | Dashboard thiết kế riêng, detect + record sự kiện | 1.0 (cộng) | Dự phòng |

Tổng đăng ký 8/8: T03 1.5 + T06 1.5 + T07 1.0 + T11 1.0 + T12 1.0 + T14 2.0. Không còn biên an toàn: yếu tố nào bị chấm một phần là tụt điểm. (Ban đầu 7.0/8 khi chưa có T03 và còn tính T13.)

### 0.2 Kiến trúc hiện tại

- **Node 1** (`node1_room_controller/`, YoloUNO ESP32-S3, PlatformIO + Arduino-ESP32 2.0.17 / ESP-IDF 4.4):
  DHT20 + LCD 16x2 chung bus I2C, cảm biến ánh sáng ADC, mắt IR, quạt, relay ổ cắm, servo cửa sổ, 4 LED WS2812.
  MQTT tới CoreIOT, webserver local, OTA, ESP-NOW.
- **Node 2** (`node2_door_sensor/`, Yolo:Bit ESP32): PIR ở cửa, gửi broadcast ESP-NOW mỗi 1 s, nhận trạng thái phòng để kêu/nháy khi cháy.
  Không vào Wi-Fi, chỉ dò kênh của router.
- **Luồng FreeRTOS trên Node 1** (xem `src/watchdog.cpp`, bảng `SPECS`):
  core 1 = lõi an toàn (`fault` 7, `act` 6, `fire` 5, `climate` 3, `light` 3, `ui` 2); core 0 = `comm` (ưu tiên 1).
- Logic phát hiện cháy: `src/fire_logic.{h,cpp}` là C++ thuần, có unit test `test/fire_logic_test.cpp`.
- Thiết lập CoreIOT: `docs/coreiot-setup.md`. Kịch bản đo đạc: `docs/test-plan.md`.

### 0.3 Ràng buộc bắt buộc khi sửa

1. **Không phá các bất biến an toàn**:
   - Không có RPC/web/RuleChain nào tắt được báo cháy. Chỉ remote IR, nút BOOT, lệnh Serial `ack` mới xác nhận được.
   - Khi `FS_FIRE`: mọi lệnh bật thiết bị bị từ chối với lỗi `fire_alarm_lock`; `allOff` vẫn được chấp nhận.
   - Lõi an toàn (core 1) **không bao giờ chờ mạng**. Mọi thứ liên quan mạng/OTA chỉ chạy trong `comm_task` (core 0).
   - Trạng thái FIRE phải được khôi phục sau reset (RTC RAM, `g_persist`).
   - Không cập nhật OTA khi đang FIRE.
2. Sửa `fire_logic.*` thì phải chạy lại unit test và test phải pass:
   ```sh
   cd test
   g++ -std=c++17 -I../node1_room_controller/src fire_logic_test.cpp \
       ../node1_room_controller/src/fire_logic.cpp -o fire_logic_test && ./fire_logic_test
   ```
   Hiện tại: 9/9 kịch bản pass.
3. Firmware build bằng PlatformIO: `pio run -d node1_room_controller` và `pio run -d node2_door_sensor`.
   Cần tạo `common/secrets.h` từ `common/secrets.h.example` thì mới build được. **Không commit `secrets.h`** (đã có trong `.gitignore`).
4. Giữ phong cách code hiện có: chú thích tiếng Việt, `event_log()` cho sự kiện, `DATA_LOCK()/DATA_UNLOCK()` khi đụng dữ liệu dùng chung.
5. Agent **không có phần cứng**: không được khẳng định "đã chạy trên kit". Ghi rõ phần nào chỉ mới build/unit test.
6. Mỗi thay đổi hành vi phải cập nhật tài liệu tương ứng (`README.md`, `docs/coreiot-setup.md`, `docs/test-plan.md`).

---

## 1. Lỗi trong mã nguồn

### B1. OTA dự phòng (`otaUrl`) luôn báo FAILED — **Cao**

- **Vị trí:** `node1_room_controller/src/comm.cpp` dòng ~189 (`ota_version = "url";`), dòng ~246–253 (`mqtt_connected()`).
- **Mô tả:** RPC `otaUrl` lưu `ota_target = "url"`. Sau khi khởi động lại, `mqtt_connected()` so `"url"` với `FW_VERSION` → không bằng
  → gửi `fw_state = FAILED`, `fw_error = "boot vao phien ban cu"`, dù firmware mới đã chạy.
- **Hướng sửa:**
  - Bắt buộc tham số version: `{"url": "...", "version": "1.0.1"}`. Thiếu `version` thì trả `{"ok": false, "error": "missing_version"}`.
  - Gán `ota_version = version` thay vì `"url"`.
  - Cập nhật bảng RPC trong `docs/coreiot-setup.md` (mục 1 và mục 5 "Dự phòng").
- **Nghiệm thu:** gửi `otaUrl` với `version` = `FW_VERSION` của file mới → sau reboot telemetry có `fw_state = UPDATED`, `current_fw_version` đúng.

### B2. Báo `VERIFIED` mà không kiểm tra checksum — **Cao** (T14 = 2 điểm, dễ bị hỏi khi vấn đáp)

- **Vị trí:** `comm.cpp`, `do_ota()` (khoảng dòng 262–304); `handle_attrs()` (khoảng dòng 202–217).
- **Mô tả:** Firmware yêu cầu `fw_checksum`, `fw_checksum_algorithm`, `fw_size` (dòng ~257) nhưng không dùng.
  Sau `httpUpdate.update()` thì gửi liền DOWNLOADED → VERIFIED → UPDATING, không xác minh gì.
- **Hướng sửa:**
  1. Trong `handle_attrs()`, đọc và lưu `fw_size`, `fw_checksum`, `fw_checksum_algorithm` (biến static như `ota_url`).
  2. Thay `httpUpdate` bằng tải thủ công: `HTTPClient` + `Update.begin(size)` + `Update.write()` theo chunk,
     đồng thời băm SHA-256 bằng `mbedtls_sha256_*` (`#include <mbedtls/sha256.h>`).
  3. Sau khi tải xong: gửi `DOWNLOADED`; so hash (hex, không phân biệt hoa thường) với `fw_checksum`.
     - Khớp → gửi `VERIFIED`, `Update.end(true)`, gửi `UPDATING`, lưu `ota_pending`, reboot.
     - Không khớp → `Update.abort()`, gửi `FAILED` với `fw_error = "checksum_mismatch"`, **không reboot**.
  4. Thuật toán khác SHA256 (vd MD5, CRC32): hoặc hỗ trợ thêm MD5 (`Update.setMD5()`), hoặc trả FAILED `unsupported_checksum`.
     Ghi rõ trong `coreiot-setup.md` là phải chọn SHA-256 khi tạo package.
  5. Với OTA dự phòng `otaUrl`: cho phép tham số tùy chọn `sha256`; không có thì bỏ bước xác minh nhưng **không gửi `VERIFIED`**.
  6. Gọi `mqtt.loop()` định kỳ trong vòng tải để không rớt kết nối MQTT (download có thể mất vài chục giây).
- **Nghiệm thu:** (a) package đúng → UPDATED; (b) sửa tay `fw_checksum` sai trên CoreIOT (hoặc giả lập) → FAILED `checksum_mismatch`, thiết bị vẫn chạy bản cũ.
  Bổ sung kịch bản (b) vào TC7 của `docs/test-plan.md`.

### B3. Lộ access token trong nhật ký sự kiện — **Cao** (bảo mật)

- **Vị trí:** `comm.cpp` dòng ~274: `event_log("OTA: tải %s", ota_url.c_str());`
- **Mô tả:** `ota_url` chứa `COREIOT_TOKEN`. Nhật ký được (1) in ra Serial, (2) gửi lên CoreIOT dạng telemetry `event`,
  (3) hiển thị trên trang web local không có đăng nhập.
- **Hướng sửa:** log `title`/`version` (hoặc host) thay cho URL đầy đủ, ví dụ `event_log("OTA: tải %s %s", FW_TITLE, ota_version.c_str());`.
  Rà lại toàn bộ `event_log`/`Serial.printf` để chắc không chỗ nào in token.
- **Nghiệm thu:** `grep -rn "COREIOT_TOKEN"` chỉ còn ở chỗ tạo URL và `mqtt.connect`; không có trong chuỗi log.

### B4. URL tải firmware từ CoreIOT cố định `http://` — **Trung bình**

- **Vị trí:** `comm.cpp` dòng ~212.
- **Mô tả:** Nếu `app.coreiot.io` chuyển hướng HTTP → HTTPS, nhánh `WiFiClient` (không TLS) sẽ không đi theo được → OTA lỗi.
  Chưa ai thử trên server thật.
- **Hướng sửa:** thêm `#define COREIOT_FW_BASE "https://app.coreiot.io"` (hoặc `http://...`) vào `secrets.h.example`,
  dựng URL từ macro này; nhánh https dùng `WiFiClientSecure` (`setInsecure()` chấp nhận được cho BTL, ghi vào phần hạn chế).
- **Nghiệm thu:** cấu hình được cả hai scheme; ghi lại scheme nào chạy thật vào `coreiot-setup.md`.

### B5. Thông báo "boot vào phiên bản cũ" / rollback là khẳng định sai — **Trung bình**

- **Vị trí:** `comm.cpp` dòng ~246–253.
- **Mô tả:** Arduino-ESP32 2.0.x không bật `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`, nên firmware mới bị crash sẽ không tự quay về bản cũ.
  Không được trình bày như có rollback.
- **Hướng sửa (chọn một):**
  - (Đơn giản, khuyên dùng) Giữ kiểm tra version sau boot, đổi lỗi thành `"version_mismatch_after_boot"`; trong báo cáo ghi rõ là **không có rollback tự động** (hạn chế).
  - (Nâng cao) Rollback thủ công: lưu nhãn phân vùng đang chạy trước OTA vào `g_persist`; ở bản mới đếm số lần boot thất bại
    (`boot_count` + reset reason panic/WDT trong 60 s đầu), quá 3 lần thì `esp_ota_set_boot_partition(<phân vùng cũ>)` rồi reboot.
- **Nghiệm thu:** không còn chuỗi/tài liệu nào ngụ ý có rollback nếu chưa làm phương án nâng cao.

### B6. Webserver không xác thực, đổi trạng thái bằng GET — **Trung bình** (bảo mật, T07)

- **Vị trí:** `node1_room_controller/src/web.cpp` (`web_init()`, `api_set()`, JS trong `PAGE`).
- **Mô tả:** Ai trong cùng Wi-Fi (KTX dùng chung) cũng bật/tắt ổ cắm được; `GET /api/set?dev=...` cũng dễ bị kích hoạt qua link (CSRF).
- **Hướng sửa:**
  - Thêm `#define WEB_PASS "..."` vào `secrets.h.example`; dùng `server.authenticate("admin", WEB_PASS)` / `requestAuthentication()`
    cho `/`, `/api/state`, `/api/set`.
  - Đổi `/api/set` sang `HTTP_POST` (`server.on("/api/set", HTTP_POST, api_set)`), JS dùng `fetch(..., {method: "POST"})`.
- **Nghiệm thu:** mở trang không có mật khẩu → 401; GET `/api/set` → 405/404; điều khiển qua giao diện vẫn chạy.

### B7. Ghi `g_persist` từ nhiều luồng không khóa — **Thấp**

- **Vị trí:** `fire_task.cpp` dòng ~55–57, `comm.cpp` (`mqtt_connected()`, `do_ota()`), `app.cpp` (`persist_save()`).
- **Mô tả:** `fire` (core 1) và `comm` (core 0) cùng ghi `g_persist` rồi tính lại checksum → có thể ghi đè lẫn nhau, checksum sai
  → lần boot sau `persist_load()` reset về WARMUP, **mất trạng thái FIRE**.
- **Hướng sửa:** bọc mọi chỗ sửa `g_persist` + `persist_save()` trong `DATA_LOCK()/DATA_UNLOCK()`, hoặc thêm hàm
  `persist_update(void (*fn)(Persist&))` tự khóa.
- **Nghiệm thu:** không còn chỗ nào ghi `g_persist.` ngoài vùng khóa (grep).

### B8. Nguồn của `allOff` luôn ghi là "RuleChain" — **Thấp**

- **Vị trí:** `comm.cpp` dòng ~184.
- **Mô tả:** Gọi `allOff` từ dashboard hay RPC debug cũng hiện "RuleChain: tắt toàn bộ thiết bị" → nhật ký và minh chứng TC6 sai lệch.
- **Hướng sửa:** đọc `params.source` (RuleChain gửi `{"source":"rulechain"}` trong node *Script transformation*), mặc định `"CoreIOT"`.
  Cập nhật script ở `docs/coreiot-setup.md` mục 3.1.

### B9. Kích thước firmware so với phân vùng OTA — **Thấp, cần kiểm tra**

- **Vị trí:** `node1_room_controller/platformio.ini` dòng 5 và 8.
- **Mô tả:** `default.csv` cho mỗi vùng app khoảng 1.25 MB. Wi-Fi + ESP-NOW + WebServer + mDNS + IR + HTTPS + mbedTLS có thể sát hoặc vượt.
  Board đang là `esp32-s3-devkitc-1`, chưa chắc khớp dung lượng flash / USB-CDC của YoloUNO.
- **Hướng sửa:** build và đọc dòng `Flash: [...]`. Trên ~85 % thì đổi sang `min_spiffs.csv` (vẫn có 2 vùng app, mỗi vùng ~1.9 MB).
  Xác nhận dung lượng flash thật của YoloUNO (tài liệu môn học) và đặt `board_upload.flash_size` cho đúng.
- **Nghiệm thu:** build thành công, dùng < 85 % vùng app; ghi số liệu vào README.

---

## 2. Vấn đề phần cứng / chưa chạy thật — **Cao** (không có video thì không có điểm)

### H1. Số chân, mã phím IR, địa chỉ LCD đều là giá trị đoán

- **Vị trí:** `node1_room_controller/include/config.h`, `node2_door_sensor/include/config.h`.
- **Việc cần làm (người có kit):** đối chiếu sơ đồ chân YoloUNO / Yolo:Bit / mạch mở rộng; đọc log quét I2C lúc khởi động để điền `LCD_I2C_ADDR`;
  bấm từng phím remote, đọc `IR code: 0x...` để điền `IR_KEY_*`; đặt `PIN_BUZZER`/`PIN_ALARM_LED` của Node 2 (đang `-1` nên F04 "buzzer ở cửa" chưa chạy).
- Sau đó xóa chú thích "giá trị đề xuất" trong README và `config.h`.
- **Agent:** không tự đoán số chân. Chỉ cập nhật khi người dùng cung cấp.

### H2. Node 2 dùng Yolo:Bit (ESP32), không phải YoloUNO (ESP32-S3) — **[CẦN NHÓM QUYẾT]**

- Đề ghi YoloUNO là nền tảng bắt buộc. Phương án: (a) hỏi thầy, nếu được thì giải thích lý do trong báo cáo;
  (b) chuyển Node 2 sang YoloUNO thứ hai: đổi `board = esp32-s3-devkitc-1` trong `node2_door_sensor/platformio.ini`, đổi `PIN_PIR`.
  Code ESP-NOW đã tương thích cả ESP-IDF 4/5, không phải sửa logic.

---

## 3. Vấn đề thiết kế (dễ bị hỏi khi vấn đáp)

### D1. Một PIR ở cửa không xác định được "phòng trống" — **Cao**

- **Vị trí liên quan:** `node2_door_sensor/src/main.cpp`, `app.cpp` (`vacant_seconds()`), RuleChain mục 3.1 trong `coreiot-setup.md`.
- **Mô tả:** PIR ở cửa chỉ thấy người đi ngang cửa. Người ngồi học yên hay đang ngủ → `vacant_s` vẫn tăng → RuleChain gửi `allOff`, **tắt quạt của người trong phòng**.
- **Hướng sửa [CẦN NHÓM QUYẾT]:**
  - (a) Ít tốn công nhất: đặt PIR **quét cả phòng** (góc trần), đổi tên vai trò Node 2 thành "cảm biến hiện diện"; tăng `vacant_off_s` mặc định (vd 1800 s).
  - (b) Tốt hơn: thêm công tắc từ ở cửa (reed switch) vào Node 2, gửi kèm trạng thái cửa trong `room_link_msg_t`
    (dùng trường `flags`, **tăng `ROOM_LINK_VERSION` lên 2** và cập nhật cả hai node).
    Logic: phòng "có người" từ lúc có chuyển động sau khi cửa đóng; chỉ "trống" khi cửa vừa mở-đóng **và** sau đó không có chuyển động trong N phút.
  - Dù chọn phương án nào: cập nhật F02/F09 trong README, mục 3.1 `coreiot-setup.md`, và TC6 `test-plan.md`.

### D2. Mở cửa sổ khi có cháy — **[CẦN NHÓM QUYẾT]**

- **Vị trí:** `node1_room_controller/src/actuators.cpp` dòng ~60 (`uint8_t curtain = fire ? 100 : w.curtain;`),
  `comm.cpp` `build_state_json()` (`d["curtain"] = s.state == FS_FIRE ? 100 : o.curtain;`), chú thích bảng đầu `actuators.cpp`, README F04, chuỗi trên trang web.
- **Mô tả:** Mở cửa sổ cấp thêm oxy cho đám cháy; hướng dẫn an toàn thường khuyên đóng cửa để làm chậm cháy lan. Đây là lựa chọn gây tranh cãi.
- **Hướng sửa:** thêm `#define FIRE_WINDOW_PCT 100` vào `config.h` (100 = mở, 0 = đóng, -1 = giữ nguyên), dùng macro ở cả hai chỗ trên.
  **Giữ giá trị hiện tại (100) cho tới khi nhóm quyết.** Dù chọn gì, báo cáo phải có lập luận kèm trích dẫn.

### D3. "Phản ứng trong vòng một giây" gây hiểu nhầm — **Trung bình** (chỉ sửa tài liệu)

- **Vị trí:** câu mở đầu `README.md`.
- **Mô tả:** 1 s là tính từ lúc cảm biến *đọc được* ngưỡng, không phải từ lúc bắt đầu cháy. DHT20 phản hồi nhiệt chậm, không có cảm biến khói, cảm biến ánh sáng dễ báo nhầm.
- **Hướng sửa:** viết lại thành "ngắt điện trong ≤ 100 ms sau khi phát hiện (nhiệt ≥ 50 °C hoặc xác nhận chéo)"; thêm mục "Giới hạn" nêu ba điểm trên.

### D4. Ghi sai mô hình kết nối — **Trung bình** (chỉ sửa tài liệu)

- **Vị trí:** `README.md` đoạn "Mô hình kết nối".
- **Mô tả:** Node 2 không lên CoreIOT mà đi qua Node 1, nên không phải mô hình "trực tiếp" theo định nghĩa của đề.
- **Hướng sửa:** đổi thành **"kết hợp"**: Node 1 kết nối trực tiếp CoreIOT, tính năng thông minh bằng RuleChain; Node 2 nối Node 1 qua ESP-NOW,
  Node 1 đóng vai trạm chuyển tiếp (không phải IoT Gateway T08 vì không chạy trên PC/Raspberry Pi).
  (Tùy chọn nâng cao, **không làm nếu chưa được yêu cầu**: dùng ThingsBoard Gateway MQTT API `v1/gateway/connect` + `v1/gateway/telemetry` để Node 2 hiện thành device riêng trên CoreIOT.)

### D5. Tính năng cốt lõi không ra điểm — **Thấp** (chỉ ảnh hưởng báo cáo)

- F03 (phát hiện cháy), F04 (khóa liên động), F05 (watchdog) đều không có mã T/N. Báo cáo nên trình bày ở Mục 2.5 "Công nghệ mới"
  (FreeRTOS đa lõi, Task Watchdog, RTC RAM) để được tính vào điểm báo cáo.

---

## 4. Thiếu minh chứng để chấm điểm

### E1. T11 chưa chứng minh được phần "template" — **Cao**

- **Mô tả:** CoreIOT mới có một device `Phong-A101`, nên chưa thể hiện được "một dashboard dùng cho nhiều phòng".
- **Hướng sửa:**
  - Tạo device thứ hai `Phong-A102` cùng profile `KTX-Room`.
  - Thêm script `tools/sim_room.py` (Python, `paho-mqtt`) đăng nhập bằng token của A102, gửi telemetry cùng khóa với Node 1
    (`temperature`, `humidity`, `light`, `state`, `fan`, `outlet`, `lamp`, `curtain`, `vacant_s`...) mỗi 5 s và trả lời RPC `setFan`/`getFan`/...
    Token đọc từ biến môi trường, **không hard-code**.
  - Dashboard dùng entity alias + entity selector để đổi A101 ↔ A102. Ghi các bước vào `coreiot-setup.md` mục 2; thêm kịch bản vào `test-plan.md`.
  - Nhóm nên hỏi thầy "template" trong T11 có ý chỉ solution template của CoreIOT hay không.

### E2. Chưa có file export cấu hình CoreIOT — **Trung bình**

- Tạo thư mục `coreiot/` chứa `rulechain_ktx_room.json`, `dashboard_phong_ktx.json`, `device_profile_ktx_room.json` (export từ giao diện CoreIOT).
  Xóa token/ID nhạy cảm nếu có. Liên kết từ README và `coreiot-setup.md`.

### E3. N06 nên làm luôn, không để dự phòng — **Trung bình**

- Đã có sẵn telemetry `event`, alarm và nhật ký 32 bản ghi. Phương án gợi ý: trang HTML riêng (hoặc custom widget trên CoreIOT)
  hiển thị dòng thời gian sự kiện, lọc theo loại (cháy, lỗi cảm biến, OTA, RuleChain), tự đánh dấu sự kiện bất thường. Phải "detect" và "record".
- Chỉ bắt đầu sau khi xong B1–B3 và E1.

---

## 5. Yêu cầu nộp bài (không phải code, nhưng ảnh hưởng điểm)

| Mã | Việc | Ghi chú |
|---|---|---|
| S1 | Đưa lên GitHub với **lịch sử commit thật của từng thành viên** | Hiện không có `.git`, mọi file có mtime trong khoảng 14 phút. Mỗi người commit phần mình phụ trách. |
| S2 | Ghi phạm vi dùng công cụ AI trong báo cáo | README mới có một dòng chú thích ẩn. |
| S3 | Ghi rõ phần kế thừa FireGuard-RT và phần nhóm tự phát triển | Theo Mục 2 và Mục 6 của đề. |
| S4 | ≥ 5 tài liệu tham khảo chất lượng | Thêm số liệu thống kê cháy nhà ở/KTX, 2–4 sản phẩm hoặc nghiên cứu tương tự cho Mục 1.2. |
| S5 | Mỗi thành viên giải thích được phần mình làm | Watchdog, OTA, RuleChain là chỗ dễ bị hỏi sâu. |
| S6 | Bảng tự đánh giá có minh chứng (mốc thời gian video, ảnh, link code) cho từng mã | Yếu tố không có minh chứng = 0 điểm. |

---

## 6. Thứ tự thực hiện đề xuất

1. **B3** (lộ token) → **B1** → **B2** → **B4** → **B5** — cụm OTA, bảo vệ 2 điểm T14.
2. **B7**, **B8**, **B6** — sửa nhỏ, rủi ro thấp.
3. **D3**, **D4** — chỉ sửa tài liệu.
4. **E1**, **E2** — minh chứng T11, T12.
5. **B9** + **H1** — cần người có kit để build/nạp.
6. **D1**, **D2**, **H2** — chờ nhóm quyết.
7. **E3** (N06), các mục S1–S6.

Sau mỗi cụm: chạy unit test (Mục 0.3), `pio run` cho cả hai node nếu môi trường có PlatformIO, cập nhật tài liệu liên quan,
và ghi vào cuối file này mục nào đã xong / chưa kiểm chứng trên phần cứng.

## 7. Nhật ký thực hiện

| Ngày | Mục | Trạng thái | Kiểm chứng (unit test / build / phần cứng) |
|---|---|---|---|
| 2026-11-16 | B3 | Xong. Log OTA chỉ ghi tên + phiên bản; `COREIOT_TOKEN` chỉ còn ở chỗ tạo URL và `mqtt.connect` | grep; build |
| 2026-11-16 | B1 | Xong. `otaUrl` bắt buộc `version` (thiếu → `missing_version`), tùy chọn `sha256` | build; chưa chạy kit |
| 2026-11-16 | B2 | Xong. Tải thủ công `HTTPClient` + `Update` theo khối 2 KB, băm SHA-256/MD5 bằng mbedTLS; sai → `checksum_mismatch`, hủy, không reboot; `otaUrl` không có `sha256` thì không gửi VERIFIED; `mqtt.loop()` + nhịp ESP-NOW trong lúc tải; báo cháy giữa chừng thì hủy và thử lại sau | build; chưa chạy kit, chưa thử với CoreIOT |
| 2026-11-16 | B4 | Xong. `COREIOT_FW_BASE` trong `secrets.h.example`, https dùng `setInsecure()`. Scheme chạy thật: chưa biết, chỗ ghi ở `coreiot-setup.md` mục 5 | build |
| 2026-11-16 | B5 | Xong, phương án đơn giản: `version_mismatch_after_boot`, tài liệu ghi rõ không có rollback | grep |
| 2026-11-16 | B7 | Xong. `persist_update()` khóa + tính checksum; `persist_get()` để đọc | grep; build |
| 2026-11-16 | B8 | Xong. `allOff` đọc `params.source`; script RuleChain gửi `source: "rulechain"` | build |
| 2026-11-16 | B6 | Xong. HTTP Basic (`WEB_USER`/`WEB_PASS`, thiếu thì lỗi biên dịch), `/api/set` chỉ POST + header `X-Room-Req` (chống CSRF) | build; giao diện render bằng trình duyệt headless với dữ liệu giả; chưa chạy kit |
| 2026-11-16 | B9 | Kiểm tra: Node 1 dùng 77.5 % vùng app (< 85 %), giữ `default.csv`. Dung lượng flash thật của YoloUNO chưa xác nhận | build (arduino-cli, Arduino-ESP32 2.0.17; môi trường không có PlatformIO) |
| 2026-11-16 | D2 | Chuẩn bị: `FIRE_WINDOW_PCT` (giữ 100), dùng ở actuators, telemetry, log, trang web | build. **Chờ nhóm quyết** |
| 2026-11-16 | D3, D4 | Xong (tài liệu): câu mở đầu, mục Giới hạn, mô hình "kết hợp" | — |
| 2026-11-16 | E1 | Xong. `tools/sim_room.py` (token từ biến môi trường), các bước trong `coreiot-setup.md` mục 2, TC11 | chạy với broker mosquitto cục bộ; chưa thử CoreIOT |
| 2026-11-16 | E2 | Một phần: tạo `coreiot/README.md` hướng dẫn export; file JSON phải export từ giao diện CoreIOT | — |
| 2026-11-16 | E3 | Xong phần mã: `n06-dashboard/index.html` (đăng nhập REST, phát hiện 10 loại sự cố, lưu localStorage, ghi `incident` lên CoreIOT tùy chọn, CSV, `?demo=1`), TC12 | `tools/test_n06.js` pass; render headless sáng/tối, desktop/mobile; chưa thử CoreIOT (CORS) |
| 2026-11-16 | S2, S3, S4, S6, S1, D5 | Chuẩn bị nội dung trong `docs/report-notes.md`; S4 nhóm tự tìm tài liệu | — |
| | H1 | Chưa làm: cần người có kit cung cấp chân, mã IR, địa chỉ LCD | — |
| | D1, H2 | **Chờ nhóm quyết**; đã ghi vào mục Giới hạn của README | — |

| 2026-11-16 | Kiểm thử phần mềm (máy nhóm, WSL Ubuntu) | Bước 1–5 đạt: unit test, build PlatformIO (Node 1 Flash 78.5 %, Node 2 56.0 %), giao diện N06, MQTT/RPC với `sim_room.py`. Phát hiện và sửa lỗi N06 nhân bản sự cố (demo theo giờ hiện tại; sự cố offline theo phút) | Ảnh terminal; `test_n06.js` thêm test |
| 2026-11-16 | Node 1 ảo | Xong: `tools/virtual_node1.py` dùng `fire_logic.cpp` thật qua ctypes; `tools/test_virtual_node1.py` 33/33 với broker cục bộ | Chưa thử với CoreIOT |

| 2026-11-18 | Đợt 1 bảo mật (V03, V08, V12, V13, V14, V16, V17) | Đã sửa, xem `docs/security-review.md`. Thêm env `yolo_uno_test`, `utf8_util.h`, `test/utf8_util_test.cpp`; Node 1 ảo có `--enable-ota-url`, cờ `sim` | Biên dịch 3 cấu hình; `fire_logic` 9/9; `utf8_util_test` đạt; `test_virtual_node1.py` đạt. Chưa chạy bộ `test/` của nhóm |

| 2026-12-04 | T03 BLE (thêm mã), V20 | Node 2 là GATT server, Node 1 là GATT client; gói PRESENCE đi song song ESP-NOW và BLE, xử lý chung bằng `presence_rx()`; trạng thái phòng ghi ngược qua BLE. Node 1 build cho flash 4 MB, bảng phân vùng `min_spiffs.csv`. Buzzer Node 2 dùng GPIO 25 có sẵn. Thêm `common/room_ble.h`, `ble_link.cpp`, `test/host/room_ble_test.cpp`, S38, S39, `docs/huong-dan-kit.md` | `run_all.sh` không FAIL (app_logic 44, room_ble 16, static 56); `test_virtual_node1.py` 40/40; biên dịch Node 1 (3 env) và Node 2 với NimBLE-Arduino 1.4.3. Chưa chạy trên kit |

| 2026-12-16 | V09 | `light_health.h`: phòng tối là số đo hợp lệ; chỉ dính trần phía sáng 60 s mới là lỗi cảm biến ánh sáng. Node 1 ảo, S21, `serial_tc.py` cập nhật theo. Đồng bộ chân Node 1 với kit thực tế (relay GPIO 8, servo 38, LED 18, IR 3) trong `config.h`, sơ đồ Wokwi, README, hướng dẫn kit | `light_health` 14/14; `run_all.sh` không FAIL; `test_virtual_node1.py` đạt; biên dịch 3 env Node 1 + Node 2. Chưa đo trên kit |
Unit test sau cụm sửa: `fire_logic` 9/9 pass (không đổi `fire_logic.*`).
