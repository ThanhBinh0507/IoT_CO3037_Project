/*
 * Giám sát luồng và quản lý lỗi — chuyển thể từ safety/fault_mgr.c của
 * FireGuard-RT sang Arduino-ESP32 (FreeRTOS + Task Watchdog của ESP-IDF).
 *
 * Hai mức giám sát:
 *  - Luồng LÕI (fire, act, fault): đăng ký Task Watchdog (TWDT) phần cứng.
 *    Treo quá TWDT_TIMEOUT_S -> panic -> chip khởi động lại; trạng thái báo
 *    cháy nằm trong RTC RAM nên được khôi phục ngay, không qua warm-up.
 *  - Luồng CẢM BIẾN / GIAO DIỆN (climate, light, ui): "watchdog mềm" do
 *    fault task kiểm tra mỗi 250 ms. Treo quá hạn -> cô lập cảm biến (bật bit
 *    lỗi, fire logic chuyển chế độ suy giảm), gửi cảnh báo bảo trì, xóa và tạo
 *    lại luồng, tối đa RESTART_MAX lần.
 *    Ngoại lệ: luồng treo khi đang giữ bus I2C thì không thể giải phóng mutex
 *    an toàn -> lưu trạng thái và khởi động lại chip.
 *  - Luồng mạng (comm) không bị giám sát chặt: mạng chậm không được phép làm
 *    reset lõi an toàn (chạy riêng trên core 0, lõi an toàn trên core 1).
 */
#pragma once
#include "app.h"

void        wdt_init();
void        tasks_start();

/* Gọi trong vòng lặp của mỗi luồng */
void        task_beat(TaskId id);
/* Ngủ theo lát <= 100 ms, vừa ngủ vừa beat; có điểm tiêm lỗi treo */
void        task_sleep(TaskId id, uint32_t ms);

/* Kiểm thử: lần gọi task_sleep/task_beat kế tiếp của luồng sẽ treo mãi */
void        hang_inject(TaskId id);
int         task_by_name(const char *name);   /* -1 nếu không có */
const char *task_name(TaskId id);

/* Lỗi dữ liệu do chính luồng cảm biến phát hiện (bus lỗi, giá trị phi lý) */
void        fault_report(FaultBit b, bool active, const char *why);
uint8_t     fault_mask();
const char *fault_names(uint8_t mask, char *buf, size_t n);

/* Luồng (định nghĩa ở các file khác) */
void climate_task(void *);
void light_task(void *);
void ui_task(void *);
void fire_task(void *);
void act_task(void *);
void comm_task(void *);
