#!/usr/bin/env python3
"""
Nghiệm thu một đợt sửa (xem docs/README-sua-loi.md và test/TESTCASES.md).

  python3 test/batch_check.py 1        # nghiệm thu đợt 1
  python3 test/batch_check.py all      # trạng thái mọi đợt

Đạt khi: run_all.sh không có FAIL, và không mã V nào của đợt còn ở dạng KNOWN.
Mã V chỉ kiểm được trên kit (V06, V07, V09) đọc từ test/hil/results/*/results.csv mới nhất.
"""
import csv
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
BATCHES = {
    "1": {"name": "Sửa nhanh", "v": ["V03", "V08", "V12", "V13", "V14", "V16", "V17"], "optional": []},
    "2": {"name": "Logic phát hiện cháy", "v": ["V01", "V10"], "optional": []},
    "3": {"name": "ESP-NOW theo phòng", "v": ["V02"], "optional": ["V11"]},
    "4": {"name": "Trang N06", "v": ["V04", "V05"], "optional": []},
    "5": {"name": "Luồng mạng (đo trên kit)", "v": ["V06", "V07"], "optional": []},
}
HIL_ONLY = {"V06", "V07", "V09"}
KIT_STEPS = {
    "1": ["pio run -d node1_room_controller && pio run -d node2_door_sensor",
          "python test/hil/coreiot_rpc_tc.py ... (TC7: otaUrl bị tắt hoặc đòi sha256)",
          "python test/hil/serial_tc.py --port COMx --skip-long (TC1, TC3, TC5 không hồi quy)"],
    "2": ["pio run -d node1_room_controller",
          "python test/hil/serial_tc.py --port COMx --repeat 10 (TC1, TC1b, bước V01 phải PASS)"],
    "3": ["pio run cả hai node, nạp lại cả hai",
          "python test/hil/serial_tc.py --port COMx --skip-long (TC5: gói/s, mất gói)",
          "Bật Node 2 của phòng khác (hoặc đổi ROOM_ID) -> Node 1 không nhận gói lạ"],
    "4": ["Mở n06-dashboard với CoreIOT thật, để 30 phút khi phòng PRE_ALARM: chỉ 1 sự cố",
          "Chọn 24 giờ: trang ghi đúng khoảng dữ liệu đã tải"],
    "5": ["python test/hil/web_tc.py --host ... --password ... --no-internet --latency 100",
          "python test/hil/web_tc.py --host ... --password ... --dos"],
}


def run_all():
    p = subprocess.run(["bash", "test/run_all.sh"], cwd=ROOT, capture_output=True, text=True,
                       encoding="utf-8", errors="replace")
    out = p.stdout + p.stderr
    known = set(re.findall(r"KNOWN-ISSUE \[(V\d+)\]|\[KNOWN (V\d+)\]", out))
    known = {a or b for a, b in known}
    fixed = {a for a in re.findall(r"FIXED\? \[(V\d+)\]", out)}
    return p.returncode, known, fixed, out


def hil_known():
    """Mã V còn KNOWN / đã PASS trong kết quả HIL mới nhất của từng loại script."""
    res, latest = {}, {}
    for d in sorted((ROOT / "test/hil/results").glob("*-*")):
        latest[d.name.split("-")[0]] = d
    for d in latest.values():
        f = d / "results.csv"
        if not f.exists():
            continue
        for row in csv.DictReader(open(f, encoding="utf-8-sig")):
            if row["tc"] in HIL_ONLY:
                res[row["tc"]] = "KNOWN" if row["kết quả"] in ("KNOWN", "FAIL") else row["kết quả"]
    return res


def judge(bid, rc, known, fixed, hil):
    b = BATCHES[bid]
    ok = rc == 0
    print(f"\n== Đợt {bid}: {b['name']} ==")
    for v in b["v"] + b["optional"]:
        opt = " (tùy chọn)" if v in b["optional"] else ""
        if v in HIL_ONLY:
            st = hil.get(v)
            state = {"KNOWN": "CÒN LỖI (kit)", "PASS": "ĐÃ SỬA (kit)", None: "CHƯA ĐO trên kit"}.get(st, st)
            bad = st != "PASS"
        elif v in known:
            state, bad = "CÒN LỖI", True
        elif v in fixed:
            state, bad = "ĐÃ SỬA (đổi KNOWN -> CHECK)", False
        else:
            state, bad = "ĐÃ SỬA", False
        if bad and not opt:
            ok = False
        print(f"  {v}{opt}: {state}")
    print(f"  run_all.sh: {'không có FAIL' if rc == 0 else 'CÓ FAIL'}")
    print("  Kiểm trên kit sau khi đạt:")
    for s in KIT_STEPS[bid]:
        print("    - " + s)
    print(f"  => Đợt {bid}: {'ĐẠT (phần máy tính)' if ok else 'CHƯA ĐẠT'}")
    return ok


def main():
    arg = sys.argv[1] if len(sys.argv) > 1 else "all"
    ids = list(BATCHES) if arg == "all" else [arg]
    if any(i not in BATCHES for i in ids):
        sys.exit(f"Đợt không hợp lệ: {arg}. Dùng 1-5 hoặc all.")
    rc, known, fixed, out = run_all()
    if rc != 0:
        print(out[-3000:])
    hil = hil_known()
    results = [judge(i, rc, known, fixed, hil) for i in ids]
    sys.exit(0 if all(results) else 1)


if __name__ == "__main__":
    main()
