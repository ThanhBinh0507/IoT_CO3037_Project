# Kế hoạch sửa lỗ hổng theo đợt

Kế hoạch sửa các lỗ hổng V01–V19 trong [`security-review.md`](security-review.md), chia thành 5 đợt. Mỗi đợt nhỏ đủ để sửa và kiểm trong một lượt, và có tiêu chí "xong" đo được bằng bộ test trong [`test/`](../test/README.md).

**Effort** là mức nỗ lực nên đặt khi giao việc (low / medium / high), tính theo độ rủi ro của thay đổi, không chỉ theo số dòng sửa.

## Các đợt

| Đợt | Lỗ hổng | Phạm vi sửa | Effort | Lý do |
|---|---|---|---|---|
| **1. Sửa nhanh** | V03, V08, V13, V14, V12, V16, V17 | Thêm cờ biên dịch `#ifdef`, tăng bộ đệm nhật ký, đổi phép trừ thành có dấu, thêm tham số `scanNetworks` (khoảng 6 file, ~40 dòng) | **Low** | Thay đổi cục bộ, không đụng logic phát hiện cháy. Static check và `app_logic` báo ngay đúng hay sai |
| **2. Logic phát hiện cháy** | V01, V10 | `fire_logic.cpp` (~40–80 dòng) + `sensors.cpp`, thêm unit test | **High** | Lõi an toàn: phải phân biệt đèn (ánh sáng ổn định) với lửa (chập chờn) mà không làm chậm phát hiện cháy thật. Phải giữ nguyên 9 test gốc và 7 bất biến fuzz |
| **3. ESP-NOW theo phòng** | V02 (+ V11 nếu muốn) | `room_link.h`, `comm.cpp`, `main.cpp` của Node 2, hai file `config.h` (~50 dòng); đổi `ROOM_LINK_VERSION` | **Medium** khi chỉ thêm mã phòng + lọc MAC; **High** nếu thêm mã hóa và ghép cặp | Đổi giao thức ở cả hai node cùng lúc; sai một bên là mất liên lạc. Mã hóa cần MAC thật của kit nên khó kiểm khi không có phần cứng |
| **4. Trang N06** | V04, V05 | `n06-dashboard/index.html`: sửa `detect()` và tải dữ liệu theo trang (~60–100 dòng JS) | **Medium** | Hàm thuần đã có test. Riêng phần phân trang gọi API CoreIOT chưa thử với server thật |
| **5. Luồng mạng** | V06, V07 | Tách web và ESP-NOW khỏi `comm_task`, hoặc chuyển sang kết nối không chặn | **High**, và **chỉ làm sau khi đo trên kit** | Động tới phân luồng FreeRTOS, dễ sinh lỗi mới. Nếu `web_tc.py --no-internet` / `--dos` cho thấy ảnh hưởng nhỏ thì chỉ cần ghi vào mục Hạn chế |

Không cần sửa code, chỉ cần quyết định hoặc ghi vào báo cáo (effort **Low**):
- **V09:** đã sửa 16/12/2026 (`light_health.h`): phòng tối hợp lệ, chỉ dính trần phía sáng 60 s mới là lỗi. Còn đo xác nhận trên kit bằng `serial_tc.py --interactive`.
- **V18, V19:** bổ sung vào mục Giới hạn của README và mục 5.2 của báo cáo.

## Thứ tự

**Đợt 1 → 2 → 3 → 4.** Đợt 5 để sau khi đo trên kit.

- Đợt 1 đi trước vì rẻ mà xử lý luôn V03, một trong ba lỗ hổng mức Cao.
- Đợt 2 quan trọng nhất cho vấn đáp, nên dành effort cao nhất.

## Tiêu chí "xong" cho mỗi đợt

1. `bash test/run_all.sh` không có `FAIL`.
2. Các mã V của đợt đó chuyển từ `KNOWN-ISSUE` / `[KNOWN Vxx]` sang `FIXED?`. Sau đó đổi `KNOWN` thành `CHECK` để chúng thành test hồi quy.
3. **Biên dịch firmware thành công** (`pio run -d node1_room_controller` và `pio run -d node2_door_sensor`) sau mỗi đợt có sửa firmware (1, 2, 3, 5). Máy đang dùng để sửa chưa có PlatformIO, nên nhóm cần tự biên dịch, hoặc cài PlatformIO để kiểm luôn trong lúc sửa.
4. Với đợt 2 và 3: chạy lại `test/hil/serial_tc.py` trên kit, gồm bước V01 và TC5.
5. Cập nhật trạng thái lỗ hổng trong `security-review.md` và ghi một dòng vào nhật ký `fix-plan.md` mục 7.

## Theo dõi

| Đợt | Trạng thái | Ngày | Ghi chú |
|---|---|---|---|
| 1 | Đạt (phần máy tính) | 18/11/2026 | `batch_check.py 1` ĐẠT. Sau khi chạy bộ test: thêm kiểm tra FIRE trong `ota_download()` (S06), cờ `sim`/`test_build` được phép thiếu ở A102, ngưỡng V13 theo bộ đệm 96 byte; `otaUrl` tắt → `unknown_method`, URL lạ → `bad_host` (theo TESTCASES 1.2). Còn: `pio run`, `coreiot_rpc_tc.py`, `serial_tc.py --skip-long` trên kit |
| 2 | Đạt (phần máy tính) | 18/11/2026 | `batch_check.py 2` ĐẠT: 9 test gốc giữ nguyên, fuzz 7 bất biến + 1 bất biến V10 mới, TC 2.1/2.2/2.4/2.5/2.6. Còn: `serial_tc.py --repeat 10` trên kit (bước V01) |
| 3 | Đạt (phần máy tính) | 18/11/2026 | V02: `room_id` + lọc ở cả hai node, gói phiên bản 2, S36 kiểm `ROOM_ID` trùng. V11 (mã hóa) chưa làm, tùy chọn. Còn: nạp lại **cả hai node**, `serial_tc.py --skip-long` (TC5), TC5b hai phòng |
| 4 | Đạt (phần máy tính) | 18/11/2026 | V04: phát hiện chuyển trạng thái khởi tạo từ mẫu đầu, tình trạng có từ trước hiện riêng. V05: phân trang + tải tăng dần, ghi khoảng đã tải. Sửa thêm lỗi tràn ngăn xếp với 24 giờ dữ liệu. Còn: TC 4.3 với CoreIOT thật (phòng PRE_ALARM 30 phút → 1 sự cố) |
| 5 | Đã sửa, chờ đo trên kit | 18/11/2026 | Làm theo yêu cầu, **trước** khi đo (khác thứ tự trong kế hoạch). V07: ESPAsyncWebServer; V06: nhịp ESP-NOW bằng esp_timer, MQTT giãn dần + thời hạn ngắn. `run_all.sh` không FAIL, static S24/S26/S27/S28 PASS, firmware 78,9 %. Chưa chạy được web server trên máy tính: nghiệm thu bằng `web_tc.py --no-internet` và `--dos` trên kit; nên đo cả firmware cũ để có số liệu trước/sau |
