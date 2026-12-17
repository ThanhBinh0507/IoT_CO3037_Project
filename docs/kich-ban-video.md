# Kịch bản quay video demo (minh chứng Bảng A, Bảng B)

Theo mẫu báo cáo, mỗi dòng của **Bảng A** (T01–T15) và **Bảng B** (N01–N07) cần minh chứng ở cột cuối: *thời điểm trong video demo, hình ảnh, đường dẫn mã nguồn*. Yếu tố không có minh chứng sẽ không được tính điểm.

Cách làm: quay **một video tổng hợp**, chia đoạn theo mã yếu tố, rồi đăng YouTube ở chế độ *Không công khai*. Trong bảng, mỗi dòng ghi link có mốc thời gian, ví dụ `https://youtu.be/<id>?t=135` (giây 135 = 2:15).

Có thể quay từng đoạn riêng rồi ghép lại sau. Đoạn T06 nên quay riêng vì cần nạp một bản firmware khác.

---

## 0. Chuẩn bị chung (làm một lần trước khi quay)

### 0.1. Phần mềm quay
1. Cài **OBS Studio** (obsproject.com).
2. Tạo một Scene, thêm hai nguồn:
   - **Display Capture**: màn hình laptop.
   - **Camera điện thoại quay kit**: dùng app *DroidCam* hoặc *Iriun Webcam* trên điện thoại, thêm vào OBS bằng **Video Capture Device**. Đặt khung camera ở góc dưới phải, chiếm khoảng 1/3 màn hình.
3. Settings → Output: định dạng **mp4**. Settings → Video: **1920x1080, 30 fps**.
4. Quay thử 10 giây, xem lại: chữ trong terminal phải đọc được và kit phải rõ.

Thầy cần thấy **thao tác trên màn hình gây ra thay đổi thật trên kit**, nên kit và màn hình phải nằm chung khung hình trong mọi đoạn.

### 0.2. Sắp xếp màn hình
- **Trái:** VS Code với 2 terminal WSL. Một terminal mở monitor Node 1, một terminal mở monitor Node 2. Phóng to cỡ chữ terminal bằng Ctrl và dấu +.
- **Phải:** trình duyệt với các tab đã đăng nhập sẵn:
  1. Dashboard **Phòng KTX** (alias đã cố định vào Phong_A101)
  2. **Alarms**
  3. **Devices → Phong_A101 → Latest telemetry**
  4. **Rule chains → KTX_Room**
  5. **Advanced features → OTA updates**
  6. `http://smartroom.local` (web của Node 1)

### 0.3. Kiểm tra kit trước khi quay
```sh
pkill -f virtual_node1.py; pkill -f sim_room.py            # tắt Node 1 ảo nếu còn chạy
ls /dev/ttyACM* /dev/ttyUSB*                               # xem tên cổng
pio device monitor -b 115200 -p /dev/ttyACM0 --echo        # Node 1
pio device monitor -b 115200 -p /dev/ttyUSB0 --echo        # Node 2 (terminal thứ hai)
```
Gõ `status` trong monitor Node 1. Phải thấy `faults=-` và `link: … ble=on (connected=1 …)`, và **không** còn dòng `MQTT lỗi kết nối`.

### 0.4. Dọn CoreIOT
- Gỡ package OTA 1.0.1 cũ khỏi Phong_A101 và profile KTX_Room. Xóa package đó trong mục OTA updates.
- Trên trang Alarms, xóa (Clear) các alarm cũ để video bắt đầu từ một danh sách trống.
- Kiểm tra server attribute `vacant_off_s = 60` trên Phong_A101 (Attributes → Server attributes). Giá trị 60 s chỉ dùng cho video; khi dùng thật là 1800.

### 0.5. Chỉnh PIR (cần cho đoạn T12)
Úp PIR xuống bàn 1 phút. Monitor Node 2 không được in `PIR: có chuyển động` liên tục. Nếu vẫn in, vặn biến trở **Time** trên module PIR lên khoảng 5 s, vặn biến trở **Sensitivity** xuống thấp hơn, rồi thử lại.

---

## Đoạn 1. Giới thiệu (khoảng 45 s)

**Quay:**
1. Camera lướt qua kit: YoloUNO (Node 1) với DHT20, cảm biến ánh sáng, LCD, quạt, relay, servo, LED RGB; Yolo:Bit (Node 2) với PIR.
2. Màn hình: dashboard Phòng KTX đang chạy.

**Nói:** "Đề tài phòng KTX thông minh. Node 1 là YoloUNO điều khiển phòng và phát hiện cháy. Node 2 là Yolo:Bit đặt ở cửa, có PIR, nói chuyện với Node 1 qua BLE và ESP-NOW. Dữ liệu lên CoreIOT."

**Ảnh cho báo cáo:** chụp kit từ trên xuống (Hình 3.1 trong mục 3.1).

---

## Đoạn 2. T03: Cảm biến dùng kết nối BLE (khoảng 1 phút 15 s)

**Firmware:** bản thường (có BLE).

**Quay:**
1. Hiện chữ "T03 – BLE" trên màn hình (trong OBS: Add → Text).
2. Monitor Node 2: chỉ vào dòng `BLE: quảng bá KTX-N2-101` (nhấn RESET Node 2 trước khi quay nếu dòng này đã trôi mất).
3. Monitor Node 1: gõ `status`, chỉ vào dòng `link: espnow=… ble=on (connected=1 rx=… lost=0)`.
4. Đứng ngoài tầm PIR 10 s, sau đó đi qua trước PIR.
   - Node 2 in `PIR: có chuyển động`.
   - Gõ `status` ở Node 1: ra `motion=1 vacant=0`.
   - Dashboard: ô **Phòng trống** về 0 s, thẻ Node 2 ghi "có người", số gói BLE tăng.
5. **(Nên có) Điện thoại với nRF Connect:**
   - Quét, tìm `KTX-N2-101`, bấm **Connect**.
   - Mở service `6b74785f-0001-…`, chọn characteristic `6b74785f-0002-…`, bấm biểu tượng 3 mũi tên để bật notify.
   - Đi qua PIR: giá trị đổi mỗi giây, **byte thứ 6** đổi `00` → `01`.
   - Quay màn hình điện thoại (dùng tính năng quay màn hình sẵn có), sau đó ghép vào video.

**Nói:** "Node 2 là GATT server, Node 1 là GATT client. Node 1 tìm Node 2 theo mã phòng 101 trong gói quảng bá, nhận dữ liệu PIR qua notify, không mất gói nào."

**Ảnh cho báo cáo (mục 3.3):** dòng `link:` của Node 1; màn hình nRF Connect.
**Mã nguồn:** `node1_room_controller/src/ble_link.cpp`, `common/room_ble.h`.

**Nếu `ble=off`:** nhấn RESET Node 2, chờ 10 s rồi gõ `status` lại.

---

## Đoạn 3. T06: ESP-NOW (khoảng 1 phút 30 s, quay riêng)

**Firmware:** bản **không BLE**. Khi bật BLE, Node 1 phải bật modem sleep, nên ESP-NOW chỉ còn nhận được khoảng 9 % gói. Bản không BLE thì nhận đủ.

**Trước khi quay:**
```sh
# Ctrl+C để đóng monitor Node 1
PLATFORMIO_BUILD_FLAGS="-DBLE_ENABLE=0" pio run -d node1_room_controller -e yolo_uno_test -t upload --upload-port /dev/ttyACM0
pio device monitor -b 115200 -p /dev/ttyACM0 --echo
```
Chờ 1 phút.

**Quay:**
1. Hiện chữ "T06 – ESP-NOW (bản firmware không BLE)".
2. Gõ `status` ở Node 1: `link: espnow=on ble=off`, `node2 rx=…` khác 0, `lost` gần 0. Gõ `status` lần nữa sau khoảng 10 s để thấy `rx` tăng khoảng 10.
3. **Chiều Node 2 → Node 1:** đi qua PIR, gõ `status`, thấy `motion=1`.
4. **Chiều Node 1 → Node 2:** gõ `sim heat 30`. Buzzer trên Yolo:Bit kêu trong vòng 2 s.
5. Gõ `sim off`, rồi giữ nút BOOT 1,5 s (hoặc gõ `ack`).

**Nói:** "ESP-NOW chạy hai chiều: PIR gửi từ Node 2 sang Node 1 mỗi giây, trạng thái báo cháy gửi từ Node 1 sang Node 2 để kêu ở cửa. Gói tin mang mã phòng, phòng khác không nhận nhầm."

**Ảnh cho báo cáo (mục 3.3):** hai lần `status` cho thấy `rx` tăng và `lost` không đổi.
**Mã nguồn:** `node1_room_controller/src/comm.cpp` (phần ESP-NOW), `common/room_link.h`, `node2_door_sensor/src/main.cpp`.

**Quay xong, nạp lại bản thường:**
```sh
pio run -d node1_room_controller -e yolo_uno_test -t upload --upload-port /dev/ttyACM0
```

---

## Đoạn 4. T07: Webserver trên thiết bị (khoảng 1 phút)

**Quay:**
1. Hiện chữ "T07 – Webserver trên Node 1".
2. Mở tab `http://smartroom.local`.
   - Nếu không vào được: nhấn RESET Node 1, đọc IP trong dòng `Wi-Fi: 192.168.x.x` ở monitor, rồi mở bằng IP đó.
3. Đăng nhập bằng `admin` và `WEB_PASS`.
4. Bấm bật **Quạt**, bật **Đèn**, kéo **Cửa sổ** lên 100 %. Kit chạy theo: quạt quay, LED sáng, servo quay.
5. (Nên có) Chỉ vào thanh địa chỉ trình duyệt: trang chạy ở địa chỉ nội bộ, không qua CoreIOT.

**Nói:** "Trang web chạy ngay trên Node 1, có đăng nhập, vẫn dùng được khi mất Internet."

**Ảnh cho báo cáo (mục 3.2.2):** giao diện web.
**Mã nguồn:** `node1_room_controller/src/web.cpp`.

---

## Đoạn 5. T11: Template / device profile và dashboard (khoảng 1 phút 30 s)

**Quay:**
1. Hiện chữ "T11 – Dashboard CoreIOT".
2. Mở **Profiles → Device profiles → KTX_Room**, và **Devices** (Phong_A101 và Phong_A102 cùng dùng profile này).
3. Mở dashboard **Phòng KTX**.
4. Hà hơi vào DHT20 khoảng 3 s: ô **Độ ẩm** tăng sau 5–10 s.
5. Lấy tay che cảm biến ánh sáng: ô **Ánh sáng** giảm, biểu đồ Ánh sáng có điểm thấp. Thẻ trạng thái chuyển vàng "Cảnh báo sớm". Đây là chức năng phát hiện sớm; khoảng 75 s sau thẻ tự về xanh.
6. Gạt công tắc **Quạt** và **Ổ cắm**, kéo **Cửa sổ**: kit chạy theo. Monitor Node 1 in dòng `CoreIOT: …`.

**Nói:** "Các phòng dùng chung device profile KTX_Room. Dashboard hiện số đo theo thời gian thực và điều khiển thiết bị bằng RPC."

**Ảnh cho báo cáo (mục 3.6.1):** dashboard đầy đủ, trang device profile.
**Mã nguồn:** `coreiot/dashboard_phong_ktx.json`, `coreiot/make_dashboard.py`.

---

## Đoạn 6. T12: RuleChain (khoảng 2 phút 30 s)

### 6a. Sơ đồ RuleChain
1. Hiện chữ "T12 – RuleChain".
2. Mở **Rule chains → KTX_Room**. Rê chuột lần lượt qua các node: *Phân loại cảnh báo* → *create alarm* (Fire, High temperature, Sensor fault); *Phòng trống quá lâu* → *Tạo lệnh allOff* → *Gửi allOff*.

### 6b. Báo cháy tạo alarm (T12)
1. Gõ `sim heat 30` ở Node 1.
2. Quay lần lượt:
   - Kit: relay ngắt, quạt tắt, servo mở cửa sổ, LED nháy, LCD báo cháy kèm chữ SIM, buzzer Yolo:Bit kêu.
   - Dashboard: thẻ đỏ "CÓ CHÁY SIM", công tắc Quạt tự gạt về Tắt.
   - Tab **Alarms**: có **Fire (Critical)** và **High temperature (Major)**.
   - (Tùy chọn) Bấm **chuông thông báo** để thấy thông báo Fire. Notification (T13) đã cấu hình, không đăng ký điểm, nên không cần chú thích mã T13 trên màn hình.
3. **Khóa liên động (F04):** gạt Quạt trên dashboard → công tắc tự bật lại, log Node 1 ghi `Từ chối fan=1 từ CoreIOT: đang báo cháy`.
4. **Xác nhận tại chỗ:** gõ `sim off`, giữ nút **BOOT 1,5 s**. Thẻ về xanh, buzzer tắt. Trên tab Alarms, Fire chuyển sang **Cleared**.

**Nói:** "Không có đường nào từ xa tắt được báo cháy; phải xác nhận tại chỗ bằng nút trên thiết bị."

### 6c. Tự tắt thiết bị khi phòng trống (T12)
1. Hiện chữ "T12 – Tự tắt khi phòng trống".
2. Bật Quạt trên dashboard.
3. **Không ai đứng trước PIR.** Ô **Phòng trống** đếm lên 10 s, 20 s…
4. Sau khoảng 60–70 s, log Node 1 ghi `RuleChain: tắt toàn bộ thiết bị`, quạt tắt, công tắc trên dashboard về Tắt.
   - Đoạn chờ này có thể cắt bớt khi dựng video, nhưng phải giữ cảnh ô Phòng trống vượt 60 s.

**Ảnh cho báo cáo (mục 3.6.2):** sơ đồ rule chain; danh sách alarm; nội dung thông báo; trang Notification center → Rules → "Cảnh báo phòng KTX".

---

## Đoạn 7. T14: Cập nhật firmware OTA (khoảng 2 phút)

**Chuẩn bị (không quay, hoặc tua nhanh):**
1. Mở `node1_room_controller/include/config.h`, đổi `FW_VERSION` thành `"1.0.1"`, lưu.
2. Build, **không nạp**:
   ```sh
   pio run -d node1_room_controller -e yolo_uno_test
   ```
   File cần dùng: `node1_room_controller/.pio/build/yolo_uno_test/firmware.bin`.
3. **Đổi `FW_VERSION` về `"1.0.0"`** nhưng **không nạp lại**. Kit đang chạy 1.0.0, nên OTA sẽ đưa nó lên 1.0.1.

**Quay:**
1. Hiện chữ "T14 – OTA".
2. Monitor Node 1: nhấn RESET, chỉ vào dòng `smartroom-node1 1.0.0`. Dashboard: thẻ Node 2 và firmware ghi 1.0.0.
3. **Advanced features → OTA updates → +**:
   - Title `smartroom-node1`, Version `1.0.1`, Device profile `KTX_Room`, Type **Firmware**.
   - Kéo file `firmware.bin` vào.
   - Checksum algorithm chọn **SHA-256**. Bắt buộc, vì firmware từ chối CRC32.
   - Bấm **Add**.
4. **Devices → Phong_A101 → bút chì → Assigned firmware** chọn `smartroom-node1 1.0.1` → lưu.
5. Monitor Node 1: `OTA: có firmware smartroom-node1 1.0.1`, tiến trình tải (khoảng 1–2 phút, tua nhanh khi dựng), `VERIFIED`, khởi động lại, `OTA: đang chạy phiên bản mới 1.0.1`.
6. Dashboard: Firmware ghi **1.0.1**.
7. (Nên có) Tạo package 1.0.2 tương tự, gõ `sim heat 30` rồi mới gán: log ghi `OTA: hoãn vì đang báo cháy`. Gõ `sim off`, giữ BOOT: OTA chạy tiếp.

**Nói:** "Firmware được kiểm SHA-256 trước khi cài, và không cập nhật khi đang báo cháy."

**Ảnh cho báo cáo (mục 3.6.3):** trang package OTA; log trước và sau cập nhật.
**Mã nguồn:** `node1_room_controller/src/comm.cpp`, các hàm `do_ota` và `ota_download`.

**Nếu log ghi `OTA lỗi: http_…`:** chụp dòng đó gửi lại. Thường do quên chọn SHA-256 hoặc gán nhầm package.

---

## Đoạn 8. Watchdog (F05, khoảng 1 phút; không có mã riêng nhưng nên có)

1. Gõ `hang climate`: log báo luồng climate không phản hồi rồi khởi động lại; dashboard vẫn chạy.
2. Gõ `sim heat 30`, chờ FIRE, gõ `hang fire`: chip tự reset. Khi khởi động lại, log ghi `Khôi phục BÁO CHÁY sau khi khởi động lại`. Monitor có thể ngắt, chờ 3 s rồi mở lại.
3. Gõ `sim off`, giữ BOOT.

**Nói:** "Luồng phát hiện cháy bị treo thì chip tự khởi động lại và giữ nguyên trạng thái báo cháy."

---

## Đoạn 9. N06: Dashboard nhật ký sự cố (Bảng B, khoảng 1 phút)

1. Hiện chữ "N06 – Dashboard nhật ký sự cố".
2. Trong WSL:
   ```sh
   cd n06-dashboard && python3 -m http.server 8000
   ```
3. Trình duyệt mở `http://localhost:8000`. **Không** thêm `?demo=1`.
4. Đăng nhập CoreIOT, dán Device ID của Phong_A101 (Devices → Phong_A101 → **Copy device Id**), chọn khoảng **24 giờ**, bấm **Đăng nhập và tải**.
5. Quay: danh sách sự cố có các lần cháy ở đoạn 6 và 8, OTA ở đoạn 7; dòng thời gian sự kiện theo nhóm; bấm **Xuất CSV**.

**Ảnh cho báo cáo (mục 3.7):** trang N06 với dữ liệu thật; file CSV.
**Mã nguồn:** `n06-dashboard/index.html`.

---

## 10. Dựng video và điền bảng

1. Ghép các đoạn theo thứ tự trên. Tua nhanh các đoạn chờ (OTA đang tải, chờ phòng trống), nhưng giữ lại khoảnh khắc kết quả xuất hiện.
2. Đăng YouTube ở chế độ **Không công khai** (Unlisted). Trong phần mô tả, ghi chapter:
   ```
   0:00 Giới thiệu
   0:45 T03 BLE
   2:00 T06 ESP-NOW
   3:30 T07 Webserver
   4:30 T11 Dashboard
   6:00 T12 RuleChain
   9:00 T14 OTA
   11:00 Watchdog
   12:00 N06 Nhật ký sự cố
   ```
   Thay mốc thời gian bằng mốc thật.
3. Điền **Bảng A**. Ví dụ dòng T03:

   | Mã | Hiện thực | Mục báo cáo | Minh chứng |
   |---|---|---|---|
   | T03 | Có | Mục 3.3 | Video `youtu.be/<id>?t=45`; Hình 3.x; `node1_room_controller/src/ble_link.cpp` |

   Làm tương tự cho T06, T07, T11, T12, T14. Dòng **T13 ghi Không** (notification đã cấu hình, không đăng ký điểm). Các dòng T01, T02, T04, T05, T08, T09, T10, T15 cũng ghi **Không**. Tổng công nghệ đăng ký: 8.
4. **Bảng B:** N06 ghi **Có**, các dòng khác ghi **Không**.
5. Mục **Thông tin nộp bài → Video demo**: link video đầy đủ.
6. Mở thử từng link có mốc thời gian trong **cửa sổ ẩn danh**, kiểm tra nhảy đúng chỗ và người không đăng nhập vẫn xem được.
