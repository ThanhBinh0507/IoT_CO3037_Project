#!/usr/bin/env python3
"""
Test webserver local của Node 1 (T07, TC8, TC10) từ máy tính cùng mạng Wi-Fi. Chỉ dùng thư viện chuẩn.

  python test/hil/web_tc.py --host smartroom.local --user admin --password <WEB_PASS>
  python test/hil/web_tc.py --host 192.168.1.50 --password ... --latency 100 --no-internet
  python test/hil/web_tc.py --host ... --password ... --fire --serial COM5   # khóa liên động khi cháy
  python test/hil/web_tc.py --host ... --password ... --brute --dos           # lỗ hổng V15, V07

Mặc định: xác thực, chỉ-POST, chống CSRF, CORS, điều khiển, 30 lần đo độ trễ.
--no-internet  đánh dấu lần đo là "rút dây WAN của router, Wi-Fi vẫn còn" (TC8, V06)
--fire         kiểm tra khóa liên động; cần Node 1 đang FIRE: tự kích bằng --serial, hoặc
               tự gõ 'sim heat 35' trên Serial Monitor trước khi chạy
"""
import argparse
import base64
import http.client
import json
import socket
import sys
import threading
import time

from common import Report


class Web:
    def __init__(self, host, port, user, pw, timeout=6):
        self.host, self.port, self.timeout = host, port, timeout
        self.auth = "Basic " + base64.b64encode(f"{user}:{pw}".encode()).decode()

    def req(self, method, path, body=None, headers=None, auth=True, auth_value=None):
        h = dict(headers or {})
        if auth:
            h["Authorization"] = auth_value or self.auth
        if body is not None:
            h.setdefault("Content-Type", "application/x-www-form-urlencoded")
        c = http.client.HTTPConnection(self.host, self.port, timeout=self.timeout)
        t0 = time.monotonic()
        try:
            c.request(method, path, body=body, headers=h)
            r = c.getresponse()
            data = r.read()
            return r.status, dict(r.getheaders()), data, (time.monotonic() - t0) * 1000
        finally:
            c.close()

    def state(self):
        s, _, d, ms = self.req("GET", "/api/state")
        return (json.loads(d) if s == 200 else None), ms

    def set(self, dev, v, header=True):
        h = {"X-Room-Req": "1"} if header else {}
        s, _, d, _ = self.req("POST", "/api/set", body=f"dev={dev}&v={v}", headers=h)
        try:
            return s, json.loads(d)
        except ValueError:
            return s, {}


def basics(w, rep):
    s, h, _, _ = w.req("GET", "/", auth=False)
    rep.check("TC10", "trang chủ không đăng nhập -> 401 + yêu cầu Basic", s == 401 and "Basic" in h.get("WWW-Authenticate", ""), s)
    s, _, _, _ = w.req("GET", "/api/state", auth=False)
    rep.check("TC10", "/api/state không đăng nhập -> 401", s == 401, s)
    s, _, _, _ = w.req("POST", "/api/set", body="dev=outlet&v=0", headers={"X-Room-Req": "1"}, auth=False)
    rep.check("TC10", "/api/set không đăng nhập -> 401", s == 401, s)
    bad = "Basic " + base64.b64encode(b"admin:sai-mat-khau").decode()
    s, _, _, _ = w.req("GET", "/api/state", auth_value=bad)
    rep.check("TC10", "sai mật khẩu -> 401", s == 401, s)

    st, ms = w.state()
    if not st:
        rep.result("TC10", "đăng nhập đúng nhưng /api/state lỗi (sai --password?)", "FAIL")
        return None
    need = {"state", "fan", "outlet", "lamp", "curtain", "faults", "node2_online", "events"}
    rep.check("T07", "/api/state trả JSON đủ khóa", need <= set(st), f"{len(st)} khóa", note=",".join(sorted(need - set(st))))
    rep.result("T07", "trạng thái hiện tại", "INFO", st["state"], note=f"T={st.get('temperature')} events={len(st.get('events', []))}")

    s, _, _, _ = w.req("GET", "/api/set?dev=outlet&v=0")
    rep.check("TC10", "GET /api/set bị từ chối (chỉ nhận POST)", s in (404, 405), s)
    s, r = w.set("outlet", 0, header=False)
    rep.check("TC10", "POST thiếu header X-Room-Req -> 403 (chống CSRF)", s == 403, s)
    s, h, _, _ = w.req("OPTIONS", "/api/set", headers={"Origin": "http://evil.example",
                                                       "Access-Control-Request-Method": "POST",
                                                       "Access-Control-Request-Headers": "x-room-req"})
    rep.check("TC10", "preflight CORS từ trang lạ không được cho phép",
              "Access-Control-Allow-Origin" not in h, s, note=h.get("Access-Control-Allow-Origin", ""))
    s, r = w.set("tv", 1)
    rep.check("T07", "thiết bị lạ -> unknown_device", r.get("error") == "unknown_device", r.get("error"))
    return st


def control(w, rep, st):
    if st["state"] == "FIRE":
        return rep.result("T07", "đang FIRE, bỏ qua thử điều khiển", "SKIP")
    old = st["lamp"]
    t0 = time.monotonic()
    s, r = w.set("lamp", 0 if old else 1)
    st2, _ = w.state()
    rep.check("T07", "bật/tắt đèn từ web", r.get("ok") is True and st2 and st2["lamp"] != old,
              f"{(time.monotonic() - t0) * 1000:.0f}", "ms")
    w.set("lamp", 1 if old else 0)
    old_c = st["curtain"]
    w.set("curtain", 150)
    st3, _ = w.state()
    rep.check("T07", "cửa sổ 150 % được kẹp về 100", st3 and st3["curtain"] == 100, st3["curtain"] if st3 else "?")
    w.set("curtain", old_c)


def latency(w, rep, n, no_internet):
    tag = "mất Internet, còn Wi-Fi" if no_internet else "bình thường"
    vals, errs = [], 0
    for _ in range(n):
        try:
            _, ms = w.state()
            vals.append(ms)
        except (OSError, http.client.HTTPException):
            errs += 1
        time.sleep(0.2)
    rep.stats("TC8", f"độ trễ /api/state ({tag})", vals, "ms", limit=1000 if not no_internet else None)
    rep.check("TC8", f"số yêu cầu lỗi ({tag})", errs == 0, errs)
    if no_internet and vals:
        rep.check("V06", "web vẫn nhanh khi mất Internet (max ≤ 1000 ms)", max(vals) <= 1000,
                  f"{max(vals):.0f}", "ms", note="web bất đồng bộ, không chờ mqtt.connect (đợt 5)")


def fire_lock(w, rep, serial_port):
    node = None
    if serial_port:
        from serial_tc import Node1
        node = Node1(serial_port, rep)
        node.to_normal()
        node.send("sim heat 35")
        time.sleep(3)
    st, _ = w.state()
    if not st or st["state"] != "FIRE":
        rep.result("TC2", "Node 1 không ở FIRE: bỏ qua thử khóa liên động", "SKIP",
                   note="dùng --serial COMx hoặc gõ 'sim heat 35' trên Serial")
        return
    rep.check("TC2", "web hiển thị FIRE, quạt + ổ cắm tắt", not st["fan"] and not st["outlet"], st["state"])
    for dev in ("outlet", "fan", "lamp", "curtain"):
        s, r = w.set(dev, 1)
        rep.check("TC2", f"web bật {dev} khi FIRE -> fire_alarm_lock", r.get("error") == "fire_alarm_lock", r.get("error"))
    s, r = w.set("all", 0)
    rep.check("TC2", "web 'tắt tất cả' khi FIRE vẫn được chấp nhận", r.get("ok") is True)
    for path in ("/api/ack", "/api/reset", "/api/state?ack=1"):
        w.req("POST", path, body="", headers={"X-Room-Req": "1"})
    s, r = w.set("state", 1)
    st2, _ = w.state()
    rep.check("TC2", "không có đường web nào tắt được báo cháy", st2 and st2["state"] == "FIRE", st2["state"] if st2 else "?")
    if node:
        node.send("sim off")
        node.send("ack")
        node.close()


def brute(w, rep, n=30):
    t0, codes = time.monotonic(), []
    for k in range(n):
        bad = "Basic " + base64.b64encode(f"admin:doan{k}".encode()).decode()
        s, _, _, _ = w.req("GET", "/api/state", auth_value=bad)
        codes.append(s)
    rate = n / (time.monotonic() - t0)
    limited = any(c in (429, 403) for c in codes) or rate < 1
    rep.check("V15", "có giới hạn khi đoán mật khẩu liên tục", limited, f"{rate:.1f}", "lần thử/s", known="V15")
    st, _ = w.state()
    rep.check("V15", "mật khẩu đúng vẫn vào được sau khi bị dò", st is not None)


def slowloris(w, rep, secs=20):
    rep.log("V07: một kết nối gửi header thật chậm, đo /api/state song song")
    stop = threading.Event()

    def attacker():
        try:
            s = socket.create_connection((w.host, w.port), timeout=5)
            s.sendall(b"GET / HTTP/1.1\r\nHost: x\r\n")
            while not stop.is_set():
                s.sendall(b"X")
                time.sleep(0.5)
        except OSError:
            pass

    th = threading.Thread(target=attacker, daemon=True)
    th.start()
    time.sleep(0.5)
    vals, errs, t_end = [], 0, time.monotonic() + secs
    while time.monotonic() < t_end:
        try:
            _, ms = w.state()
            vals.append(ms)
        except (OSError, http.client.HTTPException):
            errs += 1
        time.sleep(1)
    stop.set()
    worst = max(vals) if vals else float("inf")
    rep.check("V07", "một kết nối chậm không làm treo web (max ≤ 3000 ms, không lỗi)", worst <= 3000 and errs == 0,
              f"max={worst:.0f} lỗi={errs}", "ms", note="ESPAsyncWebServer: mỗi kết nối xử lý độc lập (đợt 5)")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default="smartroom.local")
    ap.add_argument("--port", type=int, default=80)
    ap.add_argument("--user", default="admin")
    ap.add_argument("--password", required=True)
    ap.add_argument("--latency", type=int, default=30, help="số lần đo độ trễ")
    ap.add_argument("--no-internet", action="store_true")
    ap.add_argument("--fire", action="store_true")
    ap.add_argument("--serial", help="cổng Serial của Node 1 để tự kích FIRE (cần pyserial)")
    ap.add_argument("--brute", action="store_true")
    ap.add_argument("--dos", action="store_true")
    a = ap.parse_args()

    rep = Report("web")
    w = Web(a.host, a.port, a.user, a.password)
    try:
        st = basics(w, rep)
        if st:
            control(w, rep, st)
            latency(w, rep, a.latency, a.no_internet)
            if a.fire:
                fire_lock(w, rep, a.serial)
            if a.brute:
                brute(w, rep)
            if a.dos:
                slowloris(w, rep)
    except (OSError, http.client.HTTPException) as e:
        rep.result("TC0", f"không kết nối được {a.host}:{a.port}", "FAIL", note=str(e))
    return rep.close()


if __name__ == "__main__":
    sys.exit(main())
