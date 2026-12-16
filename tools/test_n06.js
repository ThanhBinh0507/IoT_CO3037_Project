// Test các hàm phát hiện sự cố của n06-dashboard/index.html (không cần trình duyệt):
//   node tools/test_n06.js
const fs = require("fs");
const html = fs.readFileSync(__dirname + "/../n06-dashboard/index.html", "utf8");
const pure = html.split("// <pure>")[1].split("// </pure>")[0];
const {classify, detect, series} = new Function(pure + "; return {classify, detect, series};")();

let fails = 0;
const check = (cond, msg) => { if (!cond) { console.log("  FAIL:", msg); fails++; } };
const T0 = 1_800_000_000_000;
const pt = (m, v) => ({ts: T0 + m * 60000, value: String(v)});
const dev = {id: "d1", name: "A101"};
const opts = {vacantLimitS: 1800, now: T0 + 60 * 60000, offlineS: 120};

console.log("classify");
check(classify("Trạng thái phòng: FIRE (heat_absolute) T=58.4 L=1820") === "fire", "fire");
check(classify("Từ chối outlet=1 từ web: đang báo cháy") === "rejected", "rejected trước fire");
check(classify("WATCHDOG: khởi động lại climate (1/3)") === "fault", "watchdog");
check(classify("OTA lỗi: checksum_mismatch, vẫn chạy 1.0.0") === "ota", "ota");
check(classify("RuleChain: tắt toàn bộ thiết bị") === "auto", "rulechain");
check(classify("web: fan = 1") === "control", "control");

console.log("series sắp xếp và ép kiểu");
const s = series({x: [pt(2, "true"), pt(1, "3.5")]}, "x");
check(s[0].v === 3.5 && s[1].v === true, "cũ trước, ép kiểu");

console.log("detect");
const raw = {
  state: [pt(10, "NORMAL"), pt(11, "FIRE"), pt(12, "FIRE"), pt(13, "NORMAL"), pt(14, "PRE_ALARM")],
  temperature: [pt(10, 29), pt(10.3, 33), pt(20, 36), pt(21, 36.5), pt(22, 30)],
  faults: [pt(5, 0), pt(6, 1), pt(7, 1), pt(8, 0)],
  fault_names: [pt(6, "DHT20")],
  node2_online: [pt(1, "true"), pt(2, "false"), pt(3, "false")],
  vacant_s: [pt(30, 1000), pt(31, 1900), pt(32, 1960), pt(40, 0)],
  outlet: [pt(0, "true")],
  fan: [pt(0, "false")], lamp: [pt(0, "false")],
  fw_state: [pt(50, "DOWNLOADING"), pt(51, "FAILED")],
  fw_error: [pt(51, "checksum_mismatch")],
  event: [pt(59, "Từ chối outlet=1 từ CoreIOT: đang báo cháy")],
};
const inc = detect(dev, raw, opts);
const types = inc.map(i => i.type);
const count = t => types.filter(x => x === t).length;
check(count("fire") === 1, "một sự cố cháy cho một lần vào FIRE");
check(count("pre_alarm") === 1, "pre_alarm");
check(count("temp_jump") === 1, "nhiệt nhảy 4 °C trong 18 s");
check(count("temp_high") === 1, "nhiệt cao ghi một lần cho một đợt");
check(count("fault") === 1 && inc.find(i => i.type === "fault").text.includes("DHT20"), "lỗi cảm biến có tên");
check(count("node2_lost") === 1, "mất Node 2");
check(count("forgot") === 1, "quên tắt thiết bị một lần");
check(count("ota_failed") === 1 && inc.find(i => i.type === "ota_failed").text.includes("checksum"), "OTA lỗi");
check(count("rejected") === 1, "lệnh bị chặn");
check(count("offline") === 0, "dữ liệu mới -> không offline");
check(new Set(inc.map(i => i.id)).size === inc.length, "id duy nhất");
const again = detect(dev, raw, opts).map(i => i.id).join();
check(again === inc.map(i => i.id).join(), "chạy lại cho cùng id (khử trùng lặp khi lưu)");

console.log("offline");
const off = detect(dev, {temperature: [pt(0, 29)]}, {...opts, now: T0 + 10 * 60000});
check(off.some(i => i.type === "offline"), "10 phút không có dữ liệu");
const off2 = detect(dev, {temperature: [pt(0, 29)]}, {...opts, now: T0 + 25 * 60000});
check(off2.filter(i => i.type === "offline").map(i => i.id).join() === off.filter(i => i.type === "offline").map(i => i.id).join(),
      "cùng một lần mất kết nối -> cùng id khi làm mới trang");

console.log(fails ? `\n${fails} check(s) FAILED` : "\nAll tests passed");
process.exit(fails ? 1 : 0);
