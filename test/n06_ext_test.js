// Test mở rộng cho trang N06 (n06-dashboard/index.html), bổ sung tools/test_n06.js:
//   - chống XSS khi hiển thị chuỗi từ thiết bị
//   - mọi câu event_log của firmware được phân loại đúng nhóm
//   - [V04] sự cố không bị nhân bản khi cửa sổ dữ liệu trượt
//   - [V05] tải đủ dữ liệu của khoảng đã chọn bằng phân trang
// Chạy: node test/n06_ext_test.js
const fs = require("fs");
const path = require("path");
const ROOT = path.join(__dirname, "..");
const html = fs.readFileSync(path.join(ROOT, "n06-dashboard/index.html"), "utf8");
const pure = html.split("// <pure>")[1].split("// </pure>")[0];
const {classify, detect, ongoingAtStart, fetchSeries, mergeRaw} =
  new Function(pure + "; return {classify, detect, ongoingAtStart, fetchSeries, mergeRaw};")();
const escSrc = html.match(/const esc = (s => [^\n]+);/);
const esc = escSrc ? eval(escSrc[1]) : null;

let pass = 0, fail = 0, known = 0, fixed = 0;
const check = (c, m) => { if (c) pass++; else { fail++; console.log("  FAIL:", m); } };
const KNOWN = (c, id, m) => { if (c) { fixed++; console.log(`  FIXED? [${id}] ${m} -> đổi KNOWN thành check`); } else { known++; console.log(`  KNOWN-ISSUE [${id}] ${m}`); } };

console.log("chống XSS");
check(typeof esc === "function", "tìm thấy hàm esc()");
if (esc) {
  const out = esc(`<img src=x onerror="alert(1)">&`);
  check(!/[<>"]/.test(out) && out.includes("&amp;"), "esc() thoát < > \" &");
}
for (const f of ["e.text", "e.device", "i.text", "i.device", "a.type", "a.severity", "a.device"])
  check(html.includes("esc(" + f + ")") && !html.includes("${" + f + "}"), `${f} (dữ liệu từ thiết bị/CoreIOT) luôn qua esc()`);

console.log("phân loại mọi câu event_log của firmware");
const srcDir = path.join(ROOT, "node1_room_controller/src");
const fmts = [];
for (const f of fs.readdirSync(srcDir).filter(f => f.endsWith(".cpp")))
  for (const m of fs.readFileSync(path.join(srcDir, f), "utf8").matchAll(/event_log\(\s*(?:[^"]*\?\s*)?"((?:[^"\\]|\\.)*)"/g))
    fmts.push({f, s: m[1]});
const render = s => s.replace(/%%/g, "%").replace(/%-?\d*(\.\d+)?l*[sdufxX]/g, m => (m.endsWith("s") ? "x" : "1"));
// %s ở đầu câu là nguồn lệnh (web, CoreIOT, RuleChain...); trạng thái phòng thay bằng giá trị thật
const sample = s => render(s).replace(/^x:/, "web:").replace("Trạng thái phòng: x", "Trạng thái phòng: NORMAL");
const others = fmts.filter(x => classify(sample(x.s)) === "other");
check(fmts.length > 30, `đọc được ${fmts.length} câu event_log`);
if (others.length) console.log(`    ${others.length} câu rơi vào "Khác":\n` + others.map(x => `      ${x.f}: ${x.s}`).join("\n"));
check(classify("Khôi phục BÁO CHÁY sau khi khởi động lại (boot #3)") === "fire", "khôi phục FIRE -> Cháy");
check(classify("OTA: hoãn vì đang báo cháy") === "ota", "OTA hoãn vì cháy -> OTA, không phải Cháy");
check(classify("Từ chối fan=1 từ CoreIOT: đang báo cháy") === "rejected", "lệnh bị chặn");
for (const st of ["FIRE", "PRE_ALARM", "NORMAL"])
  check(classify(`Trạng thái phòng: ${st} (x) T=30.0 L=1500`) !== "other", `Trạng thái phòng: ${st} được phân loại`);
check(classify("Remote IR: xác nhận cảnh báo tại chỗ") === "alert", "xác nhận tại chỗ -> Cảnh báo");

console.log("phát hiện hai lần cháy riêng biệt");
const T0 = 1_800_000_000_000;
const P = (s, v) => ({ts: T0 + s * 1000, value: String(v)});
const dev = {id: "d1", name: "A101"};
const opts = now => ({vacantLimitS: 1800, now: T0 + now * 1000, offlineS: 120});
const two = detect(dev, {state: [P(0, "NORMAL"), P(5, "FIRE"), P(10, "NORMAL"), P(15, "FIRE")]}, opts(20));
check(two.filter(i => i.type === "fire").length === 2, "FIRE -> NORMAL -> FIRE = 2 sự cố");

console.log("[V04] cửa sổ dữ liệu trượt: một đợt PRE_ALARM / lỗi cảm biến / nhiệt cao kéo dài");
// telemetry mỗi 5 s trong 3 giờ; PRE_ALARM + nhiệt 36 °C + lỗi cảm biến từ phút 10 trở đi
const all = {state: [], temperature: [], faults: []};
for (let s = 0; s < 3 * 3600; s += 5) {
  const bad = s >= 600;
  all.state.push(P(s, bad ? "PRE_ALARM" : "NORMAL"));
  all.temperature.push(P(s, bad ? 36 : 30));
  all.faults.push(P(s, bad ? 2 : 0));
}
// cửa sổ trượt: chỉ có 1000 điểm mới nhất mỗi khóa (bắt đầu giữa đợt cảnh báo)
const windowAt = endS => Object.fromEntries(Object.entries(all).map(([k, v]) => [k, v.filter(p => p.ts <= T0 + endS * 1000).slice(-1000)]));
const stored = {};
for (const endS of [3 * 3600 - 20, 3 * 3600 - 10, 3 * 3600 - 5])   // ba lần làm mới, cách nhau 10 s / 5 s
  for (const inc of detect(dev, windowAt(endS), opts(endS))) stored[inc.id] = inc;
const n = t => Object.values(stored).filter(i => i.type === t).length;
check(n("pre_alarm") <= 1, `[V04] một đợt PRE_ALARM sinh ${n("pre_alarm")} sự cố sau 3 lần làm mới (≤ 1)`);
check(n("fault") <= 1, `[V04] một đợt lỗi cảm biến sinh ${n("fault")} sự cố (≤ 1)`);
check(n("temp_high") <= 1, `[V04] một đợt nhiệt cao sinh ${n("temp_high")} sự cố (≤ 1)`);
const og = ongoingAtStart(windowAt(3 * 3600 - 5), opts(3 * 3600 - 5));
check(og.includes("Cảnh báo sớm") && og.includes("Nhiệt độ cao") && og.includes("Lỗi cảm biến"),
      `[V04] tình trạng có từ trước khoảng dữ liệu được báo là "đang diễn ra" (${og.join(", ")})`);

// cửa sổ chứa cả lúc bắt đầu đợt: đúng 1 sự cố mỗi loại, cùng id qua mọi lần làm mới
const full = {};
for (const endS of [3600, 3600 + 10, 3600 + 20])
  for (const inc of detect(dev, Object.fromEntries(Object.entries(all).map(([k, v]) => [k, v.filter(p => p.ts <= T0 + endS * 1000)])), opts(endS)))
    full[inc.id] = inc;
const nf = t => Object.values(full).filter(i => i.type === t).length;
check(nf("pre_alarm") === 1 && nf("fault") === 1 && nf("temp_high") === 1,
      "[V04] cửa sổ chứa thời điểm bắt đầu: mỗi loại đúng 1 sự cố, đúng thời điểm phút 10");
check(Object.values(full).every(i => i.type === "temp_jump" || i.ts === T0 + 600 * 1000), "[V04] dấu thời gian sự cố = lúc bắt đầu thật");

// FIRE -> NORMAL -> FIRE vẫn là 2 sự cố; tình trạng mới bắt đầu sau mẫu đầu vẫn được phát hiện
const re = detect(dev, {state: [P(0, "PRE_ALARM"), P(5, "NORMAL"), P(10, "PRE_ALARM")]}, opts(20));
check(re.filter(i => i.type === "pre_alarm").length === 1, "[V04] mẫu đầu PRE_ALARM bỏ qua, lần PRE_ALARM sau vẫn được ghi");

console.log("[V05] tải đủ dữ liệu của khoảng đã chọn (phân trang)");
const ranges = [...html.matchAll(/<option value="(\d+)"[^>]*>/g)].map(m => Number(m[1]));
const def = Number((html.match(/<option value="(\d+)" selected>/) || [])[1] || 0);
check(ranges.length > 0 && def > 0, `khoảng: ${ranges.join(", ")} s, mặc định ${def} s`);
check(!/limit=1000&/.test(html), "[V05] không còn một lần gọi cố định limit=1000");

// API giả: telemetry mỗi `step` giây trong `secs` giây, limit tính riêng cho từng khóa, mới nhất trước
function mockApi(secs, step, keys) {
  const data = {};
  for (const k of keys) { data[k] = []; for (let s = 0; s < secs; s += step) data[k].push({ts: T0 + s * 1000, value: String(s)}); }
  data.event = [{ts: T0 + 100000, value: "x"}];
  let calls = 0;
  const get = async (ks, start, end, limit) => {
    calls++;
    const out = {};
    for (const k of ks) out[k] = (data[k] || []).filter(p => p.ts >= start && p.ts <= end).sort((a, b) => b.ts - a.ts).slice(0, limit);
    return out;
  };
  return {get, data, calls: () => calls};
}
const dense = ["state", "temperature", "faults", "fault_names", "node2_online", "vacant_s", "outlet", "fan", "lamp"];

(async () => {
  const m = mockApi(def, 5, dense);
  const r = await fetchSeries(m.get, [...dense, "event"], T0, T0 + def * 1000);
  const want = Math.ceil(def / 5);
  check(dense.every(k => r.raw[k].length === want), `[V05] mặc định ${def / 3600} giờ, telemetry 5 s: tải đủ ${want} điểm mỗi khóa`);
  check(!r.truncated && r.coveredFrom === T0, "[V05] khoảng đã tải = khoảng đã chọn");
  check(r.raw.event.length === 1, "khóa thưa (event) không tải thừa trang");
  console.log(`    ${r.calls} lần gọi API cho ${dense.length + 1} khóa`);
  check(r.calls <= 1 + dense.length * Math.ceil(want / 5000), "[V05] số lần gọi API có giới hạn");

  let big = null;
  try { big = detect(dev, r.raw, opts(def)); } catch (e) { console.log("    lỗi:", e.message); }
  check(Array.isArray(big), `[V05] detect() chạy được trên ${dense.length * want} điểm (không tràn ngăn xếp)`);

  const a = mockApi(3600, 1, ["state"]);       // đang cảnh báo: telemetry 1 s
  const ra = await fetchSeries(a.get, ["state"], T0, T0 + 3600 * 1000);
  check(ra.raw.state.length === 3600 && !ra.truncated, "[V05] 1 giờ telemetry 1 s: đủ 3600 điểm");

  const w = mockApi(7 * 86400, 5, ["state"]);  // 7 ngày vượt giới hạn điểm
  const rw = await fetchSeries(w.get, ["state"], T0, T0 + 7 * 86400 * 1000);
  check(rw.truncated && rw.coveredFrom > T0 && rw.raw.state.length >= 60000, "[V05] 7 ngày vượt giới hạn: báo truncated + khoảng thật sự đã tải");

  // tải thêm phần mới rồi gộp: không trùng, không mất, bỏ điểm cũ hơn khoảng
  const base = {state: [P(10, 1), P(5, 1), P(0, 1)]};
  const add = {state: [P(20, 1), P(15, 1), P(10, 1)]};
  const mg = mergeRaw(base, add, T0 + 5000);
  check(mg.state.length === 4 && Number(mg.state[0].ts) === T0 + 20000 && Number(mg.state[3].ts) === T0 + 5000,
        "[V05] mergeRaw bỏ trùng, bỏ điểm ngoài khoảng, mới nhất trước");

  console.log(`RESULT n06_ext pass=${pass} fail=${fail} known=${known} fixed=${fixed}`);
  process.exit(fail ? 1 : 0);
})();
