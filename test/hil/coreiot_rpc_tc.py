#!/usr/bin/env python3
"""
Test Node 1 qua CoreIOT (T11, T12, TC2, TC7.5, TC11): gọi RPC hai chiều và đọc telemetry
bằng REST API của CoreIOT (ThingsBoard). Chỉ dùng thư viện chuẩn của Python.

  python test/hil/coreiot_rpc_tc.py --user <email CoreIOT> --password <mk> --device <Device ID A101>
  ... --fire --serial COM5              # khóa liên động + alarm khi cháy (tự kích bằng Serial)
  ... --a102 <Device ID A102>           # phòng giả lập (đang chạy tools/sim_room.py)

Device ID: CoreIOT -> Entities -> Devices -> chọn thiết bị -> "Copy device Id".
Script KHÔNG BAO GIỜ gửi một lệnh otaUrl hợp lệ. Bản chính: otaUrl phải trả unknown_method (V03).
"""
import argparse
import json
import sys
import time
import urllib.error
import urllib.request

from common import Report


class CoreIOT:
    def __init__(self, host, user, pw):
        self.host = host.rstrip("/")
        self.jwt = None
        self.jwt = self.call("POST", "/api/auth/login", {"username": user, "password": pw})["token"]

    def call(self, method, path, body=None, timeout=20):
        data = json.dumps(body).encode() if body is not None else None
        req = urllib.request.Request(self.host + path, data=data, method=method)
        req.add_header("Content-Type", "application/json")
        if self.jwt:
            req.add_header("X-Authorization", "Bearer " + self.jwt)
        with urllib.request.urlopen(req, timeout=timeout) as r:
            t = r.read()
            return json.loads(t) if t else None

    def rpc(self, dev, method, params=None, timeout_ms=8000):
        t0 = time.monotonic()
        try:
            out = self.call("POST", f"/api/plugins/rpc/twoway/{dev}",
                            {"method": method, "params": params if params is not None else {}, "timeout": timeout_ms},
                            timeout=timeout_ms / 1000 + 5)
            return out, (time.monotonic() - t0) * 1000, None
        except urllib.error.HTTPError as e:
            return None, (time.monotonic() - t0) * 1000, f"HTTP {e.code}"
        except OSError as e:
            return None, (time.monotonic() - t0) * 1000, str(e)

    def latest(self, dev, keys):
        r = self.call("GET", f"/api/plugins/telemetry/DEVICE/{dev}/values/timeseries?keys={','.join(keys)}")
        return {k: (int(v[0]["ts"]), v[0]["value"]) for k, v in (r or {}).items() if v}

    def history(self, dev, key, secs):
        now = int(time.time() * 1000)
        r = self.call("GET", f"/api/plugins/telemetry/DEVICE/{dev}/values/timeseries?keys={key}"
                             f"&startTs={now - secs * 1000}&endTs={now}&limit=500&agg=NONE")
        return sorted(int(p["ts"]) for p in (r or {}).get(key, []))

    def alarms(self, dev):
        r = self.call("GET", f"/api/alarm/DEVICE/{dev}?pageSize=20&page=0&sortProperty=createdTime&sortOrder=DESC")
        return (r or {}).get("data", [])


def basics(c, dev, rep, n_rtt):
    st, ms, err = c.rpc(dev, "getState")
    if err or not isinstance(st, dict):
        rep.result("T11", "getState không trả lời (thiết bị offline?)", "FAIL", note=err or str(st))
        return None
    rep.check("T11", "RPC getState trả trạng thái đầy đủ", {"state", "fan", "outlet", "lamp", "curtain"} <= set(st),
              f"{ms:.0f}", "ms", note=st.get("state"))

    keys = ["state", "temperature", "humidity", "light", "fan", "outlet", "node2_online", "current_fw_version"]
    lt = c.latest(dev, keys)
    now = time.time() * 1000
    age = (now - max(t for t, _ in lt.values())) / 1000 if lt else 1e9
    rep.check("TC11", "telemetry mới nhất trên CoreIOT không cũ hơn 15 s", age <= 15, f"{age:.1f}", "s")
    miss = [k for k in keys[:7] if k not in lt]
    rep.check("TC11", "CoreIOT có đủ khóa telemetry chính", not miss, len(lt), note=",".join(miss))
    ts = c.history(dev, "state", 60)
    if len(ts) > 3:
        gaps = [(b - a) / 1000 for a, b in zip(ts, ts[1:])]
        rep.stats("F01", "khoảng cách giữa hai bản tin telemetry (60 s gần nhất)", gaps, "s",
                  limit=7 if st["state"] == "NORMAL" else 2)

    rtt = []
    for _ in range(n_rtt):
        _, ms, err = c.rpc(dev, "getFan")
        if not err:
            rtt.append(ms)
    rep.stats("T11", "độ trễ RPC hai chiều CoreIOT -> Node 1 -> CoreIOT", rtt, "ms", limit=3000)
    return st


def control(c, dev, rep, st):
    if st["state"] == "FIRE":
        return rep.result("T11", "đang FIRE, bỏ qua thử điều khiển", "SKIP")
    old = bool(st["lamp"])
    r, ms, _ = c.rpc(dev, "setLamp", not old)
    g, _, _ = c.rpc(dev, "getLamp")
    rep.check("T11", "setLamp đổi trạng thái, getLamp đọc lại đúng", isinstance(r, dict) and r.get("ok") and g == (not old),
              f"{ms:.0f}", "ms")
    c.rpc(dev, "setLamp", old)
    for p in ({"value": 1}, "on", 1):
        r, _, _ = c.rpc(dev, "setLamp", p)
        ok = isinstance(r, dict) and r.get("value") == 1
        c.rpc(dev, "setLamp", old)
        rep.check("T11", f"setLamp nhận tham số {json.dumps(p)}", ok)
    oc = st["curtain"]
    r, _, _ = c.rpc(dev, "setCurtain", 150)
    rep.check("T11", "setCurtain 150 -> kẹp về 100", isinstance(r, dict) and r.get("value") == 100, r)
    g, _, _ = c.rpc(dev, "getCurtain")
    rep.check("T11", "getCurtain trả số (cho widget slider)", isinstance(g, int) and not isinstance(g, bool), g)
    c.rpc(dev, "setCurtain", oc)


def forbidden(c, dev, rep):
    for m in ("ackFire", "ack", "resetAlarm", "clearFire", "setState", "fire_ack", "reboot"):
        r, _, err = c.rpc(dev, m, {"value": 1})
        rep.check("TC2", f"RPC '{m}' không tồn tại (không có đường từ xa tắt báo cháy)",
                  isinstance(r, dict) and r.get("error") == "unknown_method", (r or {}).get("error") if isinstance(r, dict) else err)
    # V03: bản chính không có RPC otaUrl; bản build với ENABLE_OTA_URL_RPC đòi URL CoreIOT + sha256
    r, _, err = c.rpc(dev, "otaUrl", {})
    if isinstance(r, dict) and r.get("error") == "unknown_method":
        rep.check("V03", "otaUrl không tồn tại trong bản chính (unknown_method)", True)
        return
    rep.result("V03", "thiết bị đang chạy bản có ENABLE_OTA_URL_RPC", "INFO", note="chỉ dùng khi thử nghiệm")
    cases = [({}, "missing_url"),
             ({"url": "http://evil.example/x.bin", "version": "9.9.9", "sha256": "0" * 64}, "bad_host"),
             ({"url": "http://app.coreiot.io/x.bin"}, "missing_version"),
             ({"url": "http://app.coreiot.io/x.bin", "version": "9.9.9"}, "missing_sha256"),
             ({"url": "http://app.coreiot.io/x.bin", "version": "9.9.9", "sha256": "abc"}, "bad_sha256"),
             ({"url": "http://app.coreiot.io/x.bin", "version": "x" * 20, "sha256": "0" * 64}, "version_too_long")]
    for p, want in cases:
        r, _, err = c.rpc(dev, "otaUrl", p)
        rep.check("TC7", f"otaUrl {list(p) or 'rỗng'} -> {want}", isinstance(r, dict) and r.get("error") == want,
                  (r or {}).get("error") if isinstance(r, dict) else err,
                  note="giả định COREIOT_FW_BASE = http://app.coreiot.io")


def fire(c, dev, rep, serial_port):
    node = None
    if serial_port:
        from serial_tc import Node1
        node = Node1(serial_port, rep)
        node.to_normal()
        c.rpc(dev, "setFan", True)
        t_trigger = time.time()
        node.send("sim heat 35")
    else:
        input("Gõ 'sim heat 35' trên Serial Monitor của Node 1 rồi nhấn Enter... ")
        t_trigger = time.time()
    seen = None
    for _ in range(30):
        lt = c.latest(dev, ["state"])
        if lt.get("state", (0, ""))[1] == "FIRE":
            seen = lt["state"][0] / 1000
            break
        time.sleep(0.5)
    rep.check("TC2", "CoreIOT nhận state=FIRE", seen is not None,
              f"{seen - t_trigger:.1f}" if seen else "", "s", note="tính từ lúc gõ lệnh, gồm chu kỳ DHT20")
    st, _, _ = c.rpc(dev, "getState")
    rep.check("TC2", "getState: FIRE, quạt + ổ cắm tắt", isinstance(st, dict) and st.get("state") == "FIRE"
              and not st.get("fan") and not st.get("outlet"))
    for m in ("setOutlet", "setFan", "setLamp", "setCurtain"):
        r, _, _ = c.rpc(dev, m, True if m != "setCurtain" else 0)
        rep.check("TC2", f"{m} khi FIRE -> fire_alarm_lock", isinstance(r, dict) and r.get("error") == "fire_alarm_lock",
                  (r or {}).get("error") if isinstance(r, dict) else r)
    r, _, _ = c.rpc(dev, "allOff", {"source": "rulechain"})
    rep.check("TC2", "allOff khi FIRE vẫn được chấp nhận", isinstance(r, dict) and r.get("ok") is True)
    time.sleep(4)
    ts = c.history(dev, "state", 4)
    if len(ts) > 1:
        rep.stats("F01", "chu kỳ telemetry khi FIRE (mong đợi ~1 s)", [(b - a) / 1000 for a, b in zip(ts, ts[1:])], "s", limit=1.6)
    al = [a for a in c.alarms(dev) if a.get("type") == "Fire" and "ACTIVE" in a.get("status", "")]
    rep.check("T12", "RuleChain tạo alarm 'Fire' đang ACTIVE", bool(al), al[0].get("severity") if al else "không có",
              note="cần RuleChain theo docs/coreiot-setup.md mục 3.2")
    if node:
        node.send("sim off")
        time.sleep(1)
        node.send("ack")
        time.sleep(6)
        al = [a for a in c.alarms(dev) if a.get("type") == "Fire" and "ACTIVE" in a.get("status", "")]
        rep.check("T12", "xác nhận tại chỗ -> alarm 'Fire' được xóa (CLEARED)", not al)
        node.close()


def a102(c, dev, rep):
    st, ms, err = c.rpc(dev, "getState")
    rep.check("TC11", "phòng giả lập A102 trả lời getState", isinstance(st, dict) and st.get("simulated") is True,
              f"{ms:.0f}", "ms", note=err or "")
    r, _, _ = c.rpc(dev, "setFan", True)
    rep.check("TC11", "A102 nhận setFan", isinstance(r, dict) and r.get("ok"))
    c.rpc(dev, "setFan", False)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default="https://app.coreiot.io")
    ap.add_argument("--user", required=True)
    ap.add_argument("--password", required=True)
    ap.add_argument("--device", required=True, help="Device ID của Phong-A101 (Node 1 thật)")
    ap.add_argument("--a102", help="Device ID của Phong-A102 (giả lập)")
    ap.add_argument("--rtt", type=int, default=20, help="số lần đo độ trễ RPC")
    ap.add_argument("--fire", action="store_true")
    ap.add_argument("--serial", help="cổng Serial của Node 1 để tự kích FIRE (cần pyserial)")
    a = ap.parse_args()

    rep = Report("coreiot")
    try:
        c = CoreIOT(a.host, a.user, a.password)
    except (OSError, KeyError, urllib.error.HTTPError) as e:
        rep.result("TC0", "đăng nhập CoreIOT thất bại", "FAIL", note=str(e))
        return rep.close()
    st = basics(c, a.device, rep, a.rtt)
    if st:
        control(c, a.device, rep, st)
        forbidden(c, a.device, rep)
        if a.fire:
            fire(c, a.device, rep, a.serial)
    if a.a102:
        a102(c, a.a102, rep)
    return rep.close()


if __name__ == "__main__":
    sys.exit(main())
