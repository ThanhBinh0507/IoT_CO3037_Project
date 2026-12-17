## 5.2. Hạn chế

Hệ thống đã hiện thực đủ các tính năng ở Mục 1.4 và chạy được trên kit với CoreIOT. Tuy vậy, khi thử nghiệm và rà soát mã nguồn, nhóm ghi nhận các hạn chế dưới đây. Mã V01–V20 tham chiếu tới bảng rà soát bảo mật trong `docs/security-review.md` của kho mã nguồn. Hướng khắc phục chi tiết trình bày ở Mục 5.3.

### 5.2.1. Phát hiện cháy

- **Không có cảm biến khói/khí.** Hệ thống phát hiện cháy chỉ dựa trên nhiệt độ (DHT20) và ánh sáng. Đám cháy âm ỉ, nhiều khói nhưng ít lửa và tăng nhiệt chậm có thể không được phát hiện kịp. Kit không có cảm biến MQ-2 hoặc tương đương.
- **Thời gian phát hiện phụ thuộc độ trễ của DHT20.** Mốc "ngắt điện trong ≤ 100 ms" tính từ lúc firmware *đã* kết luận có cháy, chưa tính thời gian không khí nóng tới được cảm biến. DHT20 được đọc mỗi 1,1 s và phản hồi nhiệt chậm (vài giây tới hàng chục giây tùy luồng khí).
- **Ánh sáng đứng yên được coi là đèn (V01).** Nguồn sáng tăng rồi giữ ổn định quá 60 s được học thành mức nền, để bật đèn phòng không gây báo động kéo dài. Một đám cháy cho ánh sáng đều như vậy là hiếm, nhưng khi đó hệ thống chỉ còn dựa vào nhiệt.
- **Không phát hiện được dây cảm biến ánh sáng bị tuột (V09).** Bản đầu coi giá trị ánh sáng rất thấp kéo dài 10 s là cảm biến hỏng, nên mỗi lần tắt đèn ban đêm sẽ báo "lỗi cảm biến". Nhóm đã sửa: phòng tối là số đo hợp lệ, chỉ giá trị dính trần phía sáng liên tục 60 s mới là lỗi. Đánh đổi là dây tín hiệu tuột (ADC trôi về gần 0) không còn phân biệt được với phòng tối; khi đó phát hiện cháy chỉ còn dựa vào ngưỡng nhiệt tuyệt đối (≥ 50 °C).
- **Demo cháy dùng giả lập.** Vì lý do an toàn, phần lớn kịch bản cháy trong video dùng lệnh `sim heat` của bản firmware thử nghiệm (dashboard có nhãn SIM). Đây không phải hành vi của bản nộp. Bản chính thức (`yolo_uno`) không có lệnh này và chỉ báo cháy theo số đo thật.
- **Cửa sổ mở khi cháy.** `FIRE_WINDOW_PCT = 100`: cửa sổ được mở để thoát khói, nhưng như vậy cũng cấp thêm oxy. Khuyến cáo PCCC thường là đóng cửa để làm chậm cháy lan. Đây là lựa chọn thiết kế cần cân nhắc lại khi dùng thực tế.
- **Hệ thống chỉ mang tính minh họa**, không thay thế đầu báo cháy đạt chuẩn.

### 5.2.2. Truyền thông giữa Node 1 và Node 2

- **ESP-NOW mất phần lớn gói khi chạy chung với BLE.** Wi-Fi và BLE dùng chung một radio. Khi bật BLE, ESP-IDF yêu cầu Wi-Fi ở chế độ modem sleep, và radio ngủ giữa các beacon của router nên bỏ lỡ gói ESP-NOW. Số đo trên kit:

  | Cấu hình Node 1 | ESP-NOW nhận / tổng | BLE nhận / tổng |
  |---|---|---|
  | Có BLE (bản dùng chính) | 24 / 274 (≈ 9 %); 86 / 918 (≈ 9 %) | 305 / 305 (100 %) |
  | Không BLE (`BLE_ENABLE=0`) | 75 / 75 (100 %) | — |

  Hệ thống vẫn hoạt động đúng, vì Node 2 chỉ bị coi là mất liên lạc khi **cả hai** đường cùng im lặng, và BLE nhận đủ gói. Tuy nhiên, ở bản dùng chính, ESP-NOW chưa phát huy được vai trò đường dự phòng. Minh chứng T06 vì vậy được quay bằng bản không BLE.
- **ESP-NOW và BLE không mã hóa, không xác thực (V11, V20).** Mỗi gói mang `ROOM_ID`, nên hai phòng cạnh nhau không nhận nhầm của nhau. Nhưng một thiết bị cố ý giả `ROOM_ID` vẫn có thể gửi "có người"/"phòng trống" giả (làm RuleChain tắt hoặc không tắt thiết bị), hoặc gửi trạng thái cháy giả để buzzer ở cửa kêu. Lõi phát hiện cháy của Node 1 không dùng dữ liệu từ Node 2, nên không bị ảnh hưởng.
- **"Phòng trống" chỉ dựa vào PIR.** PIR chỉ thấy chuyển động: người ngồi yên hoặc đang ngủ có thể bị coi là phòng trống. Module PIR của kit còn tự bật/tắt liên tục khi để độ nhạy và thời gian giữ ở mức thấp, phải chỉnh biến trở mới dùng được cho chức năng tự tắt thiết bị.
- **Node 2 dùng Yolo:Bit (ESP32), không phải YoloUNO.** Kit của nhóm có hai phiên bản Yolo:Bit (ESP32 có CH340, và ESP32-S3). Firmware Node 2 hiện chỉ hỗ trợ bản ESP32.

### 5.2.3. Bảo mật

- **MQTT không TLS (V18).** Node 1 kết nối CoreIOT qua cổng 1883. Access token đi dạng rõ trong mạng; ai bắt được token có thể đóng giả thiết bị.
- **Web local dùng HTTP Basic, không HTTPS, không giới hạn số lần đăng nhập sai (V15).** Mật khẩu đi dạng base64 trong mạng LAN. Firmware có chặn mật khẩu mặc định và mật khẩu ngắn hơn 10 ký tự (V16).
- **Firmware OTA chưa được ký số.** Thiết bị kiểm tra SHA-256 do CoreIOT cung cấp: chống được lỗi đường truyền, nhưng không chống giả mạo nếu tài khoản CoreIOT bị chiếm. Tải firmware qua HTTPS dùng `setInsecure()`, không kiểm tra chứng chỉ.
- **RuleChain có thể tắt lại thiết bị vừa bật từ xa (V19).** Khi phòng đang được coi là trống, thiết bị bật từ dashboard sẽ bị RuleChain tắt lại trong vài giây.

### 5.2.4. CoreIOT và OTA

- **OTA không tự quay về bản cũ (rollback).** Arduino-ESP32 2.0.x không bật rollback của bootloader. Firmware mới lỗi khi chạy sẽ không tự trở về bản trước.
- **Vòng lặp tải lại khi phiên bản không khớp.** Khi package OTA khai báo phiên bản khác với `FW_VERSION` thật trong file, Node 1 cài xong, phát hiện lệch phiên bản rồi tải lại liên tục. Nhóm đã gặp trường hợp này khi đóng gói nhầm (package 1.0.2 chứa bản 1.0.1). Firmware chưa giới hạn số lần thử lại.
- **Lỗi phía máy chủ CoreIOT.** Một package OTA cũ (1.0.1) bị lỗi dữ liệu trên CoreIOT: máy chủ trả HTTP 500 khi thiết bị tải về, và báo "Database error" khi gán hoặc xóa. Nhóm không tự xử lý được phía máy chủ.
- **Dashboard cần cấu hình cẩn thận trên CoreIOT 4.3.** Ô chọn thiết bị trên thanh công cụ không giữ lựa chọn khi tải lại trang. Các ô số dùng khung thời gian có gộp trung bình (AVG) không cập nhật giá trị mới. Nhóm đã khắc phục bằng cách cố định alias vào Phong_A101 và cho ô số lấy giá trị mới nhất.
- **Trang N06 cần JWT với tài khoản đăng nhập bằng Google.** Tài khoản OAuth không có mật khẩu, nên phải dán JWT token (hết hạn sau khoảng 2 giờ) thay cho đăng nhập bằng email/mật khẩu.
- **Phụ thuộc Internet.** Mất Internet nhưng còn Wi-Fi thì web local và liên lạc Node 1–Node 2 vẫn chạy, nhưng telemetry, điều khiển từ dashboard, alarm, notification và OTA tạm dừng.

### 5.2.5. Phần cứng và kiểm chứng

- **Remote hồng ngoại của kit bị hỏng.** Chức năng điều khiển bằng remote IR có trong firmware nhưng chưa có minh chứng. Xác nhận báo cháy tại chỗ dùng nút BOOT trên YoloUNO.
- **Nguồn cho servo.** Servo MG90 kéo dòng lớn khi khởi động. Cấp nguồn chỉ qua USB laptop có thể làm YoloUNO sụt áp và khởi động lại.
- **Mô phỏng Wokwi chỉ kiểm được Node 1.** Wokwi không mô phỏng ESP-NOW và BLE giữa hai board, nên T03 và T06 chỉ có minh chứng trên kit.
- **Một số bản sửa chưa được đo trên kit.** Các bản sửa V01, V02, V06, V07, V10 đã đạt bộ test trên máy tính, nhưng tại thời điểm viết chưa có đủ số liệu đo trên kit cho từng mục (xem Chương 4).
