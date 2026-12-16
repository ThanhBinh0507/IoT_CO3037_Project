#!/usr/bin/env python3
"""
Giả lập phòng thứ hai (Phong-A102) trên CoreIOT để minh chứng phần "template" của T11:
cùng device profile KTX-Room, cùng một dashboard, đổi phòng bằng entity selector.

Đây là thiết bị GIẢ LẬP (không có phần cứng), dùng đúng khóa telemetry và RPC của Node 1.
Báo cáo phải ghi rõ A102 là giả lập.

Cài đặt:   pip install paho-mqtt
Chạy:      export COREIOT_TOKEN_A102=<access token của Phong-A102>
           python3 sim_room.py [--host app.coreiot.io] [--port 1883] [--period 5]
"""
import argparse
import json
import os
import random
import sys
import time

import paho.mqtt.client as mqtt

TELEMETRY = "v1/devices/me/telemetry"
ATTRS = "v1/devices/me/attributes"
RPC_REQ = "v1/devices/me/rpc/request/+"
RPC_RESP = "v1/devices/me/rpc/response/"


class Room:
    def __init__(self):
        self.temp = 29.0
        self.hum = 65.0
        self.light = 1800
        self.fan = False
        self.outlet = True
        self.lamp = False
        self.curtain = 0
        self.motion = False
        self.last_motion = time.time()
        self.t0 = time.time()
        self.rx = 0

    def step(self):
        """Biến thiên chậm, có người ra vào ngẫu nhiên. Phòng giả lập luôn ở NORMAL."""
        self.temp = min(36.0, max(26.0, self.temp + random.uniform(-0.15, 0.15) + (-0.05 if self.fan else 0.02)))
        self.hum = min(85.0, max(50.0, self.hum + random.uniform(-0.5, 0.5)))
        self.light = int(min(4095, max(0, self.light + random.randint(-40, 40))))
        self.motion = random.random() < 0.15
        if self.motion:
            self.last_motion = time.time()
        self.rx += 5

    def telemetry(self):
        now = time.time()
        return {
            "temperature": round(self.temp, 1),
            "humidity": round(self.hum, 1),
            "light": self.light + (900 if self.lamp else 0),
            "state": "NORMAL",
            "cause": "warmup_done",
            "fire": False,
            "indicators": 0,
            "fan": self.fan,
            "outlet": self.outlet,
            "lamp": self.lamp,
            "curtain": self.curtain,
            "faults": 0,
            "fault_names": "-",
            "node2_online": True,
            "motion": self.motion,
            "vacant_s": 0 if self.motion else int(now - self.last_motion),
            "node2_rx": self.rx,
            "node2_lost": 0,
            "espnow_online": True,
            "ble_online": True,
            "ble_rx": self.rx,
            "uptime_s": int(now - self.t0),
            "simulated": True,
        }


DEVICES = {"Fan": "fan", "Outlet": "outlet", "Lamp": "lamp", "Curtain": "curtain"}


def param_int(p):
    if isinstance(p, bool):
        return int(p)
    if isinstance(p, (int, float)):
        return int(p)
    if isinstance(p, str):
        return 1 if p in ("true", "on") else int(p) if p.lstrip("-").isdigit() else 0
    if isinstance(p, dict):
        for k in ("value", "on", "enabled"):
            if k in p:
                return param_int(p[k])
    return 0


def handle_rpc(room, method, params):
    """Trả về (payload phản hồi, có đổi trạng thái hay không), cùng quy ước với Node 1."""
    if method.startswith("set") and method[3:] in DEVICES:
        dev = DEVICES[method[3:]]
        v = param_int(params)
        setattr(room, dev, max(0, min(100, v)) if dev == "curtain" else bool(v))
        val = getattr(room, dev)
        print(f"RPC {method}({params}) -> {dev}={val}")
        return {"ok": True, "value": int(val)}, True
    if method.startswith("get") and method[3:] in DEVICES:
        val = getattr(room, DEVICES[method[3:]])
        return (val if isinstance(val, int) and not isinstance(val, bool) else bool(val)), False
    if method == "allOff":
        room.fan = room.outlet = room.lamp = False
        src = params.get("source", "CoreIOT") if isinstance(params, dict) else "CoreIOT"
        print(f"RPC allOff (nguồn {src})")
        return {"ok": True}, True
    if method == "getState":
        return room.telemetry(), False
    return {"ok": False, "error": "unknown_method"}, False


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default=os.environ.get("COREIOT_HOST", "app.coreiot.io"))
    ap.add_argument("--port", type=int, default=int(os.environ.get("COREIOT_PORT", "1883")))
    ap.add_argument("--period", type=float, default=5.0, help="chu kỳ gửi telemetry (s)")
    ap.add_argument("--count", type=int, default=0, help="dừng sau N lần gửi (0 = chạy mãi)")
    args = ap.parse_args()

    token = os.environ.get("COREIOT_TOKEN_A102")
    if not token:
        sys.exit("Thiếu biến môi trường COREIOT_TOKEN_A102 (access token của device Phong-A102)")

    room = Room()
    try:
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="sim-A102")
    except AttributeError:                      # paho-mqtt 1.x
        client = mqtt.Client(client_id="sim-A102")
    client.username_pw_set(token)

    dirty = {"v": False}

    def on_connect(c, userdata, flags, rc, props=None):
        print(f"MQTT kết nối: rc={rc}")
        c.subscribe(RPC_REQ)
        c.publish(ATTRS, json.dumps({"fw_title": "smartroom-sim", "fw_version": "sim", "simulated": True}))

    def on_message(c, userdata, msg):
        try:
            req = json.loads(msg.payload or b"{}")
        except ValueError:
            return
        req_id = msg.topic.rsplit("/", 1)[-1]
        resp, changed = handle_rpc(room, req.get("method", ""), req.get("params"))
        c.publish(RPC_RESP + req_id, json.dumps(resp))
        if changed:
            dirty["v"] = True

    client.on_connect = on_connect
    client.on_message = on_message
    client.connect(args.host, args.port, keepalive=60)
    client.loop_start()

    sent, last = 0, 0.0
    try:
        while args.count == 0 or sent < args.count:
            now = time.time()
            if dirty["v"] or now - last >= args.period:
                if not dirty["v"]:
                    room.step()
                dirty["v"] = False
                last = now
                client.publish(TELEMETRY, json.dumps(room.telemetry()))
                sent += 1
            time.sleep(0.1)
    except KeyboardInterrupt:
        pass
    finally:
        client.loop_stop()
        client.disconnect()


if __name__ == "__main__":
    main()
