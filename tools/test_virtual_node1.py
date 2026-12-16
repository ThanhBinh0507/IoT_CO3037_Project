#!/usr/bin/env python3
"""
Kiểm thử tự động Node 1 ảo với broker MQTT cục bộ (không cần CoreIOT, không cần kit).
Test đóng vai CoreIOT: gửi RPC, đẩy shared attribute OTA, phục vụ file firmware qua HTTP.

    python3 tools/test_virtual_node1.py            # dùng broker localhost:1883 đang chạy
    python3 tools/test_virtual_node1.py --port 18831 --start-broker
Mất khoảng 1 phút.
"""
import argparse
import hashlib
import http.server
import json
import os
import subprocess
import sys
import threading
import time

import paho.mqtt.client as mqtt

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOKEN = "virtual-test-token"
FW_GOOD = b"\xe9" + os.urandom(4000)   # nội dung bất kỳ: bản ảo không chạy firmware
FW_SHA = hashlib.sha256(FW_GOOD).hexdigest()

msgs, fails = [], []
lock = threading.Lock()


class FwHandler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Length", str(len(FW_GOOD)))
        self.end_headers()
        self.wfile.write(FW_GOOD)

    def log_message(self, *a):
        pass


def check(cond, msg):
    print(("  ok   " if cond else "  FAIL ") + msg, flush=True)
    if not cond:
        fails.append(msg)


def wait_for(pred, timeout, since=0):
    end = time.time() + timeout
    while time.time() < end:
        with lock:
            for t, topic, d in msgs:
                if t >= since and pred(topic, d):
                    return d
        time.sleep(0.1)
    return None


def tel(key, val):
    return lambda topic, d: topic.endswith("/telemetry") and isinstance(d, dict) and d.get(key) == val


def event(sub):
    return lambda topic, d: topic.endswith("/telemetry") and isinstance(d, dict) and sub in str(d.get("event", ""))


def resp(rid):
    return lambda topic, d: topic == f"v1/devices/me/rpc/response/{rid}"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=1883)
    ap.add_argument("--start-broker", action="store_true")
    args = ap.parse_args()

    broker = None
    if args.start_broker:
        broker = subprocess.Popen(["mosquitto", "-p", str(args.port)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1)
    http_srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), FwHandler)
    threading.Thread(target=http_srv.serve_forever, daemon=True).start()
    fw_base = f"http://127.0.0.1:{http_srv.server_port}"

    state = os.path.join(ROOT, "tools", ".virtual_node1_state.json")
    if os.path.exists(state):
        os.remove(state)

    c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="test-coreiot")
    c.on_message = lambda cl, u, m: msgs.append((time.time(), m.topic, json.loads(m.payload))) if m.payload else None
    c.connect("localhost", args.port)
    c.subscribe("v1/devices/me/#")
    c.loop_start()
    time.sleep(0.5)

    env = dict(os.environ, COREIOT_TOKEN_NODE1=TOKEN)
    node = subprocess.Popen([sys.executable, os.path.join(ROOT, "tools", "virtual_node1.py"), "--host", "localhost",
                             "--port", str(args.port), "--fw-base", fw_base, "--reset"],
                            stdin=subprocess.PIPE, stdout=open("/tmp/virtual_node1.log", "w"), stderr=subprocess.STDOUT,
                            text=True, env=env)
    cmd = lambda s: (node.stdin.write(s + "\n"), node.stdin.flush())
    rpc = lambda rid, m, p: c.publish(f"v1/devices/me/rpc/request/{rid}", json.dumps({"method": m, "params": p}))

    try:
        print("1. Khởi động")
        check(wait_for(lambda t, d: t.endswith("/attributes") and d.get("simulated"), 20) is not None, "gửi attribute, có simulated=true")
        check(wait_for(tel("state", "NORMAL"), 15) is not None, "WARMUP -> NORMAL")
        check(wait_for(lambda t, d: t.endswith("/telemetry") and "vacant_s" in d, 5) is not None, "có vacant_s từ Node 2 ảo")

        print("2. Điều khiển")
        rpc(1, "setFan", True)
        check((wait_for(resp(1), 5) or {}).get("ok") is True, "setFan -> ok")
        check(wait_for(tel("fan", True), 5) is not None, "telemetry fan=true")

        print("3. Báo cháy")
        t0 = time.time()
        cmd("sim heat 30")
        d = wait_for(lambda t, d: tel("state", "FIRE")(t, d) and d.get("cause") == "heat_absolute", 5, t0)
        check(d is not None, "FIRE (heat_absolute) — dùng fire_logic.cpp thật")
        check(d is not None and d.get("fan") is False and d.get("outlet") is False and d.get("curtain") == 100, "ngắt ổ cắm, tắt quạt, mở cửa sổ")
        check(wait_for(event("Đã ngắt ổ cắm"), 5, t0) is not None, "sự kiện độ trễ chấp hành")
        rpc(2, "setOutlet", True)
        check((wait_for(resp(2), 5) or {}).get("error") == "fire_alarm_lock", "bật ổ cắm khi cháy -> fire_alarm_lock")
        rpc(3, "allOff", {"source": "rulechain"})
        check((wait_for(resp(3), 5) or {}).get("ok") is True, "allOff vẫn được khi cháy")
        rpc(4, "ackAlarm", {})
        check((wait_for(resp(4), 5) or {}).get("error") == "unknown_method", "không có RPC tắt báo cháy từ xa")

        print("4. OTA bị hoãn khi cháy, tự chạy sau khi xác nhận")
        t1 = time.time()
        c.publish("v1/devices/me/attributes", json.dumps({"fw_title": "smartroom-node1", "fw_version": "1.0.1",
                  "fw_size": len(FW_GOOD), "fw_checksum": FW_SHA, "fw_checksum_algorithm": "SHA256"}))
        check(wait_for(lambda t, d: tel("fw_state", "FAILED")(t, d) and "bao chay" in d.get("fw_error", ""), 5, t1) is not None, "FAILED vì đang báo cháy")
        cmd("sim off")
        time.sleep(1.5)
        cmd("ack")
        check(wait_for(lambda t, d: tel("state", "NORMAL")(t, d) and d.get("cause") == "local_ack", 5, t1) is not None, "ack tại chỗ -> NORMAL")
        for st in ("DOWNLOADING", "DOWNLOADED", "VERIFIED", "UPDATING", "UPDATED"):
            check(wait_for(tel("fw_state", st), 20, t1) is not None, f"fw_state {st}")
        check(wait_for(tel("current_fw_version", "1.0.1"), 10, t1) is not None, "current_fw_version = 1.0.1 sau khởi động lại")

        print("5. OTA checksum sai")
        t2 = time.time()
        wait_for(tel("state", "NORMAL"), 15, t2)
        c.publish("v1/devices/me/attributes", json.dumps({"fw_title": "smartroom-node1", "fw_version": "1.0.2",
                  "fw_size": len(FW_GOOD), "fw_checksum": "0" * 64, "fw_checksum_algorithm": "SHA256"}))
        d = wait_for(lambda t, d: tel("fw_state", "FAILED")(t, d), 15, t2)
        check(d is not None and d.get("fw_error") == "checksum_mismatch", "FAILED checksum_mismatch")
        check(wait_for(tel("fw_state", "UPDATING"), 3, t2) is None, "không chuyển sang UPDATING")
        rpc(5, "otaUrl", {"url": fw_base + "/fw.bin", "version": "9.9.9", "sha256": FW_SHA})
        check((wait_for(resp(5), 5) or {}).get("error") == "unknown_method", "V03: otaUrl tắt mặc định -> unknown_method")

        print("5b. V08: giả lập có cờ sim, không nhận giá trị âm")
        t_s = time.time()
        cmd("sim heat -40")
        time.sleep(1.5)
        check(wait_for(lambda t, d: t.endswith("/telemetry") and d.get("sim") is True, 1, t_s) is None, "sim heat -40 bị từ chối")
        cmd("sim heat 5")
        check(wait_for(lambda t, d: t.endswith("/telemetry") and d.get("sim") is True, 8, t_s) is not None, "telemetry có sim=true khi đang giả lập")
        cmd("sim off")
        time.sleep(2)

        print("6. Watchdog luồng cảm biến")
        t3 = time.time()
        cmd("hang climate")
        check(wait_for(event("WATCHDOG: luồng climate không phản hồi"), 8, t3) is not None, "phát hiện treo")
        check(wait_for(lambda t, d: t.endswith("/telemetry") and d.get("faults", 0) & 1, 5, t3) is not None, "bit lỗi DHT20 bật")
        check(wait_for(event("WATCHDOG: climate đã phục hồi"), 8, t3) is not None, "khởi động lại luồng và phục hồi")

        print("7. Hai đường tới Node 2: ESP-NOW (T06) và BLE (T03)")
        t6 = time.time()
        check(wait_for(lambda t, d: t.endswith("/telemetry") and d.get("espnow_online") is True and d.get("ble_online") is True
                       and d.get("ble_rx", 0) > 0, 8, t6) is not None, "telemetry: espnow_online, ble_online, ble_rx")
        cmd("link espnow off")
        check(wait_for(event("ESP-NOW: không nhận được gói của Node 2"), 10, t6) is not None, "mất riêng ESP-NOW được ghi nhật ký")
        d = wait_for(lambda t, d: t.endswith("/telemetry") and d.get("espnow_online") is False, 5, t6)
        check(d is not None and d.get("node2_online") is True and d.get("ble_online") is True and "vacant_s" in d,
              "chỉ còn BLE: Node 2 vẫn online, vẫn tính thời gian phòng trống")
        check(wait_for(event("Mất liên lạc với Node 2"), 2, t6) is None, "không báo mất Node 2 khi BLE còn")
        cmd("link espnow on")
        cmd("link ble off")
        t7 = time.time()
        check(wait_for(event("BLE: mất kết nối Node 2"), 5, t7) is not None, "mất BLE được ghi nhật ký")
        d = wait_for(lambda t, d: t.endswith("/telemetry") and d.get("ble_online") is False and d.get("espnow_online") is True, 10, t7)
        check(d is not None and d.get("node2_online") is True, "chỉ còn ESP-NOW: Node 2 vẫn online")
        cmd("link ble on")
        check(wait_for(event("BLE: đã kết nối Node 2"), 5, t7) is not None, "BLE kết nối lại")

        print("7b. Mất Node 2 (cả hai đường)")
        t4 = time.time()
        cmd("node2 off")
        check(wait_for(event("Mất liên lạc với Node 2 (cả ESP-NOW và BLE)"), 10, t4) is not None, "sự kiện mất Node 2")
        check(wait_for(lambda t, d: tel("node2_online", False)(t, d) and "vacant_s" not in d, 5, t4) is not None, "không gửi vacant_s khi mất Node 2")
        cmd("node2 on")

        print("8. TWDT reset khi đang cháy, khôi phục từ RTC RAM")
        t5 = time.time()
        cmd("sim heat 30")
        check(wait_for(tel("state", "FIRE"), 5, t5) is not None, "FIRE")
        cmd("hang fire")
        check(wait_for(lambda t, d: t.endswith("/attributes") and d.get("reset_reason") == 6, 15, t5) is not None, "khởi động lại, reset_reason = TASK_WDT")
        check(wait_for(event("Khôi phục BÁO CHÁY"), 10, t5) is not None, "khôi phục báo cháy")
        d = wait_for(lambda t, d: tel("state", "FIRE")(t, d) and d.get("cause") == "restored_after_reset", 10, t5)
        check(d is not None and d.get("outlet") is False, "vẫn ở FIRE, ổ cắm vẫn ngắt")
    finally:
        cmd("quit")
        try:
            node.wait(5)
        except subprocess.TimeoutExpired:
            node.kill()
        c.loop_stop()
        http_srv.shutdown()
        if broker:
            broker.terminate()
        if os.path.exists(state):
            os.remove(state)

    print(f"\n{len(fails)} check(s) FAILED (log Node 1 ảo: /tmp/virtual_node1.log)" if fails else "\nAll tests passed")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
