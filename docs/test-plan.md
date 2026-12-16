# Kịch bản thử nghiệm (Chương 4)

Các kịch bản dùng lệnh `sim`, `hang`, `reboot` cần **bản thử nghiệm** của Node 1: `pio run -d node1_room_controller -e yolo_uno_test -t upload`. Đo xong, nạp lại bản chính (`pio run -d node1_room_controller -t upload`) trước khi quay video demo.

Mỗi kịch bản ghi lại: điều kiện, số lần lặp, kết quả đo, minh chứng (log Serial, ảnh dashboard, mốc thời gian trong video). Log Serial của Node 1 có dấu thời gian mili-giây ở đầu mỗi dòng, dùng để tính độ trễ.

## TC1. Độ trễ phát hiện và phản ứng cháy

| Bước | Thao tác | Mong đợi |
|---|---|---|
| 1 | Hệ thống ở NORMAL, ổ cắm và quạt đang bật | |
| 2 | Gõ `sim heat 30` | Trong ≤ 1.5 s: `Trạng thái phòng: FIRE (heat_absolute)` |
| 3 | Đọc dòng `Đã ngắt ổ cắm, tắt quạt, cửa sổ N%: X ms sau phát hiện` | X ≤ 100 ms |
| 4 | Quan sát Node 2 | Buzzer/LED cửa bật trong ≤ 2 s (nhịp ESP-NOW) |
| 5 | Dashboard, notification | Alarm Fire và thông báo xuất hiện; ghi độ trễ theo đồng hồ trong video |
| 6 | `sim off`, **chờ 2 s** (để DHT20 đọc lại nhiệt thật), rồi bấm OK trên remote | `FIRE -> NORMAL (local_ack)`; thiết bị vẫn tắt. Nếu xác nhận khi nhiệt đọc được vẫn ≥ 50 °C, hệ thống báo cháy lại ngay (đúng thiết kế) |

Lặp 20 lần, báo cáo trung bình và lớn nhất của (a) lệnh → FIRE, (b) FIRE → chấp hành, (c) FIRE → alarm trên CoreIOT.

Biến thể đèn (V01): `sim light 1200` rồi giữ nguyên → PRE_ALARM, khoảng 75 s sau về NORMAL (ánh sáng đứng yên 60 s được học làm nền + 15 s cửa sổ). `serial_tc.py` tự chạy bước này.

Biến thể xác nhận chéo: `sim light 1500` rồi `sim heat 4` sau 3 s → `fire_confirmed`. Chỉ `sim light 1500` → PRE_ALARM, 15 s sau về NORMAL (không báo nhầm).

Thử thật: máy sấy tóc thổi vào DHT20 + đèn pin chiếu vào cảm biến ánh sáng. Không dùng lửa.

## TC2. Khóa liên động khi báo cháy

Trong lúc FIRE: bật ổ cắm từ dashboard, từ web, từ remote. Mong đợi: cả ba bị từ chối (`fire_alarm_lock`), sự kiện "Từ chối ..." trong nhật ký. Gửi RPC `allOff` vẫn được chấp nhận.

## TC3. Watchdog luồng cảm biến

| Lệnh | Mong đợi |
|---|---|
| `hang climate` (bản thử nghiệm) | Sau ~4 s: `WATCHDOG: luồng climate không phản hồi`, cảm biến bị cô lập (`faults` bit 0, alarm Sensor fault), luồng khởi động lại, ~2 s sau `đã phục hồi` |
| `hang climate` 4 lần liên tiếp trong 60 s | Lần thứ 4: `vượt 3 lần khởi động lại, cô lập`; hệ thống vẫn chạy với cảm biến ánh sáng |
| `hang light` 4 lần (chờ phục hồi giữa các lần) để cô lập hẳn, rồi `sim heat 4` | Chế độ suy giảm: chỉ cần nhiệt tăng nhanh là FIRE (`heat_rise_degraded`) |

Đo: thời gian từ lệnh tới phát hiện, tới phục hồi. Lặp 10 lần.

## TC4. Watchdog luồng lõi và khôi phục báo cháy

1. `sim heat 30` → FIRE.
2. `hang fire`.
3. Sau ~5 s chip reset (log panic của Task Watchdog), khởi động lại, in `Khôi phục BÁO CHÁY sau khi khởi động lại`.
4. Đo thời gian từ `hang fire` tới khi relay/LED trở lại trạng thái báo cháy. Lặp 5 lần.

Lưu ý: giả lập `sim heat` mất sau reset, nên sau bước 3 trạng thái FIRE đến từ RTC RAM chứ không phải từ cảm biến; đây chính là điều cần chứng minh.

Node 2: gõ `hang` → chip reset sau ~5 s, Node 1 báo mất liên lạc rồi kết nối lại.

## TC5. Chất lượng liên kết ESP-NOW

Đặt Node 2 cách Node 1 lần lượt 1 m, 5 m, 10 m, cách một bức tường. Mỗi vị trí chạy 5 phút, đọc `node2_rx` và `node2_lost` (lệnh `status` hoặc dashboard) ở đầu và cuối.

Tỉ lệ nhận gói = Δrx / (Δrx + Δlost). Lập bảng theo khoảng cách.

Từ khi có BLE (T03), lệnh `status` in thêm dòng `link: espnow=on ble=on (connected=1 rx=… lost=…)`. Ghi cả hai đường vào bảng: khi bật BLE, Node 1 phải để Wi-Fi ở modem sleep, nên tỉ lệ nhận ESP-NOW có thể thấp hơn lần đo trước khi có BLE. `serial_tc.py` (TC5) đo cả hai.

## TC5c. Chuyển đường ESP-NOW ↔ BLE (T03)

Cần cổng Serial của cả hai node:

```sh
python3 test/hil/serial_tc.py --port /dev/ttyACM0 --skip-long --node2-port /dev/ttyUSB0
```

Script gõ `link espnow off` trên Node 2, chờ 12 s, kiểm Node 1 báo `espnow=off ble=on` mà Node 2 vẫn online (`vacant ≥ 0`); rồi làm ngược lại với BLE; cuối cùng đo thời gian cả hai đường hoạt động lại. Làm tay thêm: tắt ESP-NOW, cho Node 1 `sim heat 30`, buzzer ở cửa vẫn phải kêu (trạng thái đi qua BLE). Minh chứng phụ: ảnh nRF Connect đọc gói PRESENCE (xem `docs/huong-dan-kit.md` mục 6.3).

## TC5b. Hai phòng cạnh nhau (V02)

1. Nạp một Node 2 thứ hai với `ROOM_ID` khác (ví dụ 102), đặt gần Node 1 phòng 101.
2. Trên Serial của Node 1 gõ `status` vài lần trong 1 phút: `rx` chỉ tăng theo Node 2 cùng phòng (~1 gói/s), `foreign` tăng theo Node 2 phòng khác.
3. Kích báo cháy ở Node 1 phòng 101: chỉ Node 2 phòng 101 kêu/nháy; Node 2 phòng 102 im lặng.

Không có Node 2 thứ hai: đổi `ROOM_ID` của Node 2 hiện có thành 102 và nạp lại. Node 1 phải báo mất Node 2 sau ~5 s, `foreign` tăng ~1/s.

## TC6. RuleChain tự tắt thiết bị

Đặt `vacant_off_s = 60`. Bật quạt, ổ cắm; rời khỏi tầm PIR. Mong đợi: khi `vacant_s` ≥ 60, RPC `allOff` với `source = rulechain` tới thiết bị (sự kiện `RuleChain: tắt toàn bộ thiết bị`). Gọi `allOff` bằng tay từ RPC debug terminal phải ghi `CoreIOT: tắt toàn bộ thiết bị`, để phân biệt.

Phủ định cần ghi vào phần hạn chế: ngồi yên trước PIR quá `vacant_off_s` → thiết bị bị tắt (giới hạn của cảm biến PIR, xem README). Đo độ trễ từ lúc `vacant_s` vượt ngưỡng tới lúc relay tắt. Lặp 5 lần.

Phủ định: tắt Node 2 → `vacant_s` không còn được gửi → RuleChain không tắt thiết bị.

## TC7. OTA

1. Cập nhật 1.0.0 → 1.0.1 theo `coreiot-setup.md`. Ghi thời gian tải (log `OTA: tải xong N byte sau X ms`) và tổng thời gian tới khi `current_fw_version` đổi. Chụp chuỗi `fw_state`: DOWNLOADING → DOWNLOADED → VERIFIED → UPDATING → UPDATED. Lặp 5 lần, tính tỉ lệ thành công.
2. **Checksum sai:** tạo package mới nhưng dùng file `.bin` khác với file đã tính checksum (hoặc gửi `otaUrl` với `sha256` sửa một ký tự). Mong đợi: DOWNLOADING → DOWNLOADED → FAILED, `fw_error = checksum_mismatch`, **không** khởi động lại, `current_fw_version` vẫn là bản cũ.
3. Gán firmware mới khi đang FIRE → `fw_state = FAILED`, lý do "dang bao chay"; xác nhận báo cháy → OTA tự chạy tiếp.
4. Kiểm tra nhật ký (Serial, telemetry `event`, trang web): không dòng nào chứa access token.
5. Bản chính: RPC `otaUrl` bất kỳ → `unknown_method` (V03). Bản build với `-DENABLE_OTA_URL_RPC`: URL ngoài `COREIOT_FW_BASE` → `bad_host`; thiếu `sha256` → `missing_sha256`.

## TC8. Webserver khi mất Internet

**Đo hai lần để có số liệu trước/sau cho Chương 4:** một lần với firmware trước đợt 5, một lần với firmware hiện tại. Rút dây WAN của router (giữ Wi-Fi LAN). Mở `http://smartroom.local`: số đo vẫn cập nhật, điều khiển vẫn hoạt động; MQTT mất kết nối và tự kết nối lại khi có Internet.

## TC10. Bảo mật trang web local

| Thao tác | Mong đợi |
|---|---|
| Mở `http://smartroom.local` không nhập mật khẩu (hoặc `curl -i http://<ip>/`) | 401, trình duyệt hỏi đăng nhập |
| `curl -u admin:<pass> "http://<ip>/api/set?dev=fan&v=1"` (GET) | 404, quạt không đổi |
| `curl -u admin:<pass> -X POST -d "dev=fan&v=1" http://<ip>/api/set` (thiếu header) | 403 `missing_header` |
| Bấm nút trên giao diện sau khi đăng nhập | Thiết bị đổi trạng thái |

## TC11. Dashboard dùng cho nhiều phòng (T11)

Chạy `tools/sim_room.py` cho Phong-A102. Trên cùng một dashboard, đổi entity selector A101 ↔ A102: số đo đổi theo phòng; bật quạt ở A102 → terminal in `RPC setFan(True) -> fan=True`, widget cập nhật trong ≤ 5 s.

## TC12. Trang nhật ký sự cố (N06)

1. Đăng nhập trang `n06-dashboard`, nhập ID của A101 và A102.
2. Chạy lần lượt TC1 (cháy), TC3 (lỗi cảm biến), TC7.2 (OTA lỗi), tắt Node 2 30 s.
3. Mong đợi: mỗi tình huống sinh đúng một sự cố (Báo cháy, Nhiệt độ cao / tăng đột ngột, Lỗi cảm biến, OTA thất bại, Mất liên lạc Node 2); tải lại trang vẫn còn (đã lưu); bật "Ghi sự cố mới lên CoreIOT" thì telemetry `incident` xuất hiện trên device; "Xuất CSV" ra file.
4. Đo: độ trễ từ lúc sự kiện xảy ra tới lúc hiện trên trang (chu kỳ làm mới 10 s).
5. V04: để phòng ở PRE_ALARM 30 phút (`sim light 1500` trên bản thử nghiệm, hoặc Node 1 ảo), trang chỉ có **1** sự cố "Cảnh báo sớm". Mở trang mới giữa chừng: tình trạng hiện ở dòng "Đang diễn ra từ trước khoảng này", không sinh sự cố mới.
6. V05: chọn "24 giờ", thanh trạng thái ghi "Dữ liệu từ <giờ> (N điểm)" đúng 24 giờ trước. Chọn "7 ngày": nếu vượt giới hạn, trang ghi rõ "Chỉ tải được dữ liệu từ …".

## TC13. Node 1 ảo (trước khi có kit)

1. `python3 tools/test_virtual_node1.py` với broker cục bộ: 33 kiểm tra phải đạt. Kết quả này chứng minh hợp đồng MQTT/RPC/OTA và quy tắc an toàn của firmware đúng với logic, chưa chứng minh firmware chạy trên chip.
2. Chạy `virtual_node1.py` lên CoreIOT với token của Phong-A101, lặp lại TC1 (dùng `sim heat`), TC2, TC3 (`hang climate`), TC4 (`hang fire`), TC6, TC7 (dùng gói OTA thật trên CoreIOT; file `.bin` bất kỳ cũng được vì bản ảo không chạy firmware), TC12. Mục tiêu là dựng xong RuleChain, alarm, notification, dashboard và N06 trước khi có kit.
3. Khi có kit, chạy lại đúng các kịch bản đó trên Node 1 thật để lấy số liệu cho Chương 4.

## TC9. Unit test logic phát hiện cháy

Chạy `test/fire_logic_test.cpp` và `node tools/test_n06.js`, chụp kết quả. Liệt kê 9 kịch bản: warm-up, chỉ ánh sáng, ánh sáng + nhiệt, nhiệt vượt ngưỡng và chốt, xác nhận khi vẫn còn nóng, chế độ suy giảm, DHT20 lỗi, nhiệt tăng chậm, khôi phục sau reset.

## Bảng tổng hợp mục tiêu (đối chiếu Mục 1.3 báo cáo)

| Mục tiêu | Ngưỡng | Kịch bản |
|---|---|---|
| Phát hiện cháy khi nhiệt vượt ngưỡng | ≤ 1.5 s | TC1 |
| Ngắt điện sau khi phát hiện | ≤ 100 ms | TC1 |
| Cảnh báo trên CoreIOT | ≤ 5 s | TC1 |
| Phát hiện luồng cảm biến treo | ≤ 5 s | TC3 |
| Khôi phục báo cháy sau reset | ≤ 10 s | TC4 |
| Tỉ lệ nhận gói ESP-NOW ở 5 m | ≥ 95 % | TC5 |
| Tỉ lệ nhận gói BLE ở 5 m | ≥ 95 % | TC5 |
| Mất một đường (ESP-NOW hoặc BLE), Node 2 vẫn online | 100 % | TC5c |
| OTA thành công | 5/5 | TC7 |
| OTA sai checksum không được cài | 100 % | TC7 |
