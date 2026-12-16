#!/usr/bin/env python3
"""
Kiểm tra tĩnh mã nguồn: bất biến an toàn (docs/fix-plan.md mục 0.3), bảo mật và cấu hình.
Không cần biên dịch, không cần kit. Mỗi dòng kết quả:
  [PASS]        bất biến đang đúng
  [FAIL]        bất biến bị phá -> sửa trước khi nạp/nộp
  [KNOWN Vxx]   lỗ hổng đã ghi trong docs/security-review.md, chưa sửa
  [WARN]        cần người quyết định hoặc đo trên kit
Chạy: python3 test/static_checks.py
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
N1 = ROOT / "node1_room_controller"
SRC = N1 / "src"
counts = {"PASS": 0, "FAIL": 0, "KNOWN": 0, "WARN": 0}


def read(p):
    return (ROOT / p).read_text(encoding="utf-8") if (ROOT / p).exists() else ""


def code(p):
    """Mã nguồn đã bỏ chú thích (giữ chuỗi)."""
    s = read(p)
    s = re.sub(r"/\*.*?\*/", "", s, flags=re.S)
    return re.sub(r"(?<!:)//[^\n]*", "", s)


def func_body(src, name):
    m = re.search(r"\b" + re.escape(name) + r"\s*\([^)]*\)\s*(?:const\s*)?(?:override\s*)?\{", src)
    if not m:
        return ""
    i, depth = m.end(), 1
    while i < len(src) and depth:
        depth += {"{": 1, "}": -1}.get(src[i], 0)
        i += 1
    return src[m.end():i - 1]


def report(kind, ident, msg):
    counts["KNOWN" if kind.startswith("KNOWN") else kind] += 1
    tag = f"{kind} {ident}" if kind == "KNOWN" else kind
    print(f"[{tag}] {'' if kind == 'KNOWN' else ident + ' '}{msg}")


def expect(cond, ident, msg, known=None):
    if cond:
        report("PASS", ident, msg)
    elif known:
        report("KNOWN", known, msg)
    else:
        report("FAIL", ident, msg)


comm, web, app = code("node1_room_controller/src/comm.cpp"), code("node1_room_controller/src/web.cpp"), code("node1_room_controller/src/app.cpp")
mainc, wd = code("node1_room_controller/src/main.cpp"), code("node1_room_controller/src/watchdog.cpp")
cfg1, cfg2 = code("node1_room_controller/include/config.h"), code("node2_door_sensor/include/config.h")
n2 = code("node2_door_sensor/src/main.cpp")
all_src = {p.name: code(p.relative_to(ROOT)) for p in SRC.glob("*.cpp")}

print("== Bất biến an toàn ==")
# S01: chỉ xác nhận tại chỗ mới tắt được báo cháy
ack_writers = sorted(f for f, s in all_src.items() if re.search(r"g_ack_request\s*=\s*true", s))
expect(ack_writers == ["main.cpp", "ui.cpp"], "S01", f"chỉ remote IR / nút / Serial đặt g_ack_request (thấy ở: {ack_writers})")
ack_callers = sorted(f for f, s in all_src.items() if "fire_ack(" in s and f != "fire_logic.cpp")
expect(ack_callers == ["fire_task.cpp"], "S01", "fire_ack() chỉ được gọi trong fire_task")
remote = comm + web
expect(not re.search(r"g_status\.state\s*=|fire_ack|g_ack_request|fire_restore", remote), "S01",
       "comm.cpp / web.cpp không đổi được trạng thái cháy")
# S02: khóa liên động
body = func_body(app, "outputs_request")
expect(re.search(r"state\s*==\s*FS_FIRE\s*&&\s*!all", body) is not None, "S02",
       "outputs_request từ chối mọi lệnh trừ 'all' khi FIRE")
act = code("node1_room_controller/src/actuators.cpp")
expect(re.search(r"fan\s*=\s*fire\s*\?\s*false", act) and re.search(r"outlet\s*=\s*fire\s*\?\s*false", act), "S02",
       "luồng chấp hành ép quạt + ổ cắm tắt khi FIRE, bất kể g_want")
# S03: lõi an toàn không chạm mạng
net = re.compile(r"\b(WiFi|mqtt|HTTPClient|esp_now_|server\.|publish\(|MDNS|NimBLE)")
core1 = ["fire_task.cpp", "sensors.cpp", "actuators.cpp", "ui.cpp", "fire_logic.cpp", "watchdog.cpp"]
bad = [f for f in core1 if net.search(all_src.get(f, ""))]
expect(not bad, "S03", f"các file của lõi an toàn không gọi API mạng (vi phạm: {bad})")
# S04: phân luồng
specs = {m.group(1): m.groups() for m in re.finditer(
    r'\{"(\w+)",\s*\w+,\s*(\d+),\s*(\d+),\s*(\d+),\s*(true|false),\s*(\w+),\s*(-?\w+)\}', wd)}
ok = len(specs) == 7
if ok:
    for t in ("fire", "act", "fault"):
        ok &= specs[t][3] == "1" and specs[t][4] == "true"
    ok &= specs["comm"][3] == "0" and int(specs["comm"][2]) == min(int(v[2]) for v in specs.values())
    ok &= min(int(specs[t][2]) for t in ("fire", "act", "fault")) > max(int(specs[t][2]) for t in ("climate", "light", "ui"))
expect(ok, "S04", "fire/act/fault: core 1 + TWDT, ưu tiên cao hơn luồng cảm biến; comm: core 0, ưu tiên thấp nhất")
# S05: FIRE qua reset
ft = code("node1_room_controller/src/fire_task.cpp")
expect("fire_restore" in ft and "persist_update" in ft and "RTC_NOINIT_ATTR" in app, "S05",
       "trạng thái FIRE lưu RTC RAM và khôi phục khi khởi động")
# S06: OTA khi cháy
expect("FS_FIRE" in func_body(comm, "do_ota") and "FS_FIRE" in func_body(comm, "ota_download"), "S06",
       "OTA bị hoãn khi FIRE và hủy nếu FIRE xảy ra giữa lúc tải")

print("\n== Bảo mật ==")
logs = re.findall(r"(?:event_log|Serial\.printf?|Serial\.println)\(([^;]*)\);", "\n".join(all_src.values()))
leak = [l for l in logs if re.search(r"COREIOT_TOKEN|\.url\b|ota_url|WEB_PASS|WIFI_PASS", l)]
expect(not leak, "S10", f"không in token / mật khẩu / URL OTA ra log ({len(leak)} chỗ vi phạm)")
tok_uses = [f for f, s in all_src.items() if "COREIOT_TOKEN" in s]
expect(tok_uses == ["comm.cpp"] and comm.count("COREIOT_TOKEN") == 2, "S10", "COREIOT_TOKEN chỉ dùng ở mqtt.connect và URL OTA")
routes = re.findall(r'server\.on\("([^"]+)",\s*(HTTP_\w+),\s*(\w+)\)', web)
noauth = [r for r in routes if not re.match(r"if \(!auth_ok\(\w*\)\) return;", func_body(web, r[2]).strip())]
expect(routes and not noauth, "S11", f"mọi route web kiểm tra đăng nhập trước tiên ({len(routes)} route, thiếu: {noauth})")
expect(("/api/set", "HTTP_POST", "api_set") in routes and not any(r[0] == "/api/set" and r[1] != "HTTP_POST" for r in routes),
       "S11", "/api/set chỉ nhận POST")
expect('header("X-Room-Req")' in func_body(web, "api_set"), "S11", "/api/set đòi header X-Room-Req (chống CSRF)")
expect("Access-Control-Allow-Origin" not in web, "S11", "web không bật CORS")
gi = read(".gitignore")
expect("common/secrets.h" in gi, "S12", ".gitignore loại common/secrets.h")
sec = read("common/secrets.h")
if sec:
    expect("doi-mat-khau-nay" not in sec, "S12",
           "common/secrets.h đã đổi mật khẩu web mặc định", known="V16")
    expect("access-token-cua-device" not in sec, "S12",
           "common/secrets.h đã điền access token của Phong_A101 (còn token mẫu thì kit không vào được CoreIOT; KHÔNG commit file này)")
    expect(re.search(r'WIFI_SSID\s+"Ten-WiFi"', sec) is None, "S12",
           "common/secrets.h đã điền tên Wi-Fi thật (còn \"Ten-WiFi\" thì kit không vào mạng)")
else:
    report("WARN", "S12", "chưa có common/secrets.h (cần khi build); nhớ đổi WEB_PASS mặc định")
expect("static_assert" in web and "doi-mat-khau-nay" in read("node1_room_controller/src/web.cpp"), "S12",
       "biên dịch bị chặn khi WEB_PASS còn là mật khẩu mặc định", known="V16")
tracked_secret = [p for p in ROOT.rglob("*") if p.is_file() and p.suffix in (".h", ".cpp", ".py", ".js", ".html", ".md", ".ini")
                  and p.name != "secrets.h" and re.search(r'TOKEN\w*\s*[=:]?\s*"[A-Za-z0-9]{20,}"', p.read_text(encoding="utf-8", errors="ignore"))]
expect(not tracked_secret, "S12", f"không có access token thật nằm ngoài secrets.h ({[str(p.relative_to(ROOT)) for p in tracked_secret]})")

ota_url = func_body(comm, "rpc_ota_url")
expect(ota_url == "" or ("missing_sha256" in ota_url and "COREIOT_FW_BASE" in ota_url), "S13",
       "RPC otaUrl: firmware từ URL bất kỳ, không bắt buộc SHA-256 -> ai gửi được RPC là nạp được firmware tùy ý",
       known="V03")
expect("encrypt = true" in comm or "lmk" in comm.lower(), "S14", "ESP-NOW không mã hóa, không ghép cặp MAC", known="V11")
ble1 = code("node1_room_controller/src/ble_link.cpp")
prx = func_body(app, "presence_rx")
expect("presence_rx(" in func_body(comm, "on_link_data") and "room_link_for_room" in prx and "ROOM_ID" in prx, "S14",
       "Node 1 chỉ nhận gói PRESENCE của Node 2 cùng phòng (lọc ROOM_ID)", known="V02")
n2rs = func_body(n2, "on_room_state")
expect("room_link_for_room" in n2rs and "ROOM_ID" in n2rs and "on_room_state(" in func_body(n2, "on_data"), "S14",
       "Node 2 chỉ nhận trạng thái phòng (FIRE) của Node 1 cùng phòng (lọc ROOM_ID)", known="V02")
expect("m.room_id = ROOM_ID" in comm and "m.room_id = ROOM_ID" in n2 and (not ble1 or "m.room_id = ROOM_ID" in ble1), "S14",
       "cả hai node gắn ROOM_ID vào mọi gói gửi đi (ESP-NOW và BLE)", known="V02")
rid1 = re.search(r"#define\s+ROOM_ID\s+(\d+)", cfg1)
rid2 = re.search(r"#define\s+ROOM_ID\s+(\d+)", cfg2)
expect(rid1 and rid2 and rid1.group(1) == rid2.group(1) and 0 < int(rid1.group(1)) <= 65535, "S36",
       f"ROOM_ID của Node 1 ({rid1.group(1) if rid1 else '?'}) và Node 2 ({rid2.group(1) if rid2 else '?'}) trùng nhau, trong 1..65535")
expect(re.search(r"#if.*TEST", mainc) is not None, "S15",
       "lệnh Serial thử nghiệm (sim heat/sim light/hang/reboot) có sẵn trong firmware chính thức", known="V08")
expect(re.search(r"COREIOT_PORT\s+8883", read("common/secrets.h.example")) is not None and "setInsecure" not in comm, "S16",
       "MQTT 1883 không TLS (token đi dạng rõ), OTA https setInsecure()", known="V18")
expect(re.search(r"fail|attempt|lock", func_body(web, "auth_ok"), re.I) is not None, "S17",
       "đăng nhập web không giới hạn số lần thử", known="V15")

print("\n== BLE giữa Node 1 và Node 2 (T03) ==")
pio1 = read("node1_room_controller/platformio.ini")
expect("NimBLE-Arduino" in pio1 and "NimBLE-Arduino" in read("node2_door_sensor/platformio.ini"), "S38",
       "cả hai node khai báo thư viện NimBLE-Arduino")
expect(re.search(r"presence_rx\([^;]*LINK_SRC_BLE", func_body(ble1, "on_presence")) is not None, "S38",
       "notify BLE đi qua presence_rx(): cùng lọc ROOM_ID, cùng tính phòng trống như ESP-NOW")
expect(re.search(r"room_ble_adv_match\([^;]*ROOM_ID", ble1) is not None, "S38",
       "Node 1 chỉ kết nối Node 2 quảng bá đúng ROOM_ID (manufacturer data)")
expect(re.search(r"room_ble_adv_build\([^;]*ROOM_ID", n2) is not None and "on_room_state(" in func_body(n2, "onWrite"), "S38",
       "Node 2 quảng bá ROOM_ID; trạng thái phòng ghi qua BLE đi qua cùng bộ lọc với ESP-NOW")
ct = func_body(comm, "comm_task")
coex = re.search(r"#if BLE_ENABLE\s*(?:/\*.*?\*/\s*)?WiFi\.setSleep\(true\);\s*#else\s*WiFi\.setSleep\(false\)",
                 read("node1_room_controller/src/comm.cpp"), re.S)
expect(coex is not None and "ble_start()" in ct, "S38",
       "Wi-Fi + BLE: giữ modem sleep khi bật BLE (ESP-IDF dừng chip nếu tắt), tắt khi không có BLE")
tk = re.search(r"xTaskCreatePinnedToCore\(ble_task,\s*\"ble\",\s*\d+,\s*\w+,\s*(\d+),\s*\w+,\s*(\d+)\)", ble1)
expect(tk is not None and tk.group(2) == "0" and specs.get("comm") and int(tk.group(1)) <= int(specs["comm"][2]), "S38",
       "luồng BLE ở core 0, ưu tiên không cao hơn comm (quét/kết nối BLE không chặn lõi an toàn)")
expect(re.search(r"#ifdef WOKWI_SIM\s*#define BLE_ENABLE\s+0", cfg1) is not None, "S38",
       "bản Wokwi tắt BLE (Wokwi không mô phỏng BLE giữa hai board)")
rescan = re.search(r"if \(([^\n]*)NODE1_SILENT_MS[^\n]*last_scan", n2)
expect(rescan is not None and "last_espnow_ms" in rescan.group(1), "S38",
       "Node 2 dò lại kênh Wi-Fi theo ESP-NOW, không bị BLE che mất (BLE còn không có nghĩa ESP-NOW đúng kênh)")
expect("setSecurityAuth" in ble1 + n2, "S38", "BLE không ghép cặp, không mã hóa: thiết bị lạ giả Node 2 được", known="V20")

print("\n== Độ tin cậy, cấu hình ==")
expect(re.search(r"board_upload\.flash_size\s*=\s*4MB", pio1) is not None
       and re.search(r"board_build\.partitions\s*=\s*(min_spiffs|default)\.csv", pio1) is not None, "S39",
       "Node 1 build cho flash 4 MB của YoloUNO, bảng phân vùng có 2 vùng app cho OTA")
sens = code("node1_room_controller/src/sensors.cpp")
mx = float(re.search(r"TEMP_PLAUSIBLE_MAX\s+([\d.]+)", cfg1).group(1))
expect(mx >= 125, "S20", f"DHT20 đọc tới {mx:.0f} °C vẫn là số đo hợp lệ (nhiệt nguy hiểm), không bị coi là lỗi (V10)")
expect("raw <= 5" not in sens and "light_health_step" in sens, "S21",
       "phòng tối (ánh sáng gần 0) là số đo hợp lệ, không bị coi là lỗi cảm biến; chỉ dính trần phía sáng 60 s mới là lỗi (V09)")
expect(re.search(r"scanNetworks\([^)]+\)", n2) is not None, "S22",
       "Node 2 quét kênh mặc định (~300 ms × 13 kênh ≈ 3,9 s) sát TWDT 5 s, không gửi PIR trong lúc quét", known="V12")
expect("UPDATE_SIZE_UNKNOWN" not in comm or "writeToStream" in comm, "S23",
       "OTA với HTTP chunked: getStreamPtr() trả dữ liệu thô chưa bỏ header chunk", known="V17")
loop = func_body(comm, "comm_task")
expect(not ("mqtt.connect" in loop and "web_loop" in loop), "S24",
       "web và nhịp ESP-NOW không chạy chung vòng lặp với mqtt.connect() (V06)", known="V06")
expect("AsyncWebServer" in web and "handleClient" not in "\n".join(all_src.values()), "S26",
       "web dùng server bất đồng bộ: một kết nối chậm không chặn kết nối khác (V07)", known="V07")
expect("espnow_send_state" not in loop and "espnow_tick" not in loop and "esp_timer_start_periodic" in comm, "S27",
       "nhịp ESP-NOW tới Node 2 chạy bằng esp_timer, không phụ thuộc vòng lặp MQTT (V06)", known="V06")
expect(re.search(r"retry_ms\s*\*\s*2", loop) is not None and "setSocketTimeout" in comm, "S28",
       "kết nối lại MQTT giãn dần và có thời hạn (V06)", known="V06")
expect("(int32_t)(now - r.node2_rx_ms)" in wd + app, "S25", "check_node2 / vacant_seconds dùng hiệu có dấu, không báo mất Node 2 giả (V14)", known="V14")

# chân GPIO
pins1 = {k: int(v) for k, v in re.findall(r"#define\s+(PIN_\w+)\s+(-?\d+)", cfg1)}
pins2 = {k: int(v) for k, v in re.findall(r"#define\s+(PIN_\w+)\s+(-?\d+)", cfg2)}
used = [v for k, v in pins1.items() if v >= 0]
dup = sorted({v for v in used if used.count(v) > 1})
expect(not dup, "S30", f"Node 1 không dùng trùng chân (trùng: {dup})")
s3_bad = {19, 20} | set(range(26, 33))   # 19/20: USB native (Serial CDC); 26-32: flash/PSRAM
expect(not (set(used) & s3_bad) and max(used) <= 48, "S30", f"Node 1 tránh GPIO 19/20 (USB) và 26-32 (flash/PSRAM) của ESP32-S3")
outs2 = [v for k, v in pins2.items() if k in ("PIN_BUZZER", "PIN_ALARM_LED") and v >= 0]
expect(all(not 34 <= v <= 39 for v in outs2), "S30", "Node 2 không dùng chân chỉ-vào 34-39 làm ngõ ra")
if pins2.get("PIN_BUZZER", -1) < 0:
    report("WARN", "S30", "Node 2 chưa có chân buzzer (PIN_BUZZER = -1): F04 'kêu tại cửa' chưa có minh chứng")
irs = re.findall(r"#define\s+IR_KEY_\w+\s+(0x[0-9A-Fa-f]+)", cfg1)
expect(len(irs) == len(set(irs)), "S31", "mã phím IR không trùng nhau")
num = lambda name, src: int(re.search(rf"#define\s+{name}\s+(\d+)", src).group(1))
expect(num("NODE2_TIMEOUT_MS", cfg1) >= 3 * num("TX_PERIOD_MS", cfg2), "S32", "Node 1 chờ ≥ 3 gói PIR trước khi báo mất Node 2")
expect(num("NODE1_SILENT_MS", cfg2) >= 3 * 2000, "S32", "Node 2 chờ ≥ 3 nhịp trạng thái (2 s) trước khi dò lại kênh")
expect(num("SOFT_WDT_CLIMATE_MS", cfg1) > 300 + 100 + 200, "S32", "watchdog mềm DHT20 lớn hơn thời gian chặn tệ nhất của một vòng đọc")
expect("line.length() < 64" in mainc, "S33", "lệnh Serial bị giới hạn 64 ký tự")
win = int(re.search(r"#define\s+FIRE_WINDOW_PCT\s+(-?\d+)", cfg1).group(1))
if win > 0:
    report("WARN", "S34", f"FIRE_WINDOW_PCT = {win}: cửa sổ MỞ khi cháy (D2 chờ nhóm quyết; PCCC khuyến cáo đóng)")

# S37: sơ đồ Wokwi khớp số chân trong config.h (đổi chân thật thì phải đổi cả sơ đồ)
import json as _json
dg_path = ROOT / "wokwi" / "diagram.json"
if dg_path.exists():
    dg = _json.loads(dg_path.read_text(encoding="utf-8"))
    esp_of = {}
    for a, b, *_ in dg["connections"]:
        for x, y in ((a, b), (b, a)):
            if y.startswith("esp:") and not x.startswith("esp:"):
                esp_of.setdefault(x, y[4:])
    want = {"dht:SDA": "PIN_I2C_SDA", "dht:SCL": "PIN_I2C_SCL", "lcd:SDA": "PIN_I2C_SDA", "lcd:SCL": "PIN_I2C_SCL",
            "ldr:AO": "PIN_LIGHT", "ir:DAT": "PIN_IR_RX", "fan:A": "PIN_FAN", "outlet:IN": "PIN_OUTLET",
            "window:PWM": "PIN_SERVO", "px0:DIN": "PIN_RGB_LEDS", "ack:1.l": "PIN_ACK_BUTTON"}
    bad = [f"{k}=esp:{esp_of.get(k)} nhưng {m}={pins1.get(m)}" for k, m in want.items() if esp_of.get(k) != str(pins1.get(m))]
    expect(not bad, "S37", f"wokwi/diagram.json nối đúng chân như config.h ({'; '.join(bad) or 'khớp'})")
    lcd = next((p for p in dg["parts"] if p["id"] == "lcd"), {})
    cfg_addr = re.search(r"#define\s+LCD_I2C_ADDR\s+(0x[0-9A-Fa-f]+)", cfg1)
    expect(cfg_addr and int(lcd.get("attrs", {}).get("i2cAddress", "0x27"), 16) == int(cfg_addr.group(1), 16), "S37",
           "địa chỉ LCD trong sơ đồ Wokwi khớp LCD_I2C_ADDR")

# event_log dài hơn bộ đệm EventRec.text -> bị cắt
buf_m = re.search(r"char\s+text\[(\d+)\]", code("node1_room_controller/src/app.h"))
ev_max = int(buf_m.group(1)) - 1 if buf_m else 59
long_fmt = []
for f, s in all_src.items():
    for m in re.finditer(r'event_log\(\s*(?:[^"]*\?\s*)?"((?:[^"\\]|\\.)*)"', s):
        lit = re.sub(r"%-?\d*(\.\d+)?l*[sdufxX]", "xxxx", m.group(1).replace("%%", "%"))
        if len(lit.encode("utf-8")) > ev_max:
            long_fmt.append(f"{f}: {m.group(1)}")
if long_fmt:
    report("KNOWN", "V13", f"{len(long_fmt)} câu event_log dài hơn {ev_max} byte (UTF-8) sẽ bị cắt:\n      " + "\n      ".join(long_fmt))
else:
    report("PASS", "S35", f"mọi câu event_log vừa bộ đệm nhật ký ({ev_max} byte UTF-8, V13)")
expect("utf8_trim_tail" in app, "S35", "event_log cắt chuỗi ở ranh giới ký tự UTF-8 (V13)")

print(f"\nRESULT static pass={counts['PASS']} fail={counts['FAIL']} known={counts['KNOWN']} warn={counts['WARN']}")
sys.exit(1 if counts["FAIL"] else 0)
