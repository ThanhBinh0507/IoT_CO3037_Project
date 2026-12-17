# Thiết lập CoreIOT

Tài liệu này đi qua phần nền tảng: device profile và dashboard (T11), RuleChain (T12), notification (T13, đã cấu hình, không đăng ký điểm), OTA (T14). Giao diện CoreIOT dựa trên ThingsBoard; tên menu có thể khác đôi chút theo phiên bản. Sau khi làm xong, export cấu hình vào thư mục [`coreiot/`](../coreiot/README.md) làm minh chứng.

## 1. Device profile và device

1. **Profiles → Device profiles → +**: tên `KTX-Room`, transport MQTT mặc định, rule chain chọn rule chain sẽ tạo ở mục 3 (có thể gán sau).
2. **Entities → Devices → +**: tên `Phong-A101`, profile `KTX-Room`. Mở device, **Copy access token**, dán vào `common/secrets.h`.
3. Tab **Attributes → Server attributes → +**: `vacant_off_s` = `600` (giây). Khi quay video demo, đổi thành `60`.

Chưa có kit: chạy Node 1 ảo `python3 tools/virtual_node1.py` với `COREIOT_TOKEN_NODE1=<token>` (README, mục Node 1 ảo); các bước sau đây làm được y hệt. Có kit: nạp Node 1. Device chuyển sang **Active**; tab **Latest telemetry** có `temperature`, `humidity`, `light`, `state`, `fan`, `outlet`, `vacant_s`, `node2_online`...

### Dữ liệu thiết bị gửi lên

| Khóa | Kiểu | Ý nghĩa |
|---|---|---|
| `temperature`, `humidity` | số | Có mặt khi DHT20 hoạt động |
| `light` | 0–4095 | Lớn hơn = sáng hơn |
| `state` | chuỗi | `WARMUP`, `NORMAL`, `PRE_ALARM`, `FIRE` |
| `cause` | chuỗi | Lý do chuyển trạng thái, ví dụ `heat_absolute`, `fire_confirmed`, `local_ack` |
| `fire` | bool | Đang báo cháy |
| `fan`, `outlet`, `lamp` | bool | Trạng thái thiết bị |
| `curtain` | 0–100 | % mở cửa sổ |
| `motion`, `vacant_s` | bool, số | Chỉ có khi Node 2 đang kết nối |
| `node2_online`, `node2_rx`, `node2_lost` | | Liên kết ESP-NOW |
| `faults`, `fault_names` | số, chuỗi | Bitmask lỗi: bit 0 DHT20, 1 ánh sáng, 2 LCD/IR, 3 Node 2 |
| `event` | chuỗi | Nhật ký sự kiện (mỗi sự kiện một bản ghi) |
| `fw_state`, `current_fw_version` | | Tiến trình OTA |

### RPC thiết bị hỗ trợ

| Method | Params | Trả về |
|---|---|---|
| `setFan`, `setOutlet`, `setLamp` | `true`/`false` | `{"ok":..., "value":...}`; `ok:false, error:"fire_alarm_lock"` khi đang báo cháy |
| `setCurtain` | 0–100 | như trên |
| `getFan`, `getOutlet`, `getLamp`, `getCurtain` | | giá trị trần (cho widget switch/slider) |
| `allOff` | `{"source":"rulechain"}` (tùy chọn) | tắt quạt, ổ cắm, đèn; nhật ký ghi "RuleChain: …" nếu `source` là `rulechain`, ngược lại "CoreIOT: …" |
| `getState` | | toàn bộ trạng thái |
| `otaUrl` | `{"url":"https://...", "version":"1.0.1", "sha256":"<64 ký tự hex, tùy chọn>"}` | OTA dự phòng. Thiếu `version` → `{"ok":false,"error":"missing_version"}` |

Không có RPC tắt báo cháy: báo cháy chỉ xác nhận được tại chỗ.

## 2. Dashboard (T11)

**Dashboards → + → Phòng KTX**. Tạo **entity alias** `Phòng` kiểu *Entity from dashboard state* hoặc *Device type = KTX-Room* với entity selector, để cùng một dashboard dùng cho nhiều phòng (đây là phần "template" của T11; nhắc rõ trong báo cáo).

### Phòng thứ hai để chứng minh "template"

1. Tạo device `Phong-A102`, profile `KTX-Room`, copy access token.
2. Trên máy tính: `pip install paho-mqtt`, `export COREIOT_TOKEN_A102=<token>`, `python3 tools/sim_room.py`. Script gửi telemetry cùng khóa với Node 1 mỗi 5 s và trả lời RPC `setFan`/`getFan`/…/`allOff`. Telemetry có thêm `simulated: true`.
3. Entity alias của dashboard chọn theo device profile `KTX-Room`; thêm widget **Entity selector** (hoặc bảng *Entities* với action "đổi state") để chuyển A101 ↔ A102 mà không sửa widget nào.
4. Minh chứng: video quay cùng một dashboard hiển thị A101 rồi A102, bật quạt ở A102 thấy log `RPC setFan(...)` trong terminal.

Báo cáo ghi rõ A102 là thiết bị giả lập. Nhóm nên hỏi thầy "template" trong T11 có ý chỉ *solution template* của CoreIOT hay không; nếu có, làm thêm theo hướng đó.

Widget gợi ý:

| Widget | Dữ liệu | Ghi chú |
|---|---|---|
| Value card / HTML card | `state`, `cause` | Đổi màu theo `state` (xanh NORMAL, vàng PRE_ALARM, đỏ FIRE) |
| Gauge | `temperature`, `humidity` | |
| Time series chart | `temperature`, `light` | Dùng trong Chương 4 để minh họa lúc phát hiện |
| Switch control ×3 | RPC `setFan`/`getFan`, `setOutlet`/`getOutlet`, `setLamp`/`getLamp` | Trong cài đặt widget đổi tên method mặc định `setValue`/`getValue` |
| Slider / knob | RPC `setCurtain`/`getCurtain` | 0–100 |
| Value card | `vacant_s`, `motion`, `node2_online` | |
| Value card | `espnow_online`, `ble_online`, `ble_rx` | Hai đường tới Node 2 (T06, T03): demo tắt một đường mà Node 2 vẫn online |
| Alarms table | alarm của device | Hiện alarm Fire, High temperature, Sensor fault |
| Timeseries table | `event` | Nhật ký sự kiện |
| Value card | `current_fw_version`, `fw_state` | Theo dõi OTA |

## 3. RuleChain (T12)

**Rule chains → +** tên `KTX-Room`, gán vào device profile `KTX-Room`. Bắt đầu từ bản sao của Root Rule Chain (giữ các node *Save timeseries*, *Save attributes*, *RPC*), sau đó thêm sau nhánh **Post telemetry** của node *Message Type Switch*:

### 3.1 Tự tắt thiết bị khi phòng trống

```
Message Type Switch --Post telemetry--> [Originator attributes] --> [Script filter: phòng trống] --True--> [Script transform: allOff] --> [RPC call request]
```

- **Originator attributes**: server attributes `vacant_off_s` (được thêm vào metadata với tiền tố `ss_`).
- **Script filter** (TBEL hoặc JavaScript):

```js
var limit = metadata.ss_vacant_off_s != null ? parseInt(metadata.ss_vacant_off_s) : 600;
return msg.vacant_s != null && msg.vacant_s >= limit
    && (msg.fan == true || msg.outlet == true || msg.lamp == true)
    && msg.state != "FIRE";
```

- **Script transformation**:

```js
var newMsg = { method: "allOff", params: { source: "rulechain" } };
metadata.oneway = "true";
return { msg: newMsg, metadata: metadata, msgType: "RPC_CALL_FROM_SERVER_TO_DEVICE" };
```

- **RPC call request**: timeout 30 s.

Telemetry chỉ có `vacant_s` khi Node 2 đang kết nối, nên mất Node 2 thì RuleChain không tự tắt (tránh tắt nhầm khi không biết có người hay không).

`vacant_s` là thời gian **không có chuyển động trước PIR**, không phải "chắc chắn không có người". Người ngồi yên có thể bị coi là vắng; giá trị `vacant_off_s` và vị trí đặt PIR đang chờ nhóm quyết (README, mục Giới hạn).

### 3.2 Alarm

```
Post telemetry --> [Script filter: msg.fire == true] --True--> [Create alarm: Fire, CRITICAL]
                                                     --False-> [Clear alarm: Fire]
Post telemetry --> [Script filter: msg.temperature > 35] --True--> [Create alarm: High temperature, MAJOR]
                                                          --False-> [Clear alarm: High temperature]
Post telemetry --> [Script filter: msg.faults > 0]    --True--> [Create alarm: Sensor fault, WARNING]
                                                     --False-> [Clear alarm: Sensor fault]
```

Script filter cho nhiệt độ cần kiểm tra khóa tồn tại: `return msg.temperature != null && msg.temperature > 35;`. Các bản tin chỉ chứa `event` hoặc `fw_state` không có các khóa này; với `fire` và `faults`, dùng `msg.fire != null` / `msg.faults != null` ở một filter đứng trước để không xóa alarm nhầm.

Trong *Create alarm*, bật **Use message alarm data** hoặc thêm details script trả về `{temperature: msg.temperature, cause: msg.cause}` để notification có số liệu.

## 4. Notification (T13, đã cấu hình, không đăng ký điểm)

**Notification center → Rules → +**:

- Trigger: **Alarm**, alarm types `Fire`, `High temperature`, `Sensor fault`; khi *created* và *severity changed*.
- Template: tiêu đề `${alarmType} tại ${alarmOriginatorName}`, nội dung `Mức ${alarmSeverity}. ${details}`.
- Người nhận: tài khoản nhóm; kênh **Web** và **Email** (thêm Telegram/Slack nếu CoreIOT cho phép).

Nếu tài khoản không có Notification center, dùng node **Send notification** (hoặc *To email* + *Send email*) ngay sau các node *Create alarm* trong RuleChain.

Minh chứng: chụp màn hình thông báo trên chuông web và email, kèm thời điểm.

## 5. OTA (T14)

Firmware tự xử lý OTA của CoreIOT qua shared attribute, không dùng thư viện ThingsBoard SDK.

### Cấu hình

`common/secrets.h` có `COREIOT_FW_BASE`, gốc URL tải firmware. Thử `"http://app.coreiot.io"` trước; nếu log báo `OTA lỗi: http_301`/`http_302` hoặc lỗi kết nối, đổi thành `"https://app.coreiot.io"`. Ghi lại scheme chạy được vào đây: **[nhóm điền sau khi thử]**.

### Các bước

1. Đổi `FW_VERSION` trong `node1_room_controller/include/config.h`, ví dụ `"1.0.1"` (tối đa 15 ký tự), và đổi một chi tiết nhìn thấy được (màu LED trạng thái) để video thấy rõ.
2. **Build** (không upload). File ở `node1_room_controller/.pio/build/yolo_uno/firmware.bin`.
3. **Advanced features → OTA updates → +**: title `smartroom-node1` (phải trùng `FW_TITLE`), version `1.0.1`, device profile `KTX-Room`, upload file `.bin`, **checksum algorithm SHA-256** (để CoreIOT tự tính). Firmware hỗ trợ SHA-256 và MD5; thuật toán khác bị từ chối với `fw_error = unsupported_checksum`.
4. Mở device `Phong-A101` → **Firmware** → chọn `smartroom-node1 1.0.1` → Save (hoặc gán cho cả device profile).

### Thiết bị làm gì

1. Nhận shared attribute `fw_title`, `fw_version`, `fw_size`, `fw_checksum`, `fw_checksum_algorithm`. Nếu bản tin cập nhật thiếu checksum, thiết bị hỏi lại đủ bộ một lần; vẫn thiếu thì báo `FAILED` / `missing_checksum`.
2. Báo `DOWNLOADING`, tải `<COREIOT_FW_BASE>/api/v1/<token>/firmware?title=...&version=...` theo khối 2 KB, vừa ghi vào phân vùng app còn lại vừa tính SHA-256. Trong lúc tải vẫn duy trì MQTT và nhịp ESP-NOW. Nhật ký chỉ ghi tên và phiên bản, không ghi URL (URL chứa access token).
3. Tải xong: báo `DOWNLOADED`. So hash với `fw_checksum` (không phân biệt hoa thường):
   - khớp → `VERIFIED` → chốt phân vùng → `UPDATING` → khởi động lại → báo `UPDATED` và `current_fw_version = 1.0.1`;
   - không khớp → hủy phân vùng mới, báo `FAILED` / `checksum_mismatch`, **không khởi động lại**, vẫn chạy bản cũ.
4. Các lỗi khác (`http_<mã>`, `size_mismatch`, `download_timeout`, `incomplete`, lỗi ghi flash) đều hủy phân vùng mới và giữ bản cũ.

Ràng buộc an toàn: không bắt đầu OTA khi đang báo cháy (`FAILED`, "dang bao chay, se thu lai sau"); nếu báo cháy xảy ra giữa lúc tải thì hủy (`fire_alarm_during_ota`) và tự thử lại khi về NORMAL.

**Không có rollback tự động.** Arduino-ESP32 2.0.x không bật app rollback của bootloader. Nếu sau khi khởi động lại phiên bản đang chạy không phải bản vừa ghi, thiết bị chỉ báo `FAILED` / `version_mismatch_after_boot`. Ghi điều này vào phần hạn chế của báo cáo.

### RPC `otaUrl` (tắt mặc định, V03)

Bản chính trả `{"ok": false, "error": "unknown_method"}` cho RPC `otaUrl`. Lý do: ai gửi được RPC tới thiết bị là nạp được firmware tùy ý, mà `sha256` lại do chính người gửi cung cấp. Đã xác nhận ngày 17/11/2026 rằng CoreIOT cho tải firmware qua `http://app.coreiot.io` (curl trả 404 khi chưa có gói, OTA thật qua Node 1 ảo thành công), nên không cần đường dự phòng này.

Nếu vẫn cần (ví dụ thử nghiệm), build với `-DENABLE_OTA_URL_RPC`. Khi đó `url` phải bắt đầu bằng `COREIOT_FW_BASE`, và `version`, `sha256` (64 ký tự hex) là bắt buộc; sai thì trả `bad_host`, `missing_version`, `missing_sha256` hoặc `bad_sha256`. Node 1 ảo tương ứng có tùy chọn `--enable-ota-url`.

### Server trả chunked (V17)

Firmware tải bằng `HTTPClient::writeToStream()`, hàm này tự giải mã `Transfer-Encoding: chunked`, nên OTA chạy được dù server trả `Content-Length` hay chunked. Khi làm TC7, ghi lại header server trả về (`curl -sI ...`) vào bảng đo.
