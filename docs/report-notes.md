# Ghi chú cho báo cáo

Các mục dưới đây là nội dung chuẩn bị cho báo cáo theo mẫu, không phải tài liệu kỹ thuật. Nhóm sửa lại cho đúng thực tế trước khi đưa vào.

## 1. Mục 2.5 "Công nghệ mới" (D5)

Phát hiện cháy (F03), khóa liên động (F04) và watchdog (F05) không có mã T/N nhưng là phần lõi của đề tài. Trình bày ở Mục 2.5 để được tính vào điểm báo cáo:

- **FreeRTOS đa lõi trên ESP32-S3**: lõi an toàn ghim vào core 1 với ưu tiên cao, mạng ở core 0. Lý do: Wi-Fi, TLS, OTA có thể chặn hàng giây.
- **Task Watchdog Timer (TWDT) của ESP-IDF** cho luồng lõi, và **watchdog mềm** do luồng `fault` tự hiện thực cho luồng cảm biến (cô lập, khởi động lại có giới hạn số lần).
- **RTC RAM (`RTC_NOINIT_ATTR`)** giữ trạng thái báo cháy qua reset mềm, panic, watchdog; có checksum FNV-1a để phát hiện dữ liệu rác lúc cấp nguồn.
- **Logic phát hiện cháy thuần C++**, kiểm thử trên máy tính (9 kịch bản).
- **Kiểm tra toàn vẹn firmware OTA bằng SHA-256** (mbedTLS) trước khi chuyển phân vùng.

## 2. Phần kế thừa và phần tự phát triển (S3)

Nguồn kế thừa: FireGuard-RT, https://github.com/kanekinori123-ctrl/fire-guard-rt (Zephyr RTOS, ESP32-WROOM-32, cảm biến LDR, MQ-2, DHT22, HC-SR04, RC522).

| Nội dung | FireGuard-RT | Dự án này |
|---|---|---|
| Tổng hợp cảm biến với cửa sổ xác nhận chéo, trạng thái PRE_ALARM | Ý tưởng gốc (LDR + MQ-2 + DHT22) | Viết lại cho DHT20 + cảm biến ánh sáng, bỏ gas/khói, thêm chế độ suy giảm khi thiếu cảm biến ánh sáng |
| Báo động chốt, chỉ tắt tại chỗ | Thẻ RFID Chỉ huy | Remote IR, nút BOOT, lệnh Serial |
| Task Watchdog hai mức | `task_wdt` của Zephyr, callback trong ISR | TWDT của ESP-IDF cho luồng lõi; watchdog mềm tự viết cho luồng cảm biến; xử lý riêng trường hợp luồng treo khi giữ bus I2C |
| Giữ trạng thái báo động qua reset | Vùng `__noinit` | `RTC_NOINIT_ATTR` + checksum |
| Tách lõi an toàn khỏi mạng | Độ ưu tiên (đơn nhân) | Ghim lõi an toàn vào core 1, mạng ở core 0 |
| ESP-NOW, webserver, RuleChain, OTA có kiểm tra SHA-256, phòng giả lập, trang N06 | Không có | Nhóm tự phát triển |

Không có dòng mã nào được sao chép từ FireGuard-RT; ghi rõ là "kế thừa ý tưởng và kiến trúc".

## 3. Phạm vi dùng công cụ AI (S2)

Mẫu, **nhóm sửa cho đúng thực tế**:

> Nhóm dùng Claude (Anthropic) để: đề xuất phương án đề tài và cách tính điểm; sinh bản đầu của mã nguồn firmware hai node, unit test, trang web local, trang N06, script phòng giả lập và tài liệu trong repo; rà soát và sửa lỗi theo kế hoạch `docs/fix-plan.md`. Nhóm tự thực hiện: [chọn chân và đấu nối phần cứng, nạp và chạy thử trên kit, cấu hình CoreIOT (dashboard, RuleChain, notification, OTA), đo đạc Chương 4, quay video, viết báo cáo, …]. Mọi thành viên đã đọc và giải thích được phần mã mình phụ trách.

## 4. Tài liệu tham khảo (S4)

Đề yêu cầu ≥ 5 tài liệu chất lượng, trích dẫn trong Chương 1. Hiện README mới có tài liệu kỹ thuật. Nhóm cần tự tìm và kiểm tra:

- Số liệu thống kê cháy nổ khu dân cư / ký túc xá (Cục Cảnh sát PCCC và CNCH, Bộ Công an; hoặc báo cáo của NFPA về cháy ký túc xá) cho Mục 1.1.
- Hướng dẫn thoát nạn khi cháy (đóng hay mở cửa) để làm căn cứ cho lựa chọn `FIRE_WINDOW_PCT`.
- 2–4 sản phẩm hoặc nghiên cứu tương tự cho Mục 1.2 (ổ cắm thông minh tự ngắt, đầu báo cháy thông minh, bài báo về hệ thống quản lý năng lượng phòng ký túc xá dùng IoT).
- Tài liệu chính thức: ThingsBoard (MQTT API, RPC, OTA, Rule Engine), ESP-IDF (ESP-NOW, TWDT, OTA), datasheet DHT20.

Không đưa vào báo cáo tài liệu nào chưa tự mở ra đọc.

## 5. Bảng tự đánh giá (S6)

| Mã | Hiện thực | Mục báo cáo | Minh chứng cần có |
|---|---|---|---|
| T03 | | 3.3 | Mốc video Node 2 tắt ESP-NOW (`link espnow off`) mà Node 1 vẫn thấy có người / phòng trống, buzzer vẫn kêu khi cháy (TC5c); ảnh nRF Connect đọc gói PRESENCE; bảng tỉ lệ nhận gói BLE (TC5) |
| T06 | | 3.3 | Mốc video Node 2 gửi PIR, Node 1 nhận; bảng tỉ lệ nhận gói TC5 |
| T07 | | 3.2.2 | Mốc video trang web (đăng nhập, điều khiển, khi mất Internet TC8); kết quả TC10 |
| T11 | | 3.6.1 | Ảnh dashboard; mốc video đổi A101 ↔ A102 (TC11) |
| T12 | | 3.6.2 | Ảnh RuleChain; mốc video tự tắt (TC6); file `coreiot/rulechain_ktx_room.json` |
| T13 | Không | — | Notification đã cấu hình trên CoreIOT nhưng nhóm không đăng ký điểm; không cần minh chứng |
| T14 | | 3.6.3 | Mốc video chuỗi `fw_state` tới UPDATED; ảnh FAILED `checksum_mismatch` (TC7.2) |
| N06 | | 3.7 | Mốc video trang nhật ký sự cố phát hiện cháy và lỗi cảm biến (TC12); file CSV |

Yếu tố không có minh chứng thì không được tính điểm.

## 6. Lịch sử commit (S1)

Repo hiện chưa có lịch sử git. Đề yêu cầu lịch sử commit thể hiện công việc **thật** của từng thành viên, nên:

- Không tạo commit giả hay sửa ngày commit.
- Commit đầu tiên ghi rõ là mã khởi tạo (có hỗ trợ AI, xem mục 3).
- Sau đó mỗi người commit phần mình làm từ tài khoản GitHub của mình: điền chân, mã IR, cấu hình CoreIOT export, số liệu đo, sửa lỗi phát hiện khi chạy kit.
