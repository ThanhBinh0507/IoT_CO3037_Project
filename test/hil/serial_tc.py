#!/usr/bin/env python3
"""
Test trên kit qua cổng Serial của Node 1 (dùng các lệnh thử nghiệm có sẵn trong firmware:
status, ack, sim heat, sim light, sim off, hang <luồng>). Sinh log + CSV cho Chương 4.
Cần BẢN THỬ NGHIỆM của Node 1 (V08): pio run -d node1_room_controller -e yolo_uno_test -t upload

  pip install pyserial
  python test/hil/serial_tc.py --port COM5                 # Windows (xem Device Manager)
  python test/hil/serial_tc.py --port /dev/ttyACM0 --repeat 10 --reboot

Mặc định chạy: TC1 (độ trễ báo cháy, lặp --repeat lần), TC1b (xác nhận chéo),
TC3 (watchdog mềm 3 luồng), TC5 (chất lượng ESP-NOW nếu có Node 2), V01 (đèn bật, ~3 phút).
Thêm:  --reboot       TC4: treo luồng lõi -> TWDT reset -> khôi phục FIRE (chip khởi động lại 3 lần)
       --destructive  treo DHT20 4 lần -> bị cô lập; kết thúc bằng reboot
       --interactive  các bước cần người: PIR (đi qua cửa), V09 (che cảm biến ánh sáng)
       --skip-long    bỏ V01 (3 phút)
KHÔNG đốt lửa thật: mọi kịch bản cháy dùng 'sim heat' / 'sim light'.
"""
import argparse
import re
import sys
import threading
import time

from common import Report

try:
    import serial  # pyserial
except ImportError:
    serial = None


class Node1:
    """Cổng Serial của Node 1, tự mở lại khi chip khởi động lại (USB native của ESP32-S3 biến mất vài giây)."""

    def __init__(self, port, report, baud=115200):
        if serial is None:
            sys.exit("Thiếu pyserial: pip install pyserial")
        self.port, self.baud, self.rep = port, baud, report
        self.lines = []          # (thời điểm host, dòng)
        self.lock = threading.Lock()
        self.ser = None
        self.alive = True
        self._open(timeout=10)
        threading.Thread(target=self._reader, daemon=True).start()

    def _open(self, timeout):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            try:
                s = serial.Serial()
                s.port, s.baudrate, s.timeout = self.port, self.baud, 0.2
                s.dtr = False       # không để việc mở cổng làm reset chip
                s.rts = False
                s.open()
                self.ser = s
                return True
            except (serial.SerialException, OSError):
                time.sleep(0.3)
        return False

    def _reader(self):
        buf = b""
        while self.alive:
            try:
                if self.ser is None:
                    raise serial.SerialException("closed")
                chunk = self.ser.read(256)
            except (serial.SerialException, OSError):
                if self.ser:
                    try:
                        self.ser.close()
                    except Exception:
                        pass
                self.ser = None
                self.rep.log("(cổng Serial mất kết nối, chờ chip khởi động lại...)")
                if not self._open(timeout=30):
                    self.rep.log("(không mở lại được cổng sau 30 s)")
                    return
                self.rep.log("(đã mở lại cổng Serial)")
                continue
            buf += chunk
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                line = raw.decode("utf-8", "replace").rstrip("\r")
                if line:
                    with self.lock:
                        self.lines.append((time.monotonic(), line))
                    self.rep.log("  < " + line)

    def mark(self):
        with self.lock:
            return len(self.lines)

    def send(self, cmd):
        self.rep.log("  > " + cmd)
        for _ in range(50):
            if self.ser:
                try:
                    self.ser.write((cmd + "\n").encode())
                    return time.monotonic()
                except (serial.SerialException, OSError):
                    pass
            time.sleep(0.2)
        raise RuntimeError("không gửi được lệnh: cổng Serial không sẵn sàng")

    def wait(self, pattern, timeout, since=None):
        """Chờ dòng khớp regex kể từ chỉ số since. Trả về (match, thời điểm host) hoặc (None, None)."""
        rx = re.compile(pattern)
        i = self.mark() if since is None else since
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            with self.lock:
                new = self.lines[i:]
                i = len(self.lines)
            for t, line in new:
                m = rx.search(line)
                if m:
                    return m, t
            time.sleep(0.02)
        return None, None

    def status(self):
        i = self.mark()
        self.send("status")
        m, _ = self.wait(r"state=(\w+) cause=(\w+).*?T=([-\d.na]+).*?L=(-?\d+) motion=(\d) vacant=(-?\d+)", 3, i)
        m2, _ = self.wait(r"faults=(\S+) node2 rx=(\d+) lost=(\d+)(?: foreign=(\d+) room=(\d+))?", 2, i)
        m3, _ = self.wait(r"link: espnow=(on|off) ble=(on|off) \(connected=(\d) rx=(\d+) lost=(\d+)\)", 1, i)
        if not m:
            return None
        st = {"state": m.group(1), "cause": m.group(2), "temp": m.group(3), "light": int(m.group(4)),
              "motion": int(m.group(5)), "vacant": int(m.group(6))}
        if m2:
            st.update(faults=m2.group(1), rx=int(m2.group(2)), lost=int(m2.group(3)))
            if m2.group(4) is not None:
                st.update(foreign=int(m2.group(4)), room=int(m2.group(5)))
        if m3:   # T03: firmware có BLE
            st.update(espnow_on=m3.group(1) == "on", ble_on=m3.group(2) == "on", ble_conn=m3.group(3) == "1",
                      ble_rx=int(m3.group(4)), ble_lost=int(m3.group(5)))
        return st

    def to_normal(self, timeout=40):
        """Đưa phòng về NORMAL: tắt giả lập, xác nhận nếu đang cảnh báo."""
        self.send("sim off")
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            st = self.status()
            if st and st["state"] == "NORMAL":
                return True
            if st and st["state"] in ("FIRE", "PRE_ALARM"):
                self.send("ack")
            time.sleep(2)
        return False

    def close(self):
        self.send("sim off")
        self.alive = False


EV_TS = r"^\[\s*(\d+)\]\s+"   # event_log in "[millis] nội dung"


def tc1_latency(n, rep, repeat):
    rep.log("TC1: nhiệt vượt 50 °C (sim heat 35) -> FIRE -> ngắt điện")
    det, act, dev_gap = [], [], []
    for k in range(repeat):
        if not n.to_normal():
            rep.result("TC1", f"lần {k + 1}: không đưa được về NORMAL", "FAIL")
            continue
        time.sleep(2)
        i = n.mark()
        t_cmd = n.send("sim heat 35")
        m_fire, t_fire = n.wait(EV_TS + r"Trạng thái phòng: FIRE \((\w+)\)", 6, i)
        m_act, _ = n.wait(EV_TS + r"Đã ngắt ổ cắm.*?(\d+) ms", 3, i)
        if not m_fire:
            rep.result("TC1", f"lần {k + 1}: không thấy FIRE trong 6 s", "FAIL")
            continue
        det.append((t_fire - t_cmd) * 1000)
        if m_act:
            act.append(int(m_act.group(2)))
            dev_gap.append(int(m_act.group(1)) - int(m_fire.group(1)))
        rep.check("TC1", f"lần {k + 1}: nguyên nhân heat_absolute", m_fire.group(2) == "heat_absolute", m_fire.group(2))
        n.send("sim off")
        time.sleep(1)
        i = n.mark()
        n.send("ack")
        m, _ = n.wait(r"Trạng thái phòng: NORMAL \(local_ack\)", 3, i)
        rep.check("TC1", f"lần {k + 1}: ack tại chỗ -> NORMAL", m is not None)
    rep.stats("TC1", "từ lệnh sim heat tới FIRE (gồm chu kỳ đọc DHT20 1,1 s)", det, "ms", limit=2000)
    rep.stats("TC1", "từ FIRE tới khi đã ngắt ổ cắm, tắt quạt (firmware tự đo)", act, "ms", limit=100)
    rep.stats("TC1", "chênh millis() giữa dòng FIRE và dòng 'Đã ngắt'", dev_gap, "ms", limit=100)


def tc1b_confirm(n, rep):
    rep.log("TC1b: ánh sáng tăng đột ngột (PRE_ALARM) rồi nhiệt tăng nhanh -> FIRE fire_confirmed")
    if not n.to_normal():
        return rep.result("TC1b", "không đưa được về NORMAL", "FAIL")
    time.sleep(3)
    i = n.mark()
    n.send("sim light 1500")
    m, _ = n.wait(r"Trạng thái phòng: PRE_ALARM", 3, i)
    rep.check("TC1b", "ánh sáng đơn lẻ -> PRE_ALARM (không báo cháy)", m is not None)
    i = n.mark()
    t0 = n.send("sim heat 5")
    m, t = n.wait(r"Trạng thái phòng: FIRE \((\w+)\)", 6, i)
    rep.check("TC1b", "thêm nhiệt tăng 5 °C -> FIRE", m is not None and m.group(1) == "fire_confirmed",
              m.group(1) if m else "không có", note=f"{(t - t0) * 1000:.0f} ms" if m else "")
    n.to_normal()


def tc3_soft_wdt(n, rep):
    limits = {"climate": 4000, "light": 1000, "ui": 3000}
    for task, lim in limits.items():
        rep.log(f"TC3: treo luồng {task} -> watchdog mềm phát hiện, khởi động lại luồng")
        time.sleep(3)
        i = n.mark()
        t0 = n.send(f"hang {task}")
        m, t = n.wait(rf"WATCHDOG: luồng {task} không phản hồi (\d+) ms", lim / 1000 + 5, i)
        if not m:
            rep.result("TC3", f"{task}: không phát hiện treo", "FAIL")
            continue
        rep.check("TC3", f"{task}: thời gian treo trước khi bị phát hiện (ngưỡng {lim} ms)",
                  int(m.group(1)) <= lim + 400, m.group(1), "ms")
        m2, _ = n.wait(rf"khởi động lại {task} \((\d)/", 2, i)
        rep.check("TC3", f"{task}: được khởi động lại", m2 is not None, m2.group(1) + "/3" if m2 else "")
        m3, t3 = n.wait(rf"WATCHDOG: {task} đã phục hồi", 8, i)
        rep.check("TC3", f"{task}: phục hồi", m3 is not None, f"{(t3 - t0):.1f}" if m3 else "", "s")
        st = n.status()
        rep.check("TC3", f"{task}: không reset chip, vẫn giữ trạng thái", st is not None and st["state"] != "WARMUP",
                  st["state"] if st else "?")


def tc4_core_wdt(n, rep):
    rep.log("TC4: đang FIRE thì treo luồng lõi -> TWDT reset chip -> khôi phục FIRE từ RTC RAM")
    for task in ("fire", "act", "fault"):
        n.to_normal()
        time.sleep(2)
        i = n.mark()
        n.send("sim heat 35")
        m, _ = n.wait(r"Trạng thái phòng: FIRE", 6, i)
        if not m:
            rep.result("TC4", f"{task}: không vào được FIRE", "FAIL")
            continue
        i = n.mark()
        t0 = n.send(f"hang {task}")
        mb, tb = n.wait(r"== smartroom-node1 .*boot #(\d+), reset reason (\d+)", 30, i)
        rep.check("TC4", f"{task}: TWDT khởi động lại chip", mb is not None,
                  f"{tb - t0:.1f}" if mb else "", "s", note=f"reset reason {mb.group(2)}" if mb else "")
        mr, tr = n.wait(r"Khôi phục BÁO CHÁY", 10, i)
        rep.check("TC4", f"{task}: khôi phục FIRE ngay sau khởi động", mr is not None,
                  f"{tr - t0:.1f}" if mr else "", "s")
        time.sleep(6)   # qua thời gian warm-up; sim đã về 0 sau reset
        st = n.status()
        rep.check("TC4", f"{task}: FIRE vẫn chốt dù nhiệt đã bình thường", st is not None and st["state"] == "FIRE",
                  st["state"] if st else "?")
        n.send("ack")
        time.sleep(1)
    n.to_normal()


def tc_isolate(n, rep):
    rep.log("TC3c: DHT20 treo 4 lần liên tiếp -> bị cô lập, hệ thống chuyển chế độ suy giảm")
    i = n.mark()
    for _ in range(4):
        n.send("hang climate")
        n.wait(r"WATCHDOG: khởi động lại climate|climate vượt", 8)
        time.sleep(3)
    m, _ = n.wait(r"climate vượt \d+ lần khởi động lại", 10, i)   # đuôi ", cô lập" bị cắt ở 59 byte (V13)
    rep.check("TC3c", "DHT20 bị cô lập sau 3 lần khởi động lại", m is not None)
    st = n.status()
    rep.check("TC3c", "fault có DHT20", st is not None and "DHT20" in st.get("faults", ""), st.get("faults") if st else "?")
    n.send("reboot")
    n.wait(r"== smartroom-node1", 30)
    time.sleep(6)


def tc5_espnow(n, rep, secs=60):
    rep.log(f"TC5: chất lượng ESP-NOW Node 2 -> Node 1 trong {secs} s")
    a = n.status()
    if not a or "rx" not in a or a["rx"] == 0:
        return rep.result("TC5", "chưa nhận gói nào từ Node 2", "SKIP", note="bật Node 2 rồi chạy lại")
    time.sleep(secs)
    b = n.status()
    rx, lost = b["rx"] - a["rx"], b["lost"] - a["lost"]
    rep.check("TC5", "số gói nhận mỗi giây (Node 2 gửi 1 gói/s)", 0.8 <= rx / secs <= 1.5, f"{rx / secs:.2f}", "gói/s")
    loss = 100.0 * lost / max(1, rx + lost)
    rep.check("TC5", "tỉ lệ mất gói", loss <= 5, f"{loss:.1f}", "%")
    if "ble_rx" in a and "ble_rx" in b:
        brx, blost = b["ble_rx"] - a["ble_rx"], b["ble_lost"] - a["ble_lost"]
        rep.check("T03", "BLE: số gói nhận mỗi giây (cùng gói PRESENCE, 1 gói/s)", 0.8 <= brx / secs <= 1.5,
                  f"{brx / secs:.2f}", "gói/s", note="0 nghĩa là Node 1 chưa kết nối BLE tới Node 2")
        rep.check("T03", "BLE: tỉ lệ mất gói", 100.0 * blost / max(1, brx + blost) <= 5,
                  f"{100.0 * blost / max(1, brx + blost):.1f}", "%")
    if "foreign" in b:
        rep.result("V02", f"gói ESP-NOW của phòng khác bị bỏ qua (phòng này: {b['room']})", "INFO",
                   b["foreign"] - a.get("foreign", 0), "gói", note="> 0 nghĩa là có Node 2 phòng khác ở gần, đã lọc đúng")


def tc_ble_failover(n, rep, node2_port, settle=12):
    """T03: tắt riêng từng đường trên Node 2 (lệnh Serial 'link ...'), Node 1 vẫn biết có người / phòng trống."""
    import serial
    rep.log(f"T03: chuyển đường ESP-NOW <-> BLE, Node 2 ở {node2_port}")
    n2 = serial.Serial(node2_port, 115200, timeout=0.2)

    def node2(cmd):
        n2.write((cmd + "\n").encode())
        rep.log(f"Node 2 <- {cmd}")

    try:
        st = n.status()
        if not st or "ble_on" not in st:
            return rep.result("T03", "firmware Node 1 chưa có BLE (không thấy dòng 'link:' trong status)", "SKIP")
        for off, keep in (("espnow", "ble"), ("ble", "espnow")):
            node2(f"link {off} off")
            time.sleep(settle)
            st = n.status() or {}
            rep.check("T03", f"tắt {off} ở Node 2 -> Node 1: {off}=off, {keep}=on",
                      st.get(f"{off}_on") is False and st.get(f"{keep}_on") is True,
                      f"espnow={st.get('espnow_on')} ble={st.get('ble_on')}")
            rep.check("T03", f"chỉ còn {keep}: Node 2 vẫn online, vẫn tính phòng trống (vacant ≥ 0)",
                      st.get("vacant", -1) >= 0, st.get("vacant"), "s")
            t0 = time.monotonic()
            node2(f"link {off} on")
            back = None
            while time.monotonic() - t0 < 30:
                st = n.status() or {}
                if st.get("espnow_on") and st.get("ble_on"):
                    back = time.monotonic() - t0
                    break
                time.sleep(1)
            rep.check("T03", f"bật lại {off}: cả hai đường hoạt động lại", back is not None,
                      f"{back:.1f}" if back is not None else "", "s")
    finally:
        n2.close()


def tc_pir(n, rep):
    input("PIR: đứng yên ngoài tầm PIR, nhấn Enter, rồi đi qua trước PIR trong 10 s... ")
    i = n.mark()
    t0 = time.monotonic()
    while time.monotonic() - t0 < 10:
        st = n.status()
        if st and st["motion"] == 1:
            return rep.result("TC5b", "PIR thấy chuyển động, Node 1 nhận qua ESP-NOW", "PASS", f"{time.monotonic() - t0:.1f}", "s")
        time.sleep(0.5)
    rep.result("TC5b", "không thấy motion=1 trong 10 s", "FAIL")


def v01_lamp(n, rep):
    rep.log("V01: ánh sáng tăng rồi giữ nguyên (như bật đèn) trong 150 s, nhiệt không đổi")
    if not n.to_normal():
        return rep.result("V01", "không đưa được về NORMAL", "FAIL")
    time.sleep(5)
    n.send("sim light 1200")
    back = None
    t0 = time.monotonic()
    while time.monotonic() - t0 < 150:
        time.sleep(10)
        st = n.status()
        if st and st["state"] == "NORMAL":
            back = time.monotonic() - t0
            break
    rep.check("V01", "phòng tự về NORMAL khi đèn vẫn bật (ánh sáng ổn định 60 s -> nền mới)",
              back is not None and back <= 120, f"{back:.0f}" if back else "> 150", "s")
    n.to_normal()


def tc_test_build(n, rep):
    """V08: lệnh sim/hang chỉ có trong bản thử nghiệm (env yolo_uno_test). Kiểm trước khi chạy các TC."""
    i = n.mark()
    n.send("sim off")
    m, _ = n.wait(r"tắt giả lập|chỉ có trong env yolo_uno_test", 3, i)
    if not m or "yolo_uno_test" in m.group(0):
        rep.result("TC0", "Node 1 đang chạy bản chính (không có lệnh sim/hang)", "FAIL",
                   note="nạp bản thử nghiệm: pio run -d node1_room_controller -e yolo_uno_test -t upload")
        return False
    i = n.mark()
    n.send("sim heat -40")
    m, _ = n.wait(r"chỉ nhận 0\.\.60|giả lập nhiệt", 3, i)
    rep.check("V08", "sim heat -40 bị từ chối (giả lập không được che cháy thật)",
              m is not None and "chỉ nhận" in m.group(0), m.group(0) if m else "không phản hồi")
    n.send("sim off")
    return True


def v09_dark(n, rep):
    input("V09: che kín cảm biến ánh sáng (hoặc tắt hết đèn phòng), nhấn Enter; giữ 15 s... ")
    i = n.mark()
    st = n.status()
    raw = st["light"] if st else -1
    m, _ = n.wait(r"LỖI cảm biến LIGHT", 15, i)
    rep.check("V09", "phòng tối không bị coi là cảm biến ánh sáng lỗi", m is None, raw, "ADC", known="V09")
    input("Bỏ che cảm biến, nhấn Enter... ")
    n.to_normal()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True)
    ap.add_argument("--repeat", type=int, default=5)
    ap.add_argument("--reboot", action="store_true")
    ap.add_argument("--destructive", action="store_true")
    ap.add_argument("--interactive", action="store_true")
    ap.add_argument("--skip-long", action="store_true")
    ap.add_argument("--node2-port", help="cổng Serial của Node 2 (Yolo:Bit) để thử chuyển đường ESP-NOW <-> BLE (T03)")
    a = ap.parse_args()

    rep = Report("serial")
    n = Node1(a.port, rep)
    try:
        st = n.status()
        if not st:
            rep.result("TC0", "Node 1 không trả lời lệnh status", "FAIL", note="sai cổng hoặc chưa nạp firmware")
            return rep.close()
        rep.result("TC0", "Node 1 trả lời", "INFO", st["state"], note=f"T={st['temp']} L={st['light']}")
        if not tc_test_build(n, rep):
            return rep.close()
        tc1_latency(n, rep, a.repeat)
        tc1b_confirm(n, rep)
        tc3_soft_wdt(n, rep)
        tc5_espnow(n, rep)
        if a.node2_port:
            tc_ble_failover(n, rep, a.node2_port)
        if a.interactive:
            tc_pir(n, rep)
            v09_dark(n, rep)
        if not a.skip_long:
            v01_lamp(n, rep)
        if a.reboot:
            tc4_core_wdt(n, rep)
        if a.destructive:
            tc_isolate(n, rep)
    finally:
        try:
            n.close()
        except Exception:
            pass
    return rep.close()


if __name__ == "__main__":
    sys.exit(main())
