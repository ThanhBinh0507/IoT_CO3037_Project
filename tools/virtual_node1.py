#!/usr/bin/env python3
"""
Node 1 ảo: giả lập bộ điều khiển phòng (YoloUNO) trên MQTT, để kiểm thử phía CoreIOT
(dashboard, RuleChain, alarm, notification, OTA) và trang N06 khi chưa có kit.

- Logic phát hiện cháy là mã C++ THẬT của firmware (fire_logic.cpp), gọi qua ctypes.
- Cùng khóa telemetry, cùng RPC, cùng nội dung sự kiện `event` như firmware.
- Cùng quy tắc: khóa liên động khi cháy, báo cháy chỉ xác nhận tại chỗ,
  OTA kiểm tra SHA-256/MD5, từ chối OTA khi đang cháy.
- Mọi telemetry và attribute có `simulated: true`. Báo cáo phải ghi rõ là mô phỏng.

Giả lập, KHÔNG kiểm được: driver phần cứng, Task Watchdog thật, sóng ESP-NOW / BLE, ghi flash.
Hai đường tới Node 2 (ESP-NOW T06, BLE T03) được mô phỏng ở mức gói: lệnh 'link espnow|ble on|off'.

Chạy:
    export COREIOT_TOKEN_NODE1=<access token của Phong-A101>
    python3 tools/virtual_node1.py                       # lên app.coreiot.io
    python3 tools/virtual_node1.py --host localhost      # broker cục bộ

Gõ lệnh vào terminal (giống lệnh Serial của firmware), `help` để xem danh sách.
Chạy kịch bản tự động:  --run "wait 8; sim heat 30; wait 6; ack; sim off"
"""
import argparse
import ctypes
import hashlib
import json
import os
import queue
import random
import shlex
import subprocess
import sys
import threading
import time
import urllib.request

import paho.mqtt.client as mqtt

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "node1_room_controller", "src")
BUILD = os.path.join(ROOT, "tools", ".build")
LIB = os.path.join(BUILD, "libfirelogic.so")
STATE_FILE = os.path.join(ROOT, "tools", ".virtual_node1_state.json")

FW_TITLE = "smartroom-node1"
FW_VERSION_DEFAULT = "1.0.0"
FIRE_WINDOW_PCT = 100
FS_WARMUP, FS_NORMAL, FS_PRE, FS_FIRE = 0, 1, 2, 3
IND_LIGHT = 1
RST_POWERON, RST_SW, RST_TASK_WDT = 1, 3, 6

# Thời hạn watchdog, khớp config.h
SOFT_WDT = {"climate": 4000, "light": 1000, "ui": 3000}
FAULT_BIT = {"climate": 0, "light": 1, "ui": 2}
FAULT_NAMES = ["DHT20", "LIGHT", "LCD/IR", "NODE2"]
CORE_TASKS = ("fire", "act", "fault")
TWDT_S = 5
RESTART_MAX = 3
NODE2_TIMEOUT_MS = 5000


# ---------------------------------------------------------------- fire_logic qua ctypes
def load_fire_logic():
    sources = [os.path.join(SRC, "fire_logic.cpp"), os.path.join(SRC, "fire_logic.h"),
               os.path.join(ROOT, "tools", "firelogic_capi.cpp")]
    if not os.path.exists(LIB) or any(os.path.getmtime(s) > os.path.getmtime(LIB) for s in sources):
        os.makedirs(BUILD, exist_ok=True)
        cmd = ["g++", "-std=c++17", "-O2", "-shared", "-fPIC", "-I", SRC,
               sources[2], sources[0], "-o", LIB]
        print("Biên dịch fire_logic:", " ".join(cmd))
        subprocess.run(cmd, check=True)
    lib = ctypes.CDLL(LIB)
    lib.fl_init.argtypes = [ctypes.c_uint32]
    lib.fl_step.argtypes = [ctypes.c_uint32, ctypes.c_float, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int]
    lib.fl_ack.argtypes = [ctypes.c_uint32]
    lib.fl_ind.restype = ctypes.c_uint
    lib.fl_state_name.restype = ctypes.c_char_p
    lib.fl_cause_name.restype = ctypes.c_char_p
    lib.fl_state_name.argtypes = [ctypes.c_int]
    lib.fl_cause_name.argtypes = [ctypes.c_int]
    return lib


# ---------------------------------------------------------------- "RTC RAM" và "flash"
def load_persist():
    try:
        with open(STATE_FILE) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def save_persist(p):
    tmp = STATE_FILE + ".tmp"
    with open(tmp, "w") as f:
        json.dump(p, f)
    os.replace(tmp, STATE_FILE)


class VirtualNode1:
    def __init__(self, args):
        self.args = args
        self.fl = load_fire_logic()
        self.lock = threading.RLock()
        self.cmd_q = queue.Queue()
        self.mqtt_q = queue.Queue()
        self.client = None
        self.connected = False
        self.stop = False

        p = load_persist()
        # "Flash": phiên bản firmware còn lại qua mọi lần chạy
        self.fw_version = p.get("fw_version", args.fw_version)
        self.persist = p
        self.boot(RST_POWERON, power_on=True)

    # ------------------------------------------------------------ khởi động (power-on hoặc reset mềm)
    def boot(self, reason, power_on=False):
        with self.lock:
            if power_on:  # rút điện: mất RTC RAM
                for k in ("state", "ota_pending", "ota_target"):
                    self.persist.pop(k, None)
            self.persist["boot_count"] = self.persist.get("boot_count", 0) + 1
            self.persist["fw_version"] = self.fw_version
            save_persist(self.persist)
            self.reset_reason = reason
            self.t0 = time.monotonic()
            self.fl.fl_init(0)
            self.state, self.cause, self.ind, self.since = FS_WARMUP, 0, 0, 0
            self.want = {"fan": False, "outlet": True, "lamp": False, "curtain": 0}
            self.temp, self.hum, self.light = 29.0, 65.0, 1800
            self.temp_read = self.temp   # giá trị "đọc được", gồm cả độ lệch sim heat (giống firmware)
            self.temp_ok, self.light_ok = False, True
            self.temp_seq = self.last_seq = 0
            self.sim_temp, self.sim_light = 0.0, 0
            self.dht_broken = self.light_broken = False
            self.dht_bad = self.light_stuck = 0
            self.mask_data = self.mask_hang = 0
            self.hung = {}  # task -> thời điểm bắt đầu treo (ms)
            self.restarted_at = {}
            self.retries = {t: 0 for t in SOFT_WDT}
            self.last_hang = {t: 0 for t in SOFT_WDT}
            self.isolated = set()
            self.motion_mode = "auto"
            self.motion = False
            self.node2_on = True
            self.node2_seen = False
            self.node2_rx_ms = self.last_motion_ms = 0
            self.node2_seq = self.node2_rx = self.node2_lost = 0
            self.link_on = {"espnow": True, "ble": True}
            self.espnow_seen = self.ble_seen = self.ble_connected = False
            self.espnow_rx_ms = self.ble_rx_ms = 0
            self.ble_rx = self.ble_lost = 0
            self.ble_rx_seq = 0
            self.espnow_was = False
            self.tx_seq = 0
            self.fire_applied = False
            self.dirty = True
            self.events = []
            self.ota_job = None
            self.ota_thread = None
            self.attrs_rerequested = False
            self.next = {"climate": 0, "light": 0, "fire": 0, "node2": 0, "tel": 0}

        self.log(f"== {FW_TITLE} {self.fw_version} (ẢO), boot #{self.persist['boot_count']}, reset reason {reason} ==")
        if reason in (RST_TASK_WDT,):
            self.event(f"Khởi động lại do watchdog/panic (reason {reason})")
        if self.persist.get("state") == FS_FIRE and self.fl.fl_restore():
            self.event(f"Khôi phục BÁO CHÁY sau khi khởi động lại (boot #{self.persist['boot_count']})")
            self.want.update(fan=False, outlet=False, lamp=False)
            self.state, self.cause, self.since = FS_FIRE, self.fl.fl_cause(), 0

    def now(self):
        return int((time.monotonic() - self.t0) * 1000) & 0xFFFFFFFF

    # ------------------------------------------------------------ log, sự kiện
    def log(self, msg):
        print(f"[{self.now() if hasattr(self, 't0') else 0:8d}] {msg}", flush=True)

    def event(self, text):
        # giống firmware (V13): tối đa 95 byte UTF-8, không cắt giữa ký tự
        text = text.encode("utf-8")[:95].decode("utf-8", errors="ignore")
        self.log(text)
        self.events.append(text)

    def fault_names(self, mask):
        names = [FAULT_NAMES[b] for b in range(4) if mask & (1 << b)]
        return ",".join(names) if names else "-"

    def faults(self):
        return self.mask_data | self.mask_hang

    def fault_report(self, bit, active, why=""):
        was = bool(self.mask_data & (1 << bit))
        if was == active:
            return
        self.mask_data = self.mask_data | (1 << bit) if active else self.mask_data & ~(1 << bit)
        name = FAULT_NAMES[bit]
        self.event(f"LỖI cảm biến {name}: {why}" if active else f"Cảm biến {name} hoạt động lại")
        self.dirty = True

    # ------------------------------------------------------------ thiết bị
    def outputs_request(self, dev, value, src):
        if dev != "all" and dev not in self.want:
            return False, "unknown_device"
        if self.state == FS_FIRE and dev != "all":
            self.event(f"Từ chối {dev}={value} từ {src}: đang báo cháy")
            return False, "fire_alarm_lock"
        if dev == "all":
            self.want.update(fan=False, outlet=False, lamp=False)
            self.event(f"{src}: tắt toàn bộ thiết bị")
        else:
            self.want[dev] = max(0, min(100, int(value))) if dev == "curtain" else bool(value)
            self.event(f"{src}: {dev} = {int(value)}")
        self.dirty = True
        return True, None

    def applied(self):
        fire = self.state == FS_FIRE
        return {
            "fan": False if fire else self.want["fan"],
            "outlet": False if fire else self.want["outlet"],
            "lamp": False if fire else self.want["lamp"],
            "curtain": FIRE_WINDOW_PCT if fire else self.want["curtain"],
        }

    # ------------------------------------------------------------ mô phỏng các luồng
    def task_running(self, task):
        return task not in self.hung and task not in self.isolated

    def tick_climate(self, now):
        if not self.task_running("climate"):
            return
        ok = not self.dht_broken
        if ok:
            self.dht_bad = 0
            self.fault_report(0, False)
            # dao động quanh 29 °C; quạt bật thì mát hơn ~1 °C
            target = 28.0 if self.applied()["fan"] else 29.0
            self.temp = max(24.0, min(36.0, self.temp + (target - self.temp) * 0.05 + random.uniform(-0.1, 0.1)))
            self.hum = max(45.0, min(85.0, self.hum + random.uniform(-0.4, 0.4)))
            self.temp_read = self.temp + self.sim_temp  # sim heat có hiệu lực ở lần đọc DHT20 kế tiếp
            self.temp_ok = True
            self.temp_seq += 1
        else:
            self.dht_bad += 1
            if self.dht_bad >= 3:
                self.temp_ok = False
                self.fault_report(0, True, "doc loi (ma -3)")

    def tick_light(self, now):
        if not self.task_running("light"):
            return
        if self.light_broken:
            raw = 4095   # cảm biến chập lên 3,3 V: dính trần phía sáng (V09: phía tối là phòng tối, hợp lệ)
        else:
            raw = max(0, min(4095, self.light + random.randint(-30, 30) + (700 if self.applied()["lamp"] else 0)))
        # giống light_health.h: chỉ dính trần phía sáng 60 s (300 mẫu x 200 ms) mới là lỗi
        self.light_stuck = self.light_stuck + 1 if raw >= 4090 else 0
        self.light_ok = self.light_stuck < 300
        self.fault_report(1, not self.light_ok, "dinh tran sang 60 s")
        self.light_val = max(0, min(4095, raw + self.sim_light))

    def tick_node2(self, now):
        # BLE: Node 1 kết nối / mất kết nối (firmware: ble_link.cpp)
        ble_up = self.node2_on and self.link_on["ble"]
        if ble_up != self.ble_connected:
            self.ble_connected = ble_up
            self.event("BLE: đã kết nối Node 2 AA:BB:CC:DD:EE:02 (ảo)" if ble_up else "BLE: mất kết nối Node 2, đang tìm lại")
            self.dirty = True
        if not self.node2_on:
            return
        if self.motion_mode == "auto":
            self.motion = random.random() < 0.15
        else:
            self.motion = self.motion_mode == "on"
        # Node 2 gửi CÙNG một gói (cùng seq) qua hai đường; Node 1 đếm gói mất riêng từng đường
        self.tx_seq += 1
        got = False
        if self.link_on["espnow"]:
            if self.args.loss and random.random() < self.args.loss:
                pass  # gói ESP-NOW này mất
            else:
                if self.espnow_seen and self.tx_seq > self.node2_seq + 1:
                    self.node2_lost += self.tx_seq - self.node2_seq - 1
                self.node2_seq = self.tx_seq
                self.espnow_seen = True
                self.espnow_rx_ms = now
                self.node2_rx += 1
                got = True
        if self.ble_connected:
            if self.ble_seen and self.tx_seq > self.ble_rx_seq + 1:
                self.ble_lost += self.tx_seq - self.ble_rx_seq - 1
            self.ble_rx_seq = self.tx_seq
            self.ble_seen = True
            self.ble_rx_ms = now
            self.ble_rx += 1
            got = True
        if not got:
            return
        self.node2_seen = True
        self.node2_rx_ms = now
        if self.motion:
            self.last_motion_ms = now

    def link_alive(self, seen, rx_ms, now):
        return seen and now - rx_ms <= NODE2_TIMEOUT_MS

    def vacant_seconds(self, now):
        if not self.node2_seen or now - self.node2_rx_ms > NODE2_TIMEOUT_MS:
            return -1
        return 0 if self.motion else (now - self.last_motion_ms) // 1000

    def tick_fire(self, now):
        if "fire" in self.hung:
            return
        temp = self.temp_read
        temp_ok = self.temp_ok and not (self.faults() & 1)
        light_ok = self.light_ok and not (self.faults() & 2)
        temp_new = self.temp_seq != self.last_seq
        self.last_seq = self.temp_seq
        changed = self.fl.fl_step(now, temp, int(temp_ok), int(temp_new), int(getattr(self, "light_val", self.light)), int(light_ok))
        self.ind = self.fl.fl_ind()
        if changed:
            self.state, self.cause, self.since = self.fl.fl_state(), self.fl.fl_cause(), now
            if self.state == FS_FIRE:
                self.want.update(fan=False, outlet=False, lamp=False)
            self.persist["state"] = self.state
            save_persist(self.persist)
            self.dirty = True
            sn = self.fl.fl_state_name(self.state).decode()
            cn = self.fl.fl_cause_name(self.cause).decode()
            self.event(f"Trạng thái phòng: {sn} ({cn}) T={temp:.1f} L={getattr(self, 'light_val', self.light)}")
        if self.state == FS_FIRE and not self.fire_applied and "act" not in self.hung:
            self.fire_applied = True
            self.event(f"Đã ngắt ổ cắm, tắt quạt, cửa sổ {FIRE_WINDOW_PCT}%: {now - self.since} ms sau phát hiện")
        if self.state != FS_FIRE:
            self.fire_applied = False

    def tick_watchdog(self, now):
        # Luồng lõi treo -> TWDT reset chip sau TWDT_S
        for task, since in list(self.hung.items()):
            if task in CORE_TASKS and now - since > TWDT_S * 1000:
                self.log(f"E (TWDT) Task watchdog got triggered: {task}")
                self.soft_reset(RST_TASK_WDT)
                return
        # Luồng cảm biến: watchdog mềm
        for task, limit in SOFT_WDT.items():
            if task in self.isolated:
                continue
            if task in self.hung and now - self.hung[task] > limit:
                self.event(f"WATCHDOG: luồng {task} không phản hồi {now - self.hung[task]} ms")
                del self.hung[task]
                self.mask_hang |= 1 << FAULT_BIT[task]
                self.last_hang[task] = now
                self.dirty = True
                if self.retries[task] >= RESTART_MAX:
                    self.isolated.add(task)
                    self.event(f"WATCHDOG: {task} vượt {RESTART_MAX} lần khởi động lại, cô lập")
                    continue
                self.retries[task] += 1
                self.event(f"WATCHDOG: khởi động lại {task} ({self.retries[task]}/{RESTART_MAX})")
                self.restarted_at[task] = now
            if self.restarted_at.get(task) and now - self.restarted_at[task] > 2000 and task not in self.hung:
                self.restarted_at[task] = 0
                self.mask_hang &= ~(1 << FAULT_BIT[task])
                self.event(f"WATCHDOG: {task} đã phục hồi")
                self.dirty = True
            if self.retries[task] and now - self.last_hang[task] > 60000:
                self.retries[task] = 0
        # Liên kết Node 2
        lost = (now - self.node2_rx_ms > NODE2_TIMEOUT_MS) if self.node2_seen else now > 15000
        if lost != bool(self.mask_data & 8):
            self.mask_data = self.mask_data | 8 if lost else self.mask_data & ~8
            self.event("Mất liên lạc với Node 2 (cả ESP-NOW và BLE)" if lost else "Node 2 kết nối lại")
            self.dirty = True
        en = self.link_alive(self.espnow_seen, self.espnow_rx_ms, now)
        if self.espnow_seen and en != self.espnow_was:
            self.espnow_was = en
            self.event("ESP-NOW: nhận lại gói của Node 2" if en else "ESP-NOW: không nhận được gói của Node 2")
            self.dirty = True

    # ------------------------------------------------------------ MQTT
    def telemetry(self):
        now = self.now()
        a = self.applied()
        d = {}
        if self.temp_ok:
            d["temperature"] = round(self.temp_read, 1)
            d["humidity"] = round(self.hum, 1)
        d.update({
            "light": getattr(self, "light_val", self.light),
            "state": self.fl.fl_state_name(self.state).decode(),
            "cause": self.fl.fl_cause_name(self.cause).decode(),
            "fire": self.state == FS_FIRE,
            "indicators": self.ind,
            **a,
            "faults": self.faults(),
            "fault_names": self.fault_names(self.faults()),
        })
        vac = self.vacant_seconds(now)
        d["node2_online"] = vac >= 0
        if vac >= 0:
            d["motion"] = self.motion
            d["vacant_s"] = vac
        d.update({"espnow_online": self.link_alive(self.espnow_seen, self.espnow_rx_ms, now),
                  "ble_online": self.link_alive(self.ble_seen, self.ble_rx_ms, now),
                  "ble_rx": self.ble_rx})
        d.update({"node2_rx": self.node2_rx, "node2_lost": self.node2_lost,
                  "uptime_s": now // 1000, "rssi": -55, "heap": 180000, "simulated": True})
        if self.sim_temp or self.sim_light:
            d["sim"] = True
        return d

    def publish(self, topic, payload):
        if self.client and self.connected:
            self.client.publish(topic, json.dumps(payload, ensure_ascii=False))

    def fw_state(self, state, err=None):
        d = {"fw_state": state}
        if err:
            d["fw_error"] = err
        self.publish("v1/devices/me/telemetry", d)
        self.log(f"OTA fw_state={state}{' (' + err + ')' if err else ''}")

    def request_fw_attrs(self):
        self.publish("v1/devices/me/attributes/request/1",
                     {"sharedKeys": "fw_title,fw_version,fw_size,fw_checksum,fw_checksum_algorithm"})

    def on_connected(self):
        self.publish("v1/devices/me/attributes", {
            "fw_title": FW_TITLE, "fw_version": self.fw_version, "ip": "virtual", "mac": "virtual",
            "boot_count": self.persist["boot_count"], "reset_reason": self.reset_reason, "simulated": True})
        fw = {"current_fw_title": FW_TITLE, "current_fw_version": self.fw_version}
        if self.persist.get("ota_pending"):
            ok = self.persist.get("ota_target") == self.fw_version
            fw["fw_state"] = "UPDATED" if ok else "FAILED"
            if not ok:
                fw["fw_error"] = "version_mismatch_after_boot"
            self.event(f"OTA: đang chạy phiên bản mới {self.fw_version}" if ok
                       else f"OTA: sau khi khởi động lại đang chạy {self.fw_version}, không phải {self.persist.get('ota_target')}")
            self.persist["ota_pending"] = 0
            save_persist(self.persist)
        self.publish("v1/devices/me/telemetry", fw)
        self.request_fw_attrs()
        self.event("MQTT: đã kết nối CoreIOT")

    def handle_rpc(self, req_id, req):
        method = req.get("method", "")
        p = req.get("params")
        devs = {"Fan": "fan", "Outlet": "outlet", "Lamp": "lamp", "Curtain": "curtain"}

        def to_int(v):
            if isinstance(v, bool):
                return int(v)
            if isinstance(v, (int, float)):
                return int(v)
            if isinstance(v, str):
                return 1 if v in ("true", "on") else int(v) if v.lstrip("-").isdigit() else 0
            if isinstance(v, dict):
                for k in ("value", "on", "enabled"):
                    if k in v:
                        return to_int(v[k])
            return 0

        if method.startswith("set") and method[3:] in devs:
            dev = devs[method[3:]]
            ok, err = self.outputs_request(dev, to_int(p), "CoreIOT")
            resp = {"ok": ok, "value": int(self.want[dev])}
            if err:
                resp["error"] = err
        elif method.startswith("get") and method[3:] in devs:
            v = self.want[devs[method[3:]]]
            resp = v if devs[method[3:]] == "curtain" else bool(v)
        elif method == "allOff":
            src = p.get("source", "") if isinstance(p, dict) else ""
            ok, _ = self.outputs_request("all", 0, "RuleChain" if src.lower() == "rulechain" else "CoreIOT")
            resp = {"ok": ok}
        elif method == "getState":
            resp = self.telemetry()
        elif method == "otaUrl":
            # V03: giống firmware, mặc định tắt (bật bằng --enable-ota-url)
            if self.args.enable_ota_url:
                resp = self.rpc_ota_url(p if isinstance(p, dict) else {})
            else:
                resp = {"ok": False, "error": "unknown_method"}
        else:
            resp = {"ok": False, "error": "unknown_method"}
        self.publish(f"v1/devices/me/rpc/response/{req_id}", resp)

    # ------------------------------------------------------------ OTA
    def rpc_ota_url(self, p):
        url, ver, sha = p.get("url", ""), p.get("version", ""), p.get("sha256", "")
        base = (self.args.fw_base or f"http://{self.args.host}") + "/"
        if self.ota_thread and self.ota_thread.is_alive():
            return {"ok": False, "error": "ota_in_progress"}
        if not url:
            return {"ok": False, "error": "missing_url"}
        if not url.startswith(base):
            return {"ok": False, "error": "bad_host"}
        if not ver:
            return {"ok": False, "error": "missing_version"}
        if len(ver) >= 16:
            return {"ok": False, "error": "version_too_long"}
        if not sha:
            return {"ok": False, "error": "missing_sha256"}
        if len(sha) != 64 or any(ch not in "0123456789abcdefABCDEF" for ch in sha):
            return {"ok": False, "error": "bad_sha256"}
        self.ota_job = {"url": url, "version": ver, "checksum": sha, "algo": "SHA256",
                        "size": 0, "source": "otaUrl"}
        self.event(f"OTA (otaUrl): yêu cầu phiên bản {ver}, có SHA-256")
        return {"ok": True}

    def handle_attrs(self, a, is_response):
        title, ver = a.get("fw_title", ""), a.get("fw_version", "")
        if not title or not ver:
            return
        if title != FW_TITLE:
            self.event(f"OTA: bỏ qua firmware '{title}' (không phải {FW_TITLE})")
            return
        if ver == self.fw_version or (self.ota_thread and self.ota_thread.is_alive()):
            return
        if len(ver) >= 16:
            self.fw_state("FAILED", "version_too_long")
            return
        ck, algo = a.get("fw_checksum", ""), a.get("fw_checksum_algorithm", "")
        if not ck or not algo:
            if not is_response and not self.attrs_rerequested:
                self.attrs_rerequested = True
                self.request_fw_attrs()
                return
            self.fw_state("FAILED", "missing_checksum")
            self.event(f"OTA: package {ver} thiếu checksum, bỏ qua")
            return
        self.attrs_rerequested = False
        algo_n = algo.upper().replace("-", "")
        if algo_n not in ("SHA256", "MD5"):
            self.fw_state("FAILED", "unsupported_checksum")
            self.event(f"OTA: checksum {algo} không hỗ trợ, hãy tạo package với SHA-256")
            return
        base = self.args.fw_base or f"http://{self.args.host}"
        self.ota_job = {"url": f"{base}/api/v1/{self.args.token}/firmware?title={title}&version={ver}",
                        "version": ver, "checksum": ck, "algo": algo_n, "size": int(a.get("fw_size") or 0),
                        "source": "CoreIOT"}
        self.event(f"OTA: có firmware {title} {ver} ({self.ota_job['size']} byte, {algo})")

    def ota_worker(self, job):
        """Tải thật (HTTP), băm thật; chỉ phần ghi flash là giả."""
        self.event(f"OTA: bắt đầu tải {FW_TITLE} {job['version']} (nguồn {job['source']})")
        self.fw_state("DOWNLOADING")
        h = hashlib.sha256() if job["algo"] == "SHA256" else hashlib.md5() if job["algo"] == "MD5" else None
        total, t0, err = 0, time.monotonic(), None
        try:
            with urllib.request.urlopen(job["url"], timeout=15) as r:
                length = int(r.headers.get("Content-Length") or 0)
                if job["size"] and length and length != job["size"]:
                    err = "size_mismatch"
                while not err:
                    if self.state == FS_FIRE:
                        err = "fire_alarm_during_ota"
                        break
                    chunk = r.read(2048)
                    if not chunk:
                        break
                    total += len(chunk)
                    if h:
                        h.update(chunk)
                if not err and length and total != length:
                    err = "incomplete"
        except urllib.error.HTTPError as e:
            err = f"http_{e.code}"
        except Exception as e:  # noqa: BLE001
            err = f"download_error:{type(e).__name__}"
        if not err:
            self.event(f"OTA: tải xong {total} byte sau {int((time.monotonic() - t0) * 1000)} ms")
            self.fw_state("DOWNLOADED")
            if h:
                if h.hexdigest().lower() != job["checksum"].lower():
                    err = "checksum_mismatch"
                else:
                    self.fw_state("VERIFIED")
        if err:
            self.event(f"OTA lỗi: {err}, vẫn chạy {self.fw_version}")
            self.fw_state("FAILED", err)
            if err == "fire_alarm_during_ota":
                self.ota_job = job  # thử lại khi hết báo cháy
            return
        self.fw_state("UPDATING")
        with self.lock:
            self.persist["ota_pending"] = 1
            self.persist["ota_target"] = job["version"]
            self.fw_version = job["version"]  # "ghi flash"
            save_persist(self.persist)
        self.event(f"OTA: khởi động lại vào {job['version']}")
        self.cmd_q.put("__reboot_sw")

    def maybe_start_ota(self):
        if not self.ota_job or (self.ota_thread and self.ota_thread.is_alive()) or not self.connected:
            return
        if self.state == FS_FIRE:
            if not self.ota_job.get("busy_logged"):
                self.ota_job["busy_logged"] = True
                self.fw_state("FAILED", "dang bao chay, se thu lai sau")
                self.event("OTA: hoãn vì đang báo cháy")
            return
        job, self.ota_job = self.ota_job, None
        self.ota_thread = threading.Thread(target=self.ota_worker, args=(job,), daemon=True)
        self.ota_thread.start()

    # ------------------------------------------------------------ lệnh (giống lệnh Serial)
    HELP = """Lệnh (giống Serial của firmware, thêm các lệnh chỉ có ở bản ảo):
  status                    in trạng thái
  sim heat <C> | sim light <n> | sim off
  ack                       xác nhận tại chỗ (như phím OK remote / nút BOOT)
  hang <climate|light|ui>   treo luồng cảm biến -> watchdog mềm
  hang <fire|act|fault>     treo luồng lõi -> TWDT reset sau 5 s
  reboot                    reset mềm (giữ RTC RAM)
  fault dht on|off          DHT20 đọc lỗi
  fault light on|off        cảm biến ánh sáng chập, dính trần 4095 (báo lỗi sau 60 s)
  motion auto|on|off        PIR của Node 2
  node2 on|off              bật/tắt Node 2 (cả hai đường)
  link espnow|ble on|off    bật/tắt riêng một đường tới Node 2 (T06 / T03)
  wait <s>                  (chỉ trong --run) chờ
  quit"""

    def run_cmd(self, line):
        parts = line.split()
        if not parts:
            return
        c = parts[0]
        try:
            if c == "help":
                print(self.HELP)
            elif c == "status":
                print(json.dumps(self.telemetry(), ensure_ascii=False))
            elif c == "ack":
                if self.fl.fl_ack(self.now()):
                    self.state, self.cause, self.since = self.fl.fl_state(), self.fl.fl_cause(), self.now()
                    self.persist["state"] = self.state
                    save_persist(self.persist)
                    self.dirty = True
                    self.event(f"Trạng thái phòng: NORMAL (local_ack) T={self.temp_read:.1f} L={getattr(self, 'light_val', self.light)}")
                self.event("Remote IR: xác nhận cảnh báo tại chỗ")
            elif c == "sim" and parts[1] == "heat":
                if not 0 <= float(parts[2]) <= 60:
                    print("sim heat: chỉ nhận 0..60")
                    return
                self.sim_temp = float(parts[2])
                self.event(f"[test] giả lập nhiệt +{self.sim_temp:.1f} C")
            elif c == "sim" and parts[1] == "light":
                if not 0 <= int(parts[2]) <= 4095:
                    print("sim light: chỉ nhận 0..4095")
                    return
                self.sim_light = int(parts[2])
                self.event(f"[test] giả lập ánh sáng +{self.sim_light}")
            elif c == "sim" and parts[1] == "off":
                self.sim_temp, self.sim_light = 0.0, 0
                self.event("[test] tắt giả lập")
            elif c == "hang" and (parts[1] in SOFT_WDT or parts[1] in CORE_TASKS):
                self.hung[parts[1]] = self.now()
                self.event(f"[test] luồng {parts[1]} bị treo có chủ đích")
            elif c == "reboot":
                self.soft_reset(RST_SW)
            elif c == "__reboot_sw":
                time.sleep(0.3)
                self.soft_reset(RST_SW)
            elif c == "fault" and parts[1] == "dht":
                self.dht_broken = parts[2] == "on"
            elif c == "fault" and parts[1] == "light":
                self.light_broken = parts[2] == "on"
            elif c == "motion" and parts[1] in ("auto", "on", "off"):
                self.motion_mode = parts[1]
            elif c == "node2" and parts[1] in ("on", "off"):
                self.node2_on = parts[1] == "on"
            elif c == "link" and len(parts) == 3 and parts[1] in self.link_on and parts[2] in ("on", "off"):
                self.link_on[parts[1]] = parts[2] == "on"
                self.log(f"đường {parts[1]}: {parts[2]}")
            elif c == "quit":
                self.stop = True
            else:
                print(f"Không hiểu lệnh {line!r}. Gõ 'help'.")
        except (IndexError, ValueError):
            print("Thiếu hoặc sai tham số. Gõ 'help'.")

    def soft_reset(self, reason):
        """Mất kết nối như chip khởi động lại; RTC RAM (trạng thái báo cháy, OTA) còn nguyên."""
        self.log("--- khởi động lại ---")
        if self.client:
            self.client.disconnect()
            self.client.loop_stop()
        self.connected = False
        while not self.mqtt_q.empty():  # bỏ bản tin của phiên cũ
            self.mqtt_q.get_nowait()
        time.sleep(1.5)  # thời gian boot
        self.boot(reason)
        self.start_mqtt()

    # ------------------------------------------------------------ vòng lặp
    def start_mqtt(self):
        try:
            c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"virtual-node1-{os.getpid()}")
        except AttributeError:  # paho-mqtt 1.x
            c = mqtt.Client(client_id=f"virtual-node1-{os.getpid()}")
        c.username_pw_set(self.args.token)

        def on_connect(cl, u, flags, rc, props=None):
            ok = (rc == 0) if isinstance(rc, int) else not rc.is_failure
            if not ok:
                print(f"MQTT bị từ chối: {rc} (sai access token?)")
                return
            cl.subscribe("v1/devices/me/rpc/request/+")
            cl.subscribe("v1/devices/me/attributes")
            cl.subscribe("v1/devices/me/attributes/response/+")
            self.mqtt_q.put(("connected", None, None))

        def on_disconnect(cl, u, *a):
            self.mqtt_q.put(("disconnected", None, None))

        def on_message(cl, u, msg):
            try:
                data = json.loads(msg.payload or b"{}")
            except ValueError:
                return
            self.mqtt_q.put(("msg", msg.topic, data))

        c.on_connect, c.on_disconnect, c.on_message = on_connect, on_disconnect, on_message
        c.reconnect_delay_set(1, 5)
        c.connect_async(self.args.host, self.args.port, keepalive=30)
        c.loop_start()
        self.client = c

    def process_mqtt(self):
        while True:
            try:
                kind, topic, data = self.mqtt_q.get_nowait()
            except queue.Empty:
                return
            if kind == "connected":
                self.connected = True
                self.on_connected()
            elif kind == "disconnected":
                if self.connected:
                    self.log("MQTT mất kết nối")
                self.connected = False
            elif topic.startswith("v1/devices/me/rpc/request/"):
                self.handle_rpc(topic.rsplit("/", 1)[-1], data)
            elif topic.startswith("v1/devices/me/attributes/response/"):
                self.handle_attrs(data.get("shared", {}), True)
            elif topic == "v1/devices/me/attributes":
                self.handle_attrs(data, False)

    def loop(self):
        self.start_mqtt()
        periods = {"climate": 1100, "light": 200, "fire": 200, "node2": 1000}
        while not self.stop:
            try:
                while True:
                    self.run_cmd(self.cmd_q.get_nowait())
            except queue.Empty:
                pass
            self.process_mqtt()
            now = self.now()
            for name, per in periods.items():
                if now >= self.next[name]:
                    self.next[name] = now + per
                    getattr(self, f"tick_{name}")(now)
            self.tick_watchdog(now)
            if self.connected:
                period = 1000 if self.state >= FS_PRE else 5000
                if self.dirty or now >= self.next["tel"]:
                    self.dirty = False
                    self.next["tel"] = now + period
                    self.publish("v1/devices/me/telemetry", self.telemetry())
                for _ in range(4):
                    if not self.events:
                        break
                    self.publish("v1/devices/me/telemetry", {"event": self.events.pop(0)})
                self.maybe_start_ota()
            time.sleep(0.05)
        if self.client:
            self.client.disconnect()
            self.client.loop_stop()


def stdin_reader(node):
    for line in sys.stdin:
        node.cmd_q.put(line.strip())
    node.cmd_q.put("quit")


def script_runner(node, script):
    for cmd in [c.strip() for c in script.split(";") if c.strip()]:
        if cmd.startswith("wait "):
            time.sleep(float(cmd.split()[1]))
        else:
            node.cmd_q.put(cmd)
    if not node.args.interactive:
        time.sleep(2)  # cho telemetry cuối kịp gửi
        node.cmd_q.put("quit")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default=os.environ.get("COREIOT_HOST", "app.coreiot.io"))
    ap.add_argument("--port", type=int, default=int(os.environ.get("COREIOT_PORT", "1883")))
    ap.add_argument("--token-env", default="COREIOT_TOKEN_NODE1",
                    help="tên biến môi trường chứa access token (mặc định COREIOT_TOKEN_NODE1)")
    ap.add_argument("--fw-base", default=os.environ.get("COREIOT_FW_BASE"),
                    help="gốc URL tải firmware OTA, mặc định http://<host>")
    ap.add_argument("--fw-version", default=FW_VERSION_DEFAULT, help="phiên bản firmware lúc đầu")
    ap.add_argument("--enable-ota-url", action="store_true",
                    help="bật RPC otaUrl, giống build firmware với -DENABLE_OTA_URL_RPC (mặc định tắt, V03)")
    ap.add_argument("--loss", type=float, default=0.0, help="tỉ lệ mất gói ESP-NOW giả lập, ví dụ 0.02")
    ap.add_argument("--run", help='kịch bản: "wait 8; sim heat 30; wait 6; ack"')
    ap.add_argument("--interactive", action="store_true", help="vẫn nhận lệnh từ bàn phím sau khi chạy --run")
    ap.add_argument("--reset", action="store_true", help="xóa trạng thái lưu (phiên bản firmware, boot count)")
    args = ap.parse_args()

    args.token = os.environ.get(args.token_env)
    if not args.token:
        sys.exit(f"Thiếu biến môi trường {args.token_env} (access token của device Node 1 trên CoreIOT)")
    if args.reset and os.path.exists(STATE_FILE):
        os.remove(STATE_FILE)

    node = VirtualNode1(args)
    if args.run:
        threading.Thread(target=script_runner, args=(node, args.run), daemon=True).start()
    if not args.run or args.interactive:
        print("Gõ 'help' để xem lệnh.")
        threading.Thread(target=stdin_reader, args=(node,), daemon=True).start()
    try:
        node.loop()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
