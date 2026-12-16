# Bộ testcase nghiệm thu theo đợt sửa

Đi kèm [`docs/README-sua-loi.md`](../docs/README-sua-loi.md) (kế hoạch đợt) và [`docs/security-review.md`](../docs/security-review.md) (mô tả lỗ hổng).

Cách dùng:

```sh
python3 test/batch_check.py 1      # nghiệm thu một đợt (1-5)
python3 test/batch_check.py all    # trạng thái mọi đợt
```

`batch_check.py` chạy `run_all.sh`, đọc các mã V còn `KNOWN`, và với V06/V07/V09 đọc kết quả mới nhất trong `test/hil/results/`. Đạt phần máy tính rồi mới làm các bước **Kit** trong bảng.

Cột **Loại**: `Host` = tự động, không cần kit · `Static` = kiểm mã nguồn · `Kit` = chạy script HIL trên phần cứng · `Tay` = thao tác và quan sát.

Mỗi đợt có thêm testcase **hồi quy** (mã R): những gì đang đúng phải vẫn đúng sau khi sửa.

---

## Đợt 1 — Sửa nhanh (effort low)

| ID | V | Loại | Bước | Kết quả mong đợi | Test tự động |
|---|---|---|---|---|---|
| 1.1 | V03 | Static | Đọc `rpc_ota_url()` | `otaUrl` nằm trong `#ifdef ENABLE_OTA_URL_RPC` (mặc định tắt); khi bật thì bắt buộc `sha256` (`missing_sha256`) và URL bắt đầu bằng `COREIOT_FW_BASE` | `static_checks.py` S13 |
| 1.2 | V03 | Kit | `coreiot_rpc_tc.py`, phần TC7 | Cờ tắt: `otaUrl` → `unknown_method`. Cờ bật: thiếu `sha256` → `missing_sha256`; URL ngoài CoreIOT → `bad_host` | `coreiot_rpc_tc.py` |
| 1.3 | V08 | Static | Đọc `main.cpp` | `sim`/`hang`/`reboot` nằm trong `#if ENABLE_TEST_CMDS` | S15 |
| 1.4 | V08 | Kit | Serial: `sim heat -40` | Bị từ chối (không nhận số âm); khi giả lập đang bật, telemetry có `sim: true` | `serial_tc.py` (thủ công) |
| 1.5 | V13 | Host | Ghi 8 câu nhật ký dài nhất | Không câu nào chứa UTF-8 hỏng; không mất đuôi các câu đã biết | `app_logic` |
| 1.6 | V14 | Host | `vacant_seconds()` với `node2_rx_ms = now + 1` | Không trả `-1` (Node 2 vẫn online) | `app_logic`, S25 |
| 1.7 | V12 | Static | Đọc Node 2 `find_channel()` | `scanNetworks()` có giới hạn thời gian mỗi kênh (≤ 120 ms) | S22 |
| 1.8 | V16 | Static | Đọc `web.cpp` | Có `static_assert` chặn biên dịch khi `WEB_PASS` còn là mật khẩu mặc định | S12 |
| 1.9 | V17 | Static | Đọc `ota_download()` | Tải bằng `HTTPClient::writeToStream()` (tự giải mã chunked), nên vẫn dùng được `UPDATE_SIZE_UNKNOWN` khi server không gửi `Content-Length`; toàn vẹn do SHA-256 bắt buộc của gói CoreIOT bảo đảm | S23 |
| 1.R1 | — | Host | `run_all.sh` | 0 FAIL; `fire_logic` 9/9; fuzz không vi phạm bất biến | `run_all.sh` |
| 1.R2 | — | Kit | `serial_tc.py --skip-long` | TC1 ngắt điện ≤ 100 ms; TC3 phục hồi cả 3 luồng; TC5 mất gói ≤ 5 % | `serial_tc.py` |
| 1.R3 | — | Tay | `pio run` cả hai node | Biên dịch không lỗi; Node 1 dùng ≤ 85 % vùng app | — |

## Đợt 2 — Logic phát hiện cháy (effort high)

| ID | V | Loại | Bước | Kết quả mong đợi | Test tự động |
|---|---|---|---|---|---|
| 2.1 | V01 | Host | Ánh sáng tăng 1200 rồi giữ nguyên, nhiệt không đổi | Về NORMAL trong ≤ 2 phút | `fire_logic_ext` |
| 2.2 | V01 | Host | Đèn bật 10 phút, sau đó nhiệt tăng 6 °C/6 s | PRE_ALARM, **không** FIRE | `fire_logic_ext` |
| 2.3 | V01 | Kit | `serial_tc.py` (bước V01) | PASS: về NORMAL ≤ 120 s | `serial_tc.py` |
| 2.4 | V10 | Host | PRE_ALARM do ánh sáng, rồi DHT20 hỏng | Leo thang FIRE | `fire_logic_ext` |
| 2.5 | V10 | Static | Đọc `sensors.cpp` / `config.h` | DHT20 > 85 °C (đọc thành công) được coi là nhiệt nguy hiểm, không phải lỗi | S20 |
| 2.6 | V01 | Host | Ánh sáng **chập chờn** ±400 quanh mức cao + nhiệt tăng 3 °C | Vẫn FIRE `fire_confirmed` (sửa V01 không được làm mù với lửa thật) | `fire_logic_ext` |
| 2.R1 | — | Host | 9 test gốc + fuzz 3000 kịch bản + 1000 kịch bản một nguồn | Không đổi kết quả | `fire_logic`, `fire_logic_ext` |
| 2.R2 | — | Kit | `serial_tc.py --repeat 10 --reboot` | TC1 ≤ 100 ms, TC1b `fire_confirmed`, TC4 khôi phục FIRE | `serial_tc.py` |

## Đợt 3 — ESP-NOW theo phòng (effort medium; high nếu mã hóa)

| ID | V | Loại | Bước | Kết quả mong đợi | Test tự động |
|---|---|---|---|---|---|
| 3.1 | V02 | Host | Gói có `room_id` khác | `room_link_valid()` (hoặc hàm lọc mới) từ chối | `room_link` |
| 3.2 | V02 | Static | Đọc `on_link_data()` (Node 1) và `on_data()` (Node 2) | Có lọc theo `room_id` hoặc MAC; `ROOM_ID` hai node trùng nhau | S14, S36 |
| 3.3 | V02 | Kit/Tay | Bật Node 2 với `ROOM_ID` khác | Node 1 không tăng `node2 rx` mà tăng `foreign`; Node 2 lạ không kêu khi Node 1 FIRE | `serial_tc.py` TC5 (ghi `foreign`), `docs/test-plan.md` TC5b |
| 3.4 | V11 | Static (tùy chọn) | Đọc `espnow_init()` | Peer unicast, `encrypt = true`, có LMK | S14 |
| 3.R1 | — | Host | `room_link` | Gói cùng phòng vẫn hợp lệ; `ROOM_LINK_VERSION` = 2, gói version 1 bị từ chối | `room_link` |
| 3.R2 | — | Kit | `serial_tc.py --skip-long` | TC5: ~1 gói/s, mất gói ≤ 5 %; FIRE → Node 2 nháy/kêu ≤ 2 s | `serial_tc.py` |

## Đợt 4 — Trang N06 (effort medium)

| ID | V | Loại | Bước | Kết quả mong đợi | Test tự động |
|---|---|---|---|---|---|
| 4.1 | V04 | Host | Một đợt PRE_ALARM / lỗi cảm biến / nhiệt cao kéo dài, làm mới 3 lần | Mỗi loại đúng 1 sự cố | `n06_ext` |
| 4.2 | V05 | Host | Chọn khoảng mặc định | Tải đủ dữ liệu của khoảng (phân trang), hoặc mặc định ≤ khoảng tải được; vượt giới hạn điểm thì ghi rõ khoảng đã tải; `detect()` chạy được trên 24 giờ dữ liệu | `n06_ext` |
| 4.3 | V04 | Tay | CoreIOT thật, phòng PRE_ALARM 30 phút | Trang chỉ có 1 sự cố "Cảnh báo sớm" | — |
| 4.R1 | — | Host | `tools/test_n06.js` + `n06_ext` | Mọi test cũ vẫn đạt; FIRE → NORMAL → FIRE vẫn ra 2 sự cố | `n06`, `n06_ext` |

## Đợt 5 — Luồng mạng (effort high, chỉ sau khi đo)

| ID | V | Loại | Bước | Kết quả mong đợi | Test tự động |
|---|---|---|---|---|---|
| 5.0 | V06, V07 | Kit | **Số liệu trước khi sửa**: nạp firmware trước đợt 5, chạy `web_tc.py --no-internet --latency 100` và `web_tc.py --dos` | Ghi số liệu làm mốc so sánh cho Chương 4 (đợt 5 đã được sửa trước khi đo, theo yêu cầu) | `web_tc.py` |
| 5.1 | V06 | Kit | Rút WAN router, đo lại | `/api/state` max ≤ 1000 ms, 0 lỗi | `web_tc.py` |
| 5.2 | V07 | Kit | Một kết nối gửi header chậm 20 s | `/api/state` max ≤ 3000 ms, 0 lỗi | `web_tc.py` |
| 5.R1 | — | Static | `static_checks.py` | S03, S04 vẫn PASS (lõi an toàn không gọi mạng, phân core giữ nguyên); S24, S26, S27, S28 PASS | `static` |
| 5.R2 | — | Kit | Toàn bộ `serial_tc.py`, `web_tc.py`, `coreiot_rpc_tc.py --fire` | Không hồi quy | HIL |

## Ngoài đợt

| ID | V | Loại | Bước | Kết quả mong đợi |
|---|---|---|---|---|
| X.1 | V09 | Máy tính + Kit | `light_health_test.cpp`; trên kit `serial_tc.py --interactive`, che cảm biến 15 s | Không có "LỖI cảm biến LIGHT" khi tối; dính trần sáng 60 s mới báo lỗi (đã sửa 16/12/2026) |
| X.2 | V18, V19 | Tay | Đọc README mục Giới hạn | Có ghi MQTT không TLS và hành vi tắt lại thiết bị khi phòng trống |
