#include "watchdog.h"
#include "web.h"
#include "comm.h"
#include <ESPAsyncWebServer.h>
#include "secrets.h"

/* V07 (và phần web của V06): dùng ESPAsyncWebServer thay cho WebServer đồng bộ.
 * Trước đây server.handleClient() chạy trong vòng lặp comm_task: một kết nối gửi header thật
 * chậm, hoặc mqtt.connect() bị chặn khi mất Internet, làm cả web lẫn nhịp ESP-NOW khựng.
 * Server bất đồng bộ xử lý từng kết nối theo sự kiện trong luồng AsyncTCP riêng: một kết nối
 * chậm không chặn kết nối khác, và web không còn phụ thuộc vòng lặp MQTT. */

#ifndef WEB_PASS
#error "Thêm WEB_USER và WEB_PASS vào common/secrets.h (xem secrets.h.example)"
#endif

/* V16: chặn ngay lúc biên dịch mật khẩu rỗng, quá ngắn, hoặc còn là mật khẩu mẫu cũ */
static constexpr bool cstr_eq(const char *a, const char *b)
{
  return *a == *b && (*a == 0 || cstr_eq(a + 1, b + 1));
}
static_assert(sizeof(WEB_PASS) - 1 >= 10, "Đặt WEB_PASS trong common/secrets.h, ít nhất 10 ký tự");
static_assert(!cstr_eq(WEB_PASS, "doi-mat-khau-nay"), "WEB_PASS vẫn là mật khẩu mẫu, hãy đổi");
static_assert(!cstr_eq(WEB_PASS, "admin123456"), "WEB_PASS quá dễ đoán");

static AsyncWebServer server(80);

static const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="vi"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Phòng KTX</title>
<style>
:root{--wall:#E9EEEA;--ink:#1D2B2A;--soft:#5B6B68;--line:#C9D3CF;--door:#2E6B5E;--warn:#B7791F;--fire:#C0392B;--surface:#F6F8F7;--on-door:#FFFFFF}
@media (prefers-color-scheme:dark){:root{--wall:#151C1B;--ink:#E4ECE9;--soft:#93A39F;--line:#2C3836;--door:#5FB3A0;--warn:#E0A63A;--fire:#E5584A;--surface:#1C2524;--on-door:#10201C}}
*{box-sizing:border-box}
body{margin:0;background:var(--wall);color:var(--ink);font:16px/1.5 system-ui,"Segoe UI",Roboto,sans-serif}
main{max-width:720px;margin:0 auto;padding:0 16px 32px}
#band{padding:28px 16px 24px;background:var(--door);color:var(--on-door);transition:background .3s}
#band.pre{background:var(--warn)}#band.fire{background:var(--fire)}
#band h1{max-width:720px;margin:0 auto;font-size:clamp(28px,7vw,44px);line-height:1.1;font-weight:700}
#band p{max-width:720px;margin:8px auto 0;opacity:.9}
.read{display:flex;flex-wrap:wrap;gap:8px 32px;padding:20px 0;border-bottom:1px solid var(--line)}
.read b{display:block;font-size:28px;font-weight:600;font-variant-numeric:tabular-nums}
.read span{color:var(--soft);font-size:14px}
h2{font-size:18px;margin:24px 0 8px}
.dev{display:flex;align-items:center;justify-content:space-between;padding:10px 0;border-bottom:1px solid var(--line)}
.dev small{display:block;color:var(--soft)}
button{font:inherit;min-width:88px;padding:8px 14px;border:2px solid var(--door);border-radius:8px;background:transparent;color:var(--ink);cursor:pointer}
button.on{background:var(--door);color:var(--on-door)}
button:disabled{opacity:.45;cursor:not-allowed}
button:focus-visible{outline:3px solid var(--warn);outline-offset:2px}
#msg{min-height:1.5em;color:var(--fire);margin:8px 0 0}
ol{list-style:none;margin:0;padding:0;font-size:14px}
ol li{padding:6px 0;border-bottom:1px solid var(--line)}
ol time{color:var(--soft);margin-right:8px;font-variant-numeric:tabular-nums}
@media (prefers-reduced-motion:reduce){#band{transition:none}}
</style></head><body>
<header id="band"><h1 id="title">Đang kết nối…</h1><p id="sub"></p></header>
<main>
<section class="read" aria-live="polite">
<div><b id="t">–</b><span>Nhiệt độ</span></div>
<div><b id="h">–</b><span>Độ ẩm</span></div>
<div><b id="l">–</b><span>Ánh sáng</span></div>
<div><b id="p">–</b><span>Người trong phòng</span></div>
</section>
<h2>Thiết bị</h2>
<div id="devs"></div>
<p id="msg" role="status"></p>
<h2>Sự kiện gần đây</h2>
<ol id="ev"></ol>
</main>
<script>
const DEV=[["outlet","Ổ cắm","Nguồn cho bàn học, sạc"],["fan","Quạt",""],["lamp","Đèn",""],["curtain","Cửa sổ","Servo kéo rèm/cửa sổ"]];
const $=id=>document.getElementById(id);
$("devs").innerHTML=DEV.map(([k,n,d])=>`<div class="dev"><div>${n}<small>${d}</small></div><button id="b_${k}" data-k="${k}">–</button></div>`).join("");
let st={};
function fmtAge(s){return s<60?s+" giây trước":Math.floor(s/60)+" phút trước"}
function render(s){
 st=s;const f=s.state=="FIRE",pre=s.state=="PRE_ALARM";
 $("band").className=f?"fire":pre?"pre":"";
 $("title").textContent=f?"Phát hiện cháy. Ra khỏi phòng ngay.":pre?"Có dấu hiệu bất thường":s.state=="WARMUP"?"Đang khởi động":"Phòng bình thường";
 $("sub").textContent=f?"Đã ngắt ổ cắm và tắt quạt. Cửa sổ đang "+(s.curtain>50?"mở":"đóng")+". Chỉ xác nhận được bằng remote hoặc nút trên mạch.":
  (s.sim?"ĐANG GIẢ LẬP số đo (lệnh thử nghiệm). ":"")+(s.faults?"Cảm biến lỗi: "+s.fault_names+". ":"")+(s.node2_online?"":"Chưa nhận được dữ liệu cảm biến cửa.");
 $("t").textContent=s.temperature!=null?s.temperature.toFixed(1)+" °C":"lỗi";
 $("h").textContent=s.humidity!=null?Math.round(s.humidity)+" %":"–";
 $("l").textContent=s.light;
 $("p").textContent=!s.node2_online?"không rõ":s.motion?"có người":"trống "+Math.floor(s.vacant_s/60)+" phút";
 $("p").title="Cảm biến cửa: ESP-NOW "+(s.espnow_online?"có":"mất")+", BLE "+(s.ble_online?"có":"mất");
 for(const [k] of DEV){const b=$("b_"+k),v=s[k];
  b.textContent=k=="curtain"?(v>50?"Đóng lại":"Mở ra"):(v?"Tắt":"Bật");
  b.className=(k=="curtain"?v>50:v)?"on":"";b.disabled=f;}
 $("ev").innerHTML=(s.events||[]).map(e=>`<li><time>${fmtAge(e.age)}</time>${e.text.replace(/</g,"&lt;")}</li>`).join("");
}
async function poll(){try{render(await (await fetch("/api/state")).json())}catch(e){$("title").textContent="Mất kết nối tới thiết bị"}}
$("devs").onclick=async e=>{const k=e.target.dataset.k;if(!k)return;
 const v=k=="curtain"?(st[k]>50?0:100):(st[k]?0:1);
 const r=await (await fetch("/api/set",{method:"POST",headers:{"Content-Type":"application/x-www-form-urlencoded","X-Room-Req":"1"},body:`dev=${k}&v=${v}`})).json();
 $("msg").textContent=r.ok?"":r.error=="fire_alarm_lock"?"Đang báo cháy, thiết bị bị khóa.":"Không đổi được: "+r.error;poll()};
poll();setInterval(poll,1000);
</script></body></html>)HTML";

static void send_json(AsyncWebServerRequest *r, JsonDocument &d, int code = 200)
{
  String out;
  serializeJson(d, out);
  r->send(code, "application/json", out);
}

/* Mọi trang và API cần đăng nhập (KTX dùng chung Wi-Fi) */
static bool auth_ok(AsyncWebServerRequest *r)
{
  if (r->authenticate(WEB_USER, WEB_PASS)) return true;
  r->requestAuthentication(AUTH_BASIC, "Phong KTX");
  return false;
}

static void page_root(AsyncWebServerRequest *r)
{
  if (!auth_ok(r)) return;
  r->send(200, "text/html; charset=utf-8", PAGE);
}

static void api_state(AsyncWebServerRequest *r)
{
  if (!auth_ok(r)) return;
  JsonDocument d;
  build_state_json(d);
  EventRec ev[12];
  size_t n = events_copy(ev, 12);
  uint32_t now = millis();
  JsonArray a = d["events"].to<JsonArray>();
  for (size_t i = 0; i < n; i++) {
    JsonObject o = a.add<JsonObject>();
    o["age"] = (now - ev[i].ms) / 1000;
    o["text"] = ev[i].text;
  }
  send_json(r, d);
}

/* Đổi trạng thái chỉ qua POST và phải có header X-Room-Req: trình duyệt không gửi
 * header tùy biến cross-site nếu không qua preflight CORS (server không trả lời
 * preflight), nên trang lạ không lợi dụng được phiên đăng nhập đã lưu (CSRF). */
static void api_set(AsyncWebServerRequest *r)
{
  if (!auth_ok(r)) return;
  if (r->header("X-Room-Req") != "1") {
    r->send(403, "application/json", "{\"ok\":false,\"error\":\"missing_header\"}");
    return;
  }
  const AsyncWebParameter *dev = r->getParam("dev", true);
  const AsyncWebParameter *val = r->getParam("v", true);
  JsonDocument d;
  String err;
  bool ok = outputs_request(dev ? dev->value().c_str() : "", val ? val->value().toInt() : 0, "web", &err);
  d["ok"] = ok;
  if (!ok) d["error"] = err;
  send_json(r, d);
}

void web_init()
{
  server.on("/", HTTP_GET, page_root);
  server.on("/api/state", HTTP_GET, api_state);
  server.on("/api/set", HTTP_POST, api_set);   /* GET /api/set -> 404 */
  server.onNotFound([](AsyncWebServerRequest *r) { r->send(404, "text/plain", "not found"); });
  server.begin();
}
