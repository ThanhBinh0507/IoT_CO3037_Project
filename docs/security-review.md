# Rà soát lỗ hổng tiềm ẩn — smart-room-iot

Ngày rà soát: 18/11/2026. Phạm vi: firmware Node 1, Node 2, gói tin ESP-NOW, trang N06, `tools/sim_room.py`, hướng dẫn RuleChain.
Mỗi lỗ hổng có mã **Vxx**. Mã này dùng chung trong kết quả của bộ test (`KNOWN-ISSUE [Vxx]`, `[KNOWN Vxx]`). Khi sửa xong một lỗ hổng, test tương ứng sẽ in `FIXED?`; lúc đó đổi `KNOWN` thành `CHECK` để nó trở thành test hồi quy.

**Cột "Đã xác nhận"** cho biết lỗ hổng được kiểm chứng bằng cách nào:
- **test máy tính**: chạy trên mã thật, kết quả lặp lại được.
- **đọc mã**: suy ra từ mã nguồn, chưa đo.
- **cần đo**: phụ thuộc phần cứng hoặc mạng thật; có sẵn script để đo trên kit.

## Tóm tắt

| Mã | Mức | Vấn đề | Đã xác nhận | Test | Trạng thái |
|---|---|---|---|---|---|
| V01 | **Cao** | Bật đèn làm phòng kẹt ở PRE_ALARM vĩnh viễn; sau đó máy sấy tóc cũng gây báo cháy giả | test máy tính | `fire_logic_ext`, `hil/serial_tc.py` | Đã sửa đợt 2, chờ đo trên kit |
| V02 | **Cao** | Hai phòng cạnh nhau nghe lẫn gói ESP-NOW của nhau (mâu thuẫn với F08 "dùng cho nhiều phòng") | đọc mã + test máy tính | `room_link`, `static` S14 | Đã sửa đợt 3, chờ đo trên kit |
| V03 | **Cao** | RPC `otaUrl` nạp được firmware từ URL bất kỳ, không bắt buộc checksum | đọc mã | `static` S13, `hil/coreiot_rpc_tc.py` | Đã sửa đợt 1, chờ nghiệm thu |
| V04 | Trung bình | N06 nhân bản sự cố mỗi lần làm mới khi tình trạng kéo dài qua mép dữ liệu | test máy tính | `n06_ext` | Đã sửa đợt 4, chờ thử với CoreIOT |
| V05 | Trung bình | N06 chọn "24 giờ" nhưng chỉ thấy khoảng 83 phút dữ liệu | test máy tính | `n06_ext` | Đã sửa đợt 4, chờ thử với CoreIOT |
| V06 | Trung bình | Mất Internet nhưng còn Wi-Fi: `mqtt.connect()` chặn luồng mạng, làm web và nhịp gửi tới Node 2 khựng | đọc mã, cần đo | `hil/web_tc.py --no-internet` | Đã sửa đợt 5, chờ đo trên kit |
| V07 | Trung bình | Một kết nối HTTP gửi chậm có thể chặn luồng mạng, không cần mật khẩu | đọc mã, cần đo | `hil/web_tc.py --dos` | Đã sửa đợt 5, chờ đo trên kit |
| V08 | Trung bình | Lệnh Serial thử nghiệm có sẵn trong firmware chính thức; `sim heat -40` làm hệ thống không thấy cháy thật | đọc mã | `static` S15 | Đã sửa đợt 1, chờ nghiệm thu |
| V09 | Trung bình | Phòng tối bị coi là cảm biến ánh sáng hỏng, có thể gửi notification "cảm biến lỗi" mỗi đêm | đọc mã, cần đo | `light_health`, `static` S21, `hil/serial_tc.py --interactive` | Đã sửa 16/12/2026, chờ đo trên kit |
| V10 | Trung bình | DHT20 đọc > 85 °C bị coi là hỏng; DHT20 hỏng khi đang PRE_ALARM không leo thang lên FIRE | test máy tính | `fire_logic_ext`, `static` S20 | Đã sửa đợt 2, chờ đo trên kit |
| V11 | Thấp | ESP-NOW không mã hóa: thiết bị lạ giả được "phòng trống" (để RuleChain tắt điện) hoặc giả FIRE (Node 2 kêu) | đọc mã | `static` S14 | Chưa sửa |
| V12 | Thấp | Node 2 dò kênh mất tới ~3,9 s, sát TWDT 5 s; trong lúc dò không gửi PIR | đọc mã, cần đo | `static` S22 | Đã sửa đợt 1, chờ nghiệm thu |
| V13 | Thấp | Nhật ký cắt ở 59 byte: mất đuôi câu, có câu bị cắt giữa ký tự tiếng Việt | test máy tính | `app_logic`, `static` | Đã sửa đợt 1, chờ nghiệm thu |
| V14 | Thấp | Tranh chấp thời gian: callback ESP-NOW ghi sau khi đã lấy `now` → báo mất Node 2 giả | test máy tính | `app_logic` | Đã sửa đợt 1, chờ nghiệm thu |
| V15 | Thấp | Web không giới hạn số lần đoán mật khẩu | đọc mã | `hil/web_tc.py --brute` | Chưa sửa |
| V16 | Thấp | Mật khẩu web mặc định trong `secrets.h.example` | đọc mã | `static` S12 | Đã sửa đợt 1, chờ nghiệm thu |
| V17 | Thấp | OTA hỏng nếu server trả HTTP chunked | đọc mã | `static` S23 | Đã sửa đợt 1, chờ nghiệm thu |
| V18 | Thông tin | MQTT 1883 không TLS, `setInsecure()`, Basic Auth qua HTTP | đã ghi trong README | `static` S16 | Chưa sửa |
| V19 | Thông tin | Khi phòng "trống", thiết bị bật từ xa bị RuleChain tắt lại trong ≤ 5 s | đọc mã | — | Chưa sửa |
| V20 | Thấp | BLE tới Node 2 (T03) không ghép cặp, không mã hóa: thiết bị lạ giả Node 2 cùng `ROOM_ID` gửi được "có người" giả | đọc mã | `static` S38 | Chưa sửa (thêm 04/12/2026) |

Theo mức độ ảnh hưởng tới điểm và vấn đáp: **V01, V02, V03** nên sửa trước khi quay video. V04, V05 ảnh hưởng trực tiếp minh chứng N06. Các mục còn lại có thể sửa, hoặc ghi vào mục Hạn chế (5.2) của báo cáo.

---

## V01. Bật đèn làm phòng kẹt ở PRE_ALARM — Cao

**Vị trí:** `fire_logic.cpp`, cuối `fire_step()`. Giá trị nền ánh sáng chỉ được cập nhật khi đang `WARMUP`/`NORMAL` **và** không có dấu hiệu `IND_LIGHT`.

**Cơ chế:** khi bật đèn trần hoặc bật đèn LED RGB của chính Node 1 (lệnh `lamp`), ánh sáng tăng hơn 600 so với nền → `IND_LIGHT` → PRE_ALARM. Ánh sáng giữ nguyên nên `IND_LIGHT` không bao giờ tắt. Ở PRE_ALARM, nền không được cập nhật. `last_ind_ms` liên tục được làm mới, nên phòng **không bao giờ** về NORMAL.

**Hậu quả:**
- Telemetry gửi mỗi 1 s thay vì 5 s, LED vàng nháy và LCD báo "CANH BAO anh sang" suốt buổi tối.
- Dấu hiệu ánh sáng luôn được coi là "vừa xảy ra", nên chỉ cần nhiệt tăng 3 °C trong 10 s (máy sấy tóc, ấm đun nước gần cảm biến) là **FIRE giả**: ngắt điện và khóa thiết bị.
- N06 sinh sự cố "Cảnh báo sớm" liên tục (xem V04).

**Kiểm chứng:** `fire_logic_ext`: bật đèn rồi chờ 2 phút vẫn PRE_ALARM; bật đèn 10 phút rồi dùng máy sấy thì FIRE. Trên kit: `serial_tc.py` (bước V01, `sim light 1200` trong 150 s).

**Hướng sửa (chọn một):**
- Ở PRE_ALARM, nếu chỉ có `IND_LIGHT` mà ánh sáng **ổn định** (độ lệch giữa các mẫu nhỏ) quá `confirm_ms`, thì cập nhật nền theo giá trị mới và về NORMAL. Ngọn lửa thật thì chập chờn, đèn thì ổn định.
- Hoặc: Node 1 tự biết khi nào nó bật đèn LED / nhận lệnh `lamp`, và dựng lại nền ngay sau lệnh đó.

Cả hai cách đều phải thêm unit test, và giữ nguyên 9 test cũ.

**Đã sửa (đợt 2, 18/11/2026):** `fire_logic.cpp`: khi đang có dấu hiệu LIGHT mà ánh sáng đứng yên (lệch < `light_steady_band` = 150) trong `light_settle_ms` = 60 s thì mức đó thành nền mới. Đèn bật → PRE_ALARM → NORMAL sau ~75 s. Ánh sáng chập chờn ±400 (lửa) không bao giờ đứng yên nên vẫn là dấu hiệu. Test: `fire_logic_ext` (đèn, đèn có nhiễu ±60, đèn 10 phút + máy sấy, lửa chập chờn 80 s + nhiệt, lửa trên nền đèn, TC 2.6).

## V02. Hai phòng nghe lẫn gói ESP-NOW của nhau — Cao

**Vị trí:** `common/room_link.h` (không có trường mã phòng), `comm.cpp` `on_link_data()`, `node2_door_sensor/src/main.cpp` `on_data()`. Cả hai node gửi broadcast và nhận gói của **bất kỳ** thiết bị nào có cùng magic.

**Hậu quả khi lắp từ hai phòng trở lên** (đúng kịch bản F08, "dùng cho nhiều phòng"):
- Node 1 phòng A nhận PIR của Node 2 phòng B. Chuyển động ở phòng B khiến phòng A không bao giờ "trống"; ngược lại, gói `motion=0` của phòng B có thể làm phòng A bị coi là trống.
- Hai chuỗi `seq` trộn lẫn làm `node2_lost` vô nghĩa.
- Node 2 phòng B kêu báo cháy theo FIRE của phòng A.

**Hướng sửa:** thêm `room_id` (hoặc MAC của Node 1) vào gói, cấu hình trong `config.h` của mỗi node, và bỏ qua gói khác phòng. Tốt hơn nữa là ghép cặp unicast theo MAC, kèm mã hóa ESP-NOW (giải quyết luôn V11). Khi sửa, đổi `ROOM_LINK_VERSION` thành 2.

**Ghi chú:** nếu demo chỉ có một phòng thật thì lỗi không lộ ra. Nhưng nếu được hỏi "lắp cho cả tầng thì sao?", đây là câu trả lời cần có sẵn.

**Đã sửa (đợt 3, 18/11/2026):** Gói ESP-NOW phiên bản 2 (`ROOM_LINK_VERSION` = 2, 18 byte) có thêm `room_id`. `room_link_for_room()` kiểm tra định dạng + đúng phòng; Node 1 (`on_link_data`) và Node 2 (`on_data`) chỉ nhận gói cùng `ROOM_ID`, kiểm tra thêm `node_id` (Node 1 chỉ nhận PRESENCE từ node 2, Node 2 chỉ nhận ROOM_STATE từ node 1). Gói phiên bản 1 bị từ chối. `ROOM_ID` đặt trong hai file `config.h`, có `static_assert` 1..65535; `static_checks.py` S36 báo FAIL nếu hai file lệch. Node 1 đếm gói phòng khác (`foreign` trong lệnh `status`) và gửi `room_id` làm client attribute. V11 (mã hóa, xác thực) chưa làm.

## V03. RPC `otaUrl` nạp firmware tùy ý — Cao (bảo mật)

**Vị trí:** `comm.cpp` `rpc_ota_url()`: chấp nhận URL bất kỳ (http hoặc https); `sha256` là tùy chọn, thiếu thì vẫn cài.

**Hậu quả:** bất kỳ ai gửi được RPC tới thiết bị (tài khoản tenant, customer được gán dashboard có widget RPC, hoặc RuleChain bị sửa) đều có thể nạp firmware tùy ý. Cả khi có `sha256`, giá trị này do chính người gửi cung cấp. Nó chỉ chống lỗi đường truyền, không chống giả mạo. Thiết bị này điều khiển relay nguồn điện nên rủi ro là thật.

**Hướng sửa:**
1. Bọc `otaUrl` trong `#ifdef ENABLE_OTA_URL_RPC`, mặc định tắt trong bản nộp/demo; OTA chính đi qua cơ chế firmware của CoreIOT.
2. Nếu vẫn giữ: bắt buộc `sha256`, và chỉ nhận URL bắt đầu bằng `COREIOT_FW_BASE`.
3. Ghi vào báo cáo: OTA chưa ký số firmware (không có secure boot / signed image).

**Đã sửa (đợt 1, 18/11/2026):** `otaUrl` bọc trong `#ifdef ENABLE_OTA_URL_RPC` (mặc định tắt, trả `unknown_method`); khi bật: URL phải bắt đầu bằng `COREIOT_FW_BASE/`, bắt buộc `version` và `sha256` 64 hex. README ghi rõ firmware chưa ký số.

## V04. N06 nhân bản sự cố — Trung bình

**Vị trí:** `n06-dashboard/index.html`, `detect()`. Các biến `prev` (state), `hot`, `f0`, `on`, `forgot` khởi tạo ở trạng thái "bình thường", nên điểm dữ liệu **đầu tiên** của cửa sổ luôn được coi là vừa chuyển trạng thái.

**Cơ chế:** trang lấy `limit=1000` điểm mới nhất. Sau mỗi lần làm mới (10 s), mép cũ của cửa sổ dịch đi. Nếu tại mép đó phòng đang PRE_ALARM / FIRE / nhiệt > 35 °C / lỗi cảm biến / mất Node 2, `detect()` sinh sự cố mới với `ts` mới. `id` = thiết bị + loại + `ts` nên không bị khử trùng lặp. Có bật "Ghi sự cố lên CoreIOT" thì các sự cố trùng còn bị ghi lên server.

**Kiểm chứng:** `n06_ext`: một đợt PRE_ALARM kéo dài sinh 3 sự cố sau 3 lần làm mới; lỗi cảm biến và nhiệt cao cũng vậy. Kết hợp với V01, trang N06 sẽ đầy sự cố giả, làm hỏng chính minh chứng N06.

**Hướng sửa:** chỉ tạo sự cố khi thấy **chuyển trạng thái thật** (có điểm trước đó trong dữ liệu). Với điểm đầu cửa sổ, coi `prev` là "không rõ" và bỏ qua. Hoặc tải thêm một điểm trước `startTs` để biết trạng thái trước đó.

**Đã sửa (đợt 4, 18/11/2026):** `detect()` khởi tạo mọi phát hiện dạng chuyển trạng thái (PRE_ALARM, FIRE, nhiệt cao, lỗi cảm biến, mất Node 2, quên tắt thiết bị) từ mẫu ĐẦU TIÊN của khoảng dữ liệu, nên mẫu đầu không còn bị coi là "bắt đầu sự cố" với dấu thời gian trượt theo cửa sổ. Tình trạng đã có từ trước khoảng dữ liệu được hiện riêng ("Đang diễn ra từ trước khoảng này", `ongoingAtStart()`). Test: `n06_ext` (cửa sổ trượt, cửa sổ chứa thời điểm bắt đầu, PRE_ALARM lặp lại).

## V05. N06 chỉ thấy khoảng 83 phút dữ liệu — Trung bình

`limit=1000` với telemetry 5 s/bản tin tương đương 83 phút (17 phút khi đang cảnh báo, 1 s/bản tin). Trong khi đó, mặc định trang chọn **24 giờ**, có cả 7 ngày. Sự cố cũ hơn khoảng 1,4 giờ không được phát hiện, trừ khi đã lưu từ lần mở trang trước.

**Hướng sửa:** phân trang theo thời gian (gọi lặp với `endTs` lùi dần), hoặc dùng `agg` cho các khóa số và chỉ lấy đầy đủ các khóa trạng thái. Ít nhất phải ghi rõ trên giao diện khoảng thời gian thực sự đã tải.

**Đã sửa (đợt 4, 18/11/2026):** `fetchSeries()` tải theo trang (5000 điểm/trang, giới hạn riêng từng khóa như API CoreIOT), mỗi khóa tối đa 60 000 điểm; vượt thì trang ghi rõ "Chỉ tải được dữ liệu từ …". Lần làm mới sau chỉ tải phần mới (chồng 30 s, `mergeRaw()` bỏ trùng), đổi khoảng thời gian thì tải lại. Thanh trạng thái ghi khoảng và số điểm đã tải. Khi thử với 24 giờ dữ liệu (155 520 điểm) phát hiện thêm lỗi `Math.max(...mảng)` làm tràn ngăn xếp trong `detect()`, đã sửa và có test. Thử đầu-cuối với máy chủ CoreIOT giả: lần đầu 28 lần gọi API, mỗi lần làm mới 1 lần gọi, số sự cố không đổi qua các lần làm mới.

## V06. Mất Internet làm luồng mạng khựng — Trung bình, cần đo

`comm_task` gọi `mqtt.connect()` mỗi 5 s khi chưa kết nối. Nếu Wi-Fi còn mà Internet mất, việc phân giải DNS và kết nối TCP có thể **chặn vài giây**. Trong lúc đó `web_loop()` và `espnow_tick()` (cùng vòng lặp) không chạy: trang web local chậm, Node 2 nhận trạng thái FIRE trễ.

Lõi an toàn ở core 1 **không** bị ảnh hưởng: ngắt điện vẫn ≤ 100 ms.

**Đo:** rút dây WAN của router, chạy `web_tc.py --no-internet --latency 100`. Ghi kết quả vào TC8.

**Hướng sửa:** tách web và ESP-NOW sang task riêng, hoặc dùng kết nối không chặn và tăng dần thời gian chờ thử lại (backoff).

**Đã sửa (đợt 5, 18/11/2026):** Nhịp ESP-NOW tới Node 2 chuyển sang `esp_timer` 200 ms (`espnow_tick`), không còn nằm trong vòng lặp `comm_task`, và là nơi duy nhất gửi nhịp (OTA cũng không gọi nữa). Web chuyển sang server bất đồng bộ (xem V07), nên `mqtt.connect()` bị chặn không còn ảnh hưởng web. Kết nối lại MQTT: thời gian chờ CONNACK 5 s (mặc định 15 s), socket 5 s, khoảng thử lại giãn dần 5 s → 60 s, nhớ IP của CoreIOT để không hỏi DNS mỗi lần. Static S24, S27, S28. **Chưa đo trên kit** (`web_tc.py --no-internet`).

## V07. Kết nối HTTP chậm chặn luồng mạng — Trung bình, cần đo

`WebServer` của Arduino xử lý từng client một, trong chính `comm_task`. Một client mở kết nối rồi gửi header thật chậm có thể giữ vòng lặp. Việc này xảy ra **trước** bước kiểm tra mật khẩu, nên ai trong mạng KTX cũng làm được.

**Đo:** `web_tc.py --dos`. **Hướng sửa:** đặt timeout đọc ngắn hơn, hoặc dùng `ESPAsyncWebServer`; ghi vào mục Hạn chế.

**Đã sửa (đợt 5, 18/11/2026):** Thay `WebServer` (đồng bộ, chạy trong `comm_task`) bằng `ESPAsyncWebServer` 3.12.1 + `AsyncTCP` 3.5.0: mỗi kết nối xử lý theo sự kiện trong luồng AsyncTCP, một kết nối gửi header chậm không chặn kết nối khác. Giữ nguyên Basic Auth, chỉ-POST, header `X-Room-Req`, không CORS (S11). Firmware tăng lên 78,9 % vùng app (< 85 %). Static S26. **Chưa đo trên kit** (`web_tc.py --dos`).

## V08. Lệnh Serial thử nghiệm trong firmware chính thức — Trung bình

`main.cpp`: `sim heat`, `sim light`, `hang`, `reboot` luôn có sẵn qua cổng USB. `sim heat -40` trừ 40 °C khỏi mọi số đo, khiến đám cháy thật không được phát hiện. Nếu quên `sim off`, độ lệch còn nguyên cho tới khi reset.

**Hướng sửa:** bọc trong `#ifdef ENABLE_TEST_CMDS` (bật khi đo Chương 4, tắt khi nộp). Khi đang giả lập, LCD và telemetry hiện cờ `SIM` để không ai nhầm.

**Đã sửa (đợt 1, 18/11/2026):** `sim`, `hang`, `reboot` chỉ có khi build với `-DENABLE_TEST_CMDS` (env `yolo_uno_test`). Giá trị `sim` âm hoặc ngoài khoảng bị từ chối. Telemetry `sim: true`, LCD `SIM`, web "ĐANG GIẢ LẬP"; bản thử nghiệm gửi `test_build: true`.

## V09. Phòng tối bị coi là cảm biến hỏng — Trung bình, cần đo

`sensors.cpp`: giá trị thô ≤ 5 **hoặc** ≥ 4090 kéo dài 10 s được coi là dây tuột. Nếu cảm biến của kit cho giá trị gần 0 khi tối, mỗi lần tắt đèn đi ngủ sẽ có "LỖI cảm biến LIGHT". Kéo theo đó: alarm *Sensor fault*, notification T13, LED vàng nháy, và lõi an toàn chuyển sang chế độ suy giảm (chỉ cần nhiệt tăng nhanh là báo cháy).

**Đo:** `serial_tc.py --interactive` (che cảm biến). Nếu đúng như vậy, chỉ coi "dính biên trên" (≥ 4090) là lỗi, hoặc dùng điện trở kéo để phát hiện dây tuột.

**Đã sửa (16/12/2026).** Trên kit, che cảm biến cho `L` khoảng 170–260 và tăng khi sáng hơn (`LIGHT_INVERT = 0`), nên phía tối là giá trị thấp. `light_health.h`: phía tối luôn là số đo hợp lệ; chỉ dính trần phía sáng (≥ 4090, hoặc ≤ 5 khi `LIGHT_INVERT = 1`) liên tục 60 s mới là lỗi. Ngọn lửa, đèn pin hay nắng chiếu thẳng hiếm khi giữ đúng trần lâu như vậy. Test: `test/host/light_health_test.cpp` (14 kiểm tra, gồm 8 giờ tối liên tục), S21; Node 1 ảo mô phỏng cảm biến chập bằng giá trị 4095.

**Còn lại:** dây tín hiệu tuột mà ADC trôi về phía tối thì không phân biệt được với phòng tối, nên không còn báo lỗi; khi đó phát hiện cháy dựa vào ngưỡng nhiệt tuyệt đối (≥ 50 °C). Muốn phát hiện cả trường hợp này cần thêm điện trở kéo lên và đo trên kit.

## V10. DHT20 trong đám cháy — Trung bình

- `TEMP_PLAUSIBLE_MAX = 85`: số đo > 85 °C bị coi là **đọc lỗi**. Đám cháy thật ở gần cảm biến có thể vượt 85 °C. Sau 3 lần, `temp_ok = false` và lõi an toàn mất nguồn nhiệt.
- Nguyên tắc "thiếu cảm biến thì nhạy hơn" chỉ áp dụng cho cảm biến ánh sáng. Nếu DHT20 chết **trong lúc đang có dấu hiệu ánh sáng** (PRE_ALARM), hệ thống giữ PRE_ALARM mãi (`fire_logic_ext` xác nhận).

**Hướng sửa:** DHT20 chỉ đo tới 80 °C, nên số đọc vượt dải (nhưng checksum/trạng thái đọc vẫn OK) nên được coi là `HEAT_ABS` thay vì lỗi: báo nhầm cháy an toàn hơn bỏ sót. DHT20 mất khi đang PRE_ALARM thì leo thang lên FIRE. Phải thêm unit test.

**Đã sửa (đợt 2, 18/11/2026):** `fire_logic.cpp`: DHT20 chuyển từ hoạt động sang lỗi trong lúc PRE_ALARM có dấu hiệu ánh sáng gần đây → FIRE với nguyên nhân mới `sensor_lost_in_alarm` (`FC_SENSOR_LOST`). DHT20 hỏng khi phòng bình thường, hoặc đã hỏng trước khi có ánh sáng, hoặc khi chỉ có đèn đã học → không báo cháy. `TEMP_PLAUSIBLE_MAX` = 125 °C: số đo > 85 °C là nhiệt nguy hiểm, không phải lỗi. Bất biến fuzz bổ sung: FIRE do mất cảm biến chỉ xảy ra khi DHT20 vừa lỗi trong PRE_ALARM.

## V11. ESP-NOW không mã hóa, không xác thực — Thấp

Thiết bị ESP32 bất kỳ ở gần có thể gửi gói `LINK_PRESENCE motion=0` liên tục, khiến phòng bị coi là "trống" và RuleChain tắt điện. Hoặc gửi `LINK_ROOM_STATE = FIRE`, khiến Node 2 kêu báo cháy giả. Muốn khai thác cần ở gần phòng và biết định dạng gói (mã nguồn công khai trên GitHub).

**Hướng sửa:** dùng chung cách sửa với V02 (peer unicast + PMK/LMK).

## V20. BLE không ghép cặp, không mã hóa — Thấp

Thêm cùng T03 (04/12/2026). Node 1 chọn Node 2 theo manufacturer data chứa `ROOM_ID` và chỉ nhận gói PRESENCE đúng phòng (cùng hàm `presence_rx()` với ESP-NOW), nên hai phòng cạnh nhau không nhận nhầm. Nhưng kết nối không ghép cặp và không mã hóa:
- Một thiết bị BLE bất kỳ quảng bá đúng manufacturer data và gửi `motion=1` liên tục sẽ làm phòng luôn "có người", nên RuleChain không tắt thiết bị (ngược chiều với V11, nơi kẻ giả gửi "phòng trống").
- Ai kết nối được tới Node 2 cũng ghi được `ROOM_STATE = FIRE` vào đặc tính trạng thái, làm buzzer ở cửa kêu giả.
- Ai ở gần cũng đọc được trạng thái có người / không có người.

Báo cháy không bị ảnh hưởng: lõi an toàn của Node 1 không dùng dữ liệu từ Node 2.

**Hướng sửa:** bật bonding với passkey cố định (`NimBLEDevice::setSecurityAuth(true, true, true)` + `setSecurityPasskey`), đặt quyền `READ_ENC`/`WRITE_ENC` cho hai đặc tính, và lưu địa chỉ Node 2 đã ghép cặp ở Node 1. Cần kit thật để thử quy trình ghép cặp lần đầu.

## V12. Node 2 dò kênh lâu — Thấp, cần đo

`WiFi.scanNetworks()` mặc định dùng tới 300 ms/kênh × 13 kênh, tức có thể tới ~3,9 s, trong khi TWDT là 5 s. Khi Node 1 im lặng quá 10 s, Node 2 dò lại mỗi 10 s. Mỗi lần dò không gửi PIR, nên Node 1 có thể báo mất Node 2 xen kẽ.

**Hướng sửa:** `scanNetworks(false, false, false, 120)`, hoặc chỉ dò các kênh 1, 6, 11 trước.

**Đã sửa (đợt 1, 18/11/2026):** `scanNetworks(false, false, false, 120, 0, WIFI_SSID)`: 120 ms/kênh (~1,6 s), chỉ lấy SSID cần tìm.

## V13. Nhật ký bị cắt ở 59 byte — Thấp

`EventRec.text[60]`; 6 câu `event_log` dài hơn 59 byte UTF-8 (tiếng Việt có dấu chiếm 2–3 byte/ký tự):
- Mất phần đuôi, ví dụ "…khởi động lại, cô lập" thành "…khởi động lại, cô".
- Có câu bị cắt **giữa ký tự**, ví dụ "WATCHDOG: light treo khi giữ bus I2C -> khởi động l", tạo ra chuỗi UTF-8 hỏng gửi lên CoreIOT và N06.

**Hướng sửa:** tăng lên 96 byte (32 bản × 36 byte = thêm khoảng 1,2 KB RAM), hoặc lùi điểm cắt về ranh giới ký tự UTF-8.

**Đã sửa (đợt 1, 18/11/2026):** `EventRec.text[96]`; khi `vsnprintf` cắt cụt thì `utf8_trim_tail()` (`utf8_util.h`) bỏ ký tự cuối dở dang. Test: `test/utf8_util_test.cpp`.

## V14. Tranh chấp thời gian khi kiểm tra Node 2 — Thấp

`check_node2()` (core 1) và `build_state_json()` (core 0) lấy `now = millis()` **trước** khi đọc `node2_rx_ms`. Nếu callback ESP-NOW ghi giá trị mới giữa hai bước, `now - node2_rx_ms` âm và tràn thành số rất lớn. Khi đó firmware báo "Mất liên lạc ESP-NOW với Node 2" trong 250 ms: sinh sự kiện, có thể kéo theo alarm *Sensor fault* và notification. Hiếm, nhưng sửa rất rẻ: dùng hiệu có dấu `(int32_t)(now - rx) > TIMEOUT`, hoặc lấy `now` sau khi đọc dữ liệu.

**Đã sửa (đợt 1, 18/11/2026):** `check_node2()` và `build_state_json()` đọc dữ liệu trước rồi mới lấy `millis()`; `vacant_seconds()` và `check_node2()` so sánh hiệu có dấu `(int32_t)(now - rx)`.

## V15–V18. Bảo mật web / mạng — Thấp

- **V15:** đăng nhập web không giới hạn số lần thử; đo được tốc độ dò mật khẩu bằng `web_tc.py --brute`.
- **V16:** mật khẩu mặc định `doi-mat-khau-nay` nằm trong file mẫu công khai. `static_checks.py` báo lỗi nếu `common/secrets.h` còn giữ nguyên giá trị này.
- **V17:** `ota_download()` đọc thẳng `getStreamPtr()`. Nếu server trả `Transfer-Encoding: chunked`, dữ liệu chứa cả header của từng chunk: có checksum thì báo `checksum_mismatch`, không có thì cài lỗi. Server CoreIOT nhiều khả năng trả `Content-Length`, nhưng nên ghi lại khi thử TC7.
- **V18:** MQTT cổng 1883 không TLS (access token đi dạng rõ trong mạng KTX; ai bắt được token có thể đóng giả thiết bị và gửi telemetry FIRE giả), OTA https dùng `setInsecure()`, Basic Auth qua HTTP. Đã ghi một phần trong README; nên bổ sung ý MQTT vào mục Giới hạn.

- **V16 — đã sửa (đợt 1, 18/11/2026):** `secrets.h.example` để `WEB_PASS ""`; `web.cpp` có `static_assert` chặn mật khẩu rỗng, < 10 ký tự, `doi-mat-khau-nay`.
- **V17 — đã sửa (đợt 1, 18/11/2026):** `ota_download()` dùng `HTTPClient::writeToStream()` với một `Stream` đích (`OtaSink`) ghi flash + băm; hàm này tự giải mã chunked. Vẫn hủy khi báo cháy và giữ MQTT/ESP-NOW sống.

## V19. Thiết bị bật từ xa bị tắt lại khi phòng "trống" — Thông tin (thiết kế)

Script filter của RuleChain gửi `allOff` ở **mỗi** bản tin telemetry khi `vacant_s ≥ vacant_off_s` và còn thiết bị bật. Người ở ngoài bật ổ cắm từ dashboard (ví dụ để sạc trước khi về) sẽ bị tắt lại sau ≤ 5 s. Có thể chấp nhận, nhưng nên nêu trong báo cáo, hoặc thêm thời gian ân hạn sau lệnh bật thủ công.
