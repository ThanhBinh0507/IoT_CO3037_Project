"""
Tiện ích chung cho test trên kit (HIL). Chỉ dùng thư viện chuẩn của Python,
riêng serial_tc.py cần thêm pyserial (pip install pyserial).

Mỗi lần chạy tạo thư mục test/hil/results/<tên>-<thời điểm>/ gồm:
  log.txt      toàn bộ log (Serial / HTTP / RPC) có dấu thời gian -> phụ lục, minh chứng
  results.csv  mỗi kiểm tra một dòng: mã, mô tả, kết quả, số đo -> bảng Chương 4
"""
import csv
import datetime
import pathlib
import statistics
import time

RESULTS_DIR = pathlib.Path(__file__).resolve().parent / "results"


class Report:
    def __init__(self, name):
        stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
        self.dir = RESULTS_DIR / f"{name}-{stamp}"
        self.dir.mkdir(parents=True, exist_ok=True)
        self.log_f = open(self.dir / "log.txt", "w", encoding="utf-8")
        self.rows = []
        self.counts = {"PASS": 0, "FAIL": 0, "KNOWN": 0, "SKIP": 0, "INFO": 0}
        self.t0 = time.monotonic()
        self.log(f"== {name} bắt đầu {datetime.datetime.now().isoformat(timespec='seconds')} ==")

    def log(self, msg):
        line = f"[{time.monotonic() - self.t0:9.3f}] {msg}"
        print(line)
        self.log_f.write(line + "\n")
        self.log_f.flush()

    def result(self, tc, desc, status, value="", unit="", note=""):
        """status: PASS | FAIL | KNOWN | SKIP | INFO"""
        self.counts[status] = self.counts.get(status, 0) + 1
        self.rows.append({"tc": tc, "mô tả": desc, "kết quả": status, "giá trị": value, "đơn vị": unit, "ghi chú": note})
        self.log(f"--> [{status}] {tc} {desc}" + (f" = {value} {unit}" if value != "" else "") + (f" ({note})" if note else ""))

    def check(self, tc, desc, cond, value="", unit="", note="", known=None):
        self.result(tc, desc, "PASS" if cond else ("KNOWN" if known else "FAIL"), value, unit,
                    note if cond or not known else f"{known}: {note}".strip(": "))
        return cond

    def stats(self, tc, desc, values, unit, limit=None):
        """Ghi min / trung bình / max / p95; limit: ngưỡng max chấp nhận."""
        if not values:
            return self.result(tc, desc, "FAIL", note="không có mẫu nào")
        v = sorted(values)
        p95 = v[min(len(v) - 1, int(round(0.95 * (len(v) - 1))))]
        txt = f"n={len(v)} min={v[0]:.1f} tb={statistics.mean(v):.1f} p95={p95:.1f} max={v[-1]:.1f}"
        if limit is None:
            self.result(tc, desc, "INFO", txt, unit)
        else:
            self.check(tc, desc + f" (max ≤ {limit} {unit})", v[-1] <= limit, txt, unit)

    def close(self):
        with open(self.dir / "results.csv", "w", newline="", encoding="utf-8-sig") as f:
            w = csv.DictWriter(f, fieldnames=["tc", "mô tả", "kết quả", "giá trị", "đơn vị", "ghi chú"])
            w.writeheader()
            w.writerows(self.rows)
        c = self.counts
        self.log(f"RESULT pass={c['PASS']} fail={c['FAIL']} known={c['KNOWN']} skip={c['SKIP']} -> {self.dir}")
        self.log_f.close()
        return 1 if c["FAIL"] else 0
