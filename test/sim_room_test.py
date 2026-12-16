#!/usr/bin/env python3
"""
Test tools/sim_room.py (phòng giả lập A102) mà không cần broker MQTT hay paho-mqtt:
  - RPC trả lời cùng quy ước với firmware Node 1 (setX/getX/allOff/getState/lỗi)
  - telemetry của phòng giả lập có đủ các khóa mà firmware gửi, để cùng một dashboard
    (device profile + entity alias, T11) hiển thị được cả A101 thật và A102 giả lập.
Chạy: python3 test/sim_room_test.py
"""
import importlib.util
import pathlib
import re
import sys
import types

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.modules.setdefault("paho", types.ModuleType("paho"))
fake = types.ModuleType("paho.mqtt.client")
sys.modules["paho.mqtt"] = types.ModuleType("paho.mqtt")
sys.modules["paho.mqtt.client"] = fake
spec = importlib.util.spec_from_file_location("sim_room", ROOT / "tools" / "sim_room.py")
sim = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sim)

passed = failed = 0


def check(cond, msg):
    global passed, failed
    if cond:
        passed += 1
    else:
        failed += 1
        print("  FAIL:", msg)


print("RPC giống firmware")
room = sim.Room()
resp, changed = sim.handle_rpc(room, "setFan", True)
check(resp == {"ok": True, "value": 1} and changed and room.fan, "setFan true")
for p in ("on", "true", 1, {"value": 1}, {"enabled": True}):
    room.fan = False
    sim.handle_rpc(room, "setFan", p)
    check(room.fan, f"setFan {p!r} -> bật")
sim.handle_rpc(room, "setFan", "abc")
check(not room.fan, "tham số lạ -> 0 (giống atoi của firmware)")
resp, _ = sim.handle_rpc(room, "setCurtain", 150)
check(room.curtain == 100 and resp["value"] == 100, "cửa sổ kẹp về 100")
resp, _ = sim.handle_rpc(room, "getCurtain", None)
check(resp == 100 and not isinstance(resp, bool), "getCurtain trả số")
resp, _ = sim.handle_rpc(room, "getFan", None)
check(resp is False, "getFan trả bool trần (widget switch)")
room.fan = room.lamp = room.outlet = True
resp, _ = sim.handle_rpc(room, "allOff", {"source": "rulechain"})
check(resp == {"ok": True} and not (room.fan or room.lamp or room.outlet), "allOff")
for bad in ("ackFire", "resetAlarm", "setState", "", "otaUrl"):
    resp, changed = sim.handle_rpc(room, bad, {})
    check(resp == {"ok": False, "error": "unknown_method"} and not changed, f"'{bad}' -> unknown_method")

print("telemetry giả lập so với firmware")
src = (ROOT / "node1_room_controller/src/comm.cpp").read_text(encoding="utf-8")
body = src.split("void build_state_json", 1)[1].split("\n}\n", 1)[0]
fw_keys = set(re.findall(r'd\["(\w+)"\]', body))
sim_keys = set(room.telemetry())
missing = sorted(fw_keys - sim_keys)
check(len(fw_keys) >= 15, f"đọc được {len(fw_keys)} khóa telemetry của firmware")
# rssi, heap là số đo phần cứng: phòng giả lập không có cũng chấp nhận được
# sim, test_build: cờ chỉ có khi đang giả lập / bản thử nghiệm (V08), không phải số đo
check(not (set(missing) - {"rssi", "heap", "sim", "test_build"}), f"phòng giả lập thiếu khóa: {missing}")
if missing:
    print(f"    ghi chú: A102 không gửi {missing} -> widget tương ứng trống trên dashboard A102")
check(room.telemetry().get("simulated") is True, "telemetry đánh dấu simulated=true")

print(f"RESULT sim_room pass={passed} fail={failed} known=0 fixed=0")
sys.exit(1 if failed else 0)
