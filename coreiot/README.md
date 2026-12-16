# Cấu hình CoreIOT (export)

Thư mục này chứa cấu hình export từ CoreIOT để làm minh chứng cho T11, T12 và để người khác dựng lại hệ thống. **Hiện chưa có file nào**: nhóm export sau khi làm xong theo [`docs/coreiot-setup.md`](../docs/coreiot-setup.md).

| File | Lấy từ đâu |
|---|---|
| `rulechain_ktx_room.json` | Rule chains → `KTX-Room` → Export rule chain |
| `dashboard_phong_ktx.json` | Dashboards → `Phòng KTX` → Export dashboard |
| `device_profile_ktx_room.json` | Profiles → Device profiles → `KTX-Room` → Export |

Trước khi commit, mở từng file và kiểm tra: không có access token, mật khẩu, email cá nhân. ID nội bộ của CoreIOT (tenant, rule chain) không bí mật nhưng có thể thay bằng chuỗi giữ chỗ nếu nhóm muốn.

Import lại: cùng menu, nút **Import**.
