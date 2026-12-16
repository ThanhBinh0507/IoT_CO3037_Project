/*
 * Luồng mạng (core 0, ưu tiên thấp nhất): Wi-Fi, MQTT tới CoreIOT, ESP-NOW,
 * webserver, OTA. Chỉ ĐỌC trạng thái của lõi an toàn, nên mạng chậm hay mất
 * không làm chậm việc phát hiện cháy.
 *
 *   telemetry   v1/devices/me/telemetry          5 s; 1 s khi cảnh báo; ngay khi đổi trạng thái
 *   attributes  v1/devices/me/attributes         thuộc tính client lên; shared (OTA) xuống
 *   attr req    v1/devices/me/attributes/request/1
 *   rpc         v1/devices/me/rpc/request/+      setFan, getFan, ..., allOff, getState
 *                                                  (otaUrl chỉ khi build với ENABLE_OTA_URL_RPC)
 *
 * Node 2 gửi PIR qua hai đường song song: ESP-NOW (T06, ở đây) và BLE (T03, ble_link.cpp).
 * Cả hai đi vào presence_rx() trong app.cpp.
 */
#include "watchdog.h"
#include "comm.h"
#include "web.h"
#include "ble_link.h"
#include "room_link.h"
#include "secrets.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <ESPmDNS.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Update.h>
#include <mbedtls/sha256.h>
#include <mbedtls/md5.h>
#include <mbedtls/version.h>

/* mbedTLS 2.x (ESP-IDF 4, Arduino-ESP32 2.0.x) dùng hàm *_ret; mbedTLS 3.x đổi tên */
#if MBEDTLS_VERSION_MAJOR >= 3
#define sha256_starts(c)       mbedtls_sha256_starts(c, 0)
#define sha256_update(c, b, n) mbedtls_sha256_update(c, b, n)
#define sha256_finish(c, o)    mbedtls_sha256_finish(c, o)
#define md5_starts(c)          mbedtls_md5_starts(c)
#define md5_update(c, b, n)    mbedtls_md5_update(c, b, n)
#define md5_finish(c, o)       mbedtls_md5_finish(c, o)
#else
#define sha256_starts(c)       mbedtls_sha256_starts_ret(c, 0)
#define sha256_update(c, b, n) mbedtls_sha256_update_ret(c, b, n)
#define sha256_finish(c, o)    mbedtls_sha256_finish_ret(c, o)
#define md5_starts(c)          mbedtls_md5_starts_ret(c)
#define md5_update(c, b, n)    mbedtls_md5_update_ret(c, b, n)
#define md5_finish(c, o)       mbedtls_md5_finish_ret(c, o)
#endif
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_timer.h>

/* Gốc URL tải firmware từ CoreIOT (http hoặc https), xem secrets.h.example */
#ifndef COREIOT_FW_BASE
#define COREIOT_FW_BASE "http://" COREIOT_HOST
#endif

static WiFiClient   net;
static PubSubClient mqtt(net);
static bool         espnow_ok = false, mdns_ok = false;
static uint32_t     link_seq = 0, last_link = 0;
static uint8_t      last_link_state = 0xFF;

/* ---------------- OTA: một job đang chờ ---------------- */
enum ChecksumAlgo : uint8_t { CK_NONE, CK_SHA256, CK_MD5 };

struct OtaJob {
  String       url;       /* chứa access token: KHÔNG bao giờ in ra log */
  String       version;
  String       checksum;  /* hex */
  ChecksumAlgo algo = CK_NONE;
  uint32_t     size = 0;  /* 0 = không biết */
  const char  *source = "";
};

static OtaJob ota;
static bool   ota_requested = false, ota_busy_logged = false, ota_running = false;
static bool   attrs_rerequested = false;

/* ---------------- ESP-NOW ---------------- */
static_assert(ROOM_ID > 0 && ROOM_ID <= 65535, "ROOM_ID trong config.h phải trong 1..65535 (V02)");
static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

/* V02: presence_rx() lọc ROOM_ID và đếm gói của phòng khác; dùng chung với BLE (T03) */
static void on_link_data(const uint8_t *data, int len)
{
  presence_rx(data, len, LINK_SRC_ESPNOW, millis());
}

#if ESP_IDF_VERSION_MAJOR >= 5
static void espnow_rx(const esp_now_recv_info_t *, const uint8_t *data, int len) { on_link_data(data, len); }
#else
static void espnow_rx(const uint8_t *, const uint8_t *data, int len) { on_link_data(data, len); }
#endif

static void espnow_init()
{
  if (esp_now_init() != ESP_OK) { event_log("ESP-NOW init lỗi"); return; }
  esp_now_register_recv_cb(espnow_rx);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, BCAST, 6);
  peer.channel = 0;               /* kênh hiện tại = kênh của router */
  peer.encrypt = false;
  esp_now_add_peer(&peer);
  espnow_ok = true;
}

static void espnow_send_state(uint8_t state)
{
  if (!espnow_ok) return;
  room_link_msg_t m = {};
  m.magic = ROOM_LINK_MAGIC; m.version = ROOM_LINK_VERSION; m.type = LINK_ROOM_STATE;
  m.node_id = 1; m.room_state = state; m.seq = ++link_seq; m.uptime_ms = millis();
  m.room_id = ROOM_ID;
  esp_now_send(BCAST, (const uint8_t *)&m, sizeof m);
}

/* Nhịp ESP-NOW tới Node 2: mỗi 2 s và ngay khi đổi trạng thái.
 * V06: chạy bằng esp_timer (200 ms) chứ không nằm trong vòng lặp comm_task, nên mqtt.connect()
 * bị chặn khi mất Internet hay OTA đang tải không làm Node 2 lỡ trạng thái FIRE.
 * esp_now_send() không chặn, gọi được từ luồng esp_timer; đây là nơi DUY NHẤT gửi nhịp. */
static void espnow_tick(void *)
{
  uint32_t now = millis();
  RoomStatus s = status_get();
  if (s.state != last_link_state || now - last_link >= 2000) {
    last_link = now;
    last_link_state = s.state;
    espnow_send_state(s.state);
  }
}

static void espnow_timer_start()
{
  static esp_timer_handle_t t;
  if (t) return;
  esp_timer_create_args_t a = {};
  a.callback = espnow_tick;
  a.name = "espnow_tick";
  if (esp_timer_create(&a, &t) == ESP_OK) esp_timer_start_periodic(t, 200 * 1000);
  else event_log("ESP-NOW: không tạo được timer nhịp");
}

/* ---------------- Telemetry ---------------- */
static float round1(float v) { return roundf(v * 10) / 10; }

void build_state_json(JsonDocument &d)
{
  Readings r = readings_get();
  uint32_t now = millis();   /* V14: lấy thời gian sau khi đọc dữ liệu */
  RoomStatus s = status_get();
  Outputs o = outputs_get();
  uint8_t f = fault_mask();
  bool fire = s.state == FS_FIRE;
  char names[32];

  if (r.temp_ok) { d["temperature"] = round1(r.temp_c); d["humidity"] = round1(r.hum); }
  d["light"] = r.light;
  d["state"] = fire_state_name(s.state);
  d["cause"] = fire_cause_name(s.cause);
  d["fire"] = fire;
  d["indicators"] = s.ind;
  d["fan"] = fire ? false : o.fan;
  d["outlet"] = fire ? false : o.outlet;
  d["lamp"] = fire ? false : o.lamp;
  d["curtain"] = fire ? fire_window_pct(o.curtain) : o.curtain;
  d["faults"] = f;
  d["fault_names"] = fault_names(f, names, sizeof names);
  int32_t vac = vacant_seconds(r, now);
  d["node2_online"] = vac >= 0;
  if (vac >= 0) { d["motion"] = r.motion; d["vacant_s"] = vac; }
  d["node2_rx"] = r.node2_rx;          /* gói qua ESP-NOW (T06) */
  d["node2_lost"] = r.node2_lost;
  d["espnow_online"] = link_alive(r.espnow_seen, r.espnow_rx_ms, now);
  d["ble_online"] = link_alive(r.ble_seen, r.ble_rx_ms, now);   /* T03 */
  d["ble_rx"] = r.ble_rx;
  d["uptime_s"] = now / 1000;
  /* V08: đang giả lập thì gắn cờ, để dashboard / N06 không nhầm với số đo thật */
  if (g_sim_temp != 0 || g_sim_light != 0) d["sim"] = true;
#ifdef ENABLE_TEST_CMDS
  d["test_build"] = true;
#endif
  d["rssi"] = WiFi.RSSI();
  d["heap"] = ESP.getFreeHeap();
}

static void publish(const char *topic, JsonDocument &d)
{
  char buf[768];
  size_t n = serializeJson(d, buf, sizeof buf);
  mqtt.publish(topic, (const uint8_t *)buf, n);
}

static void send_telemetry()
{
  JsonDocument d;
  build_state_json(d);
  publish("v1/devices/me/telemetry", d);
}

static void send_fw_state(const char *state, const char *err = nullptr)
{
  JsonDocument d;
  d["fw_state"] = state;
  if (err) d["fw_error"] = err;
  publish("v1/devices/me/telemetry", d);
  mqtt.loop();
}

static ChecksumAlgo parse_algo(const char *a)
{
  if (!strcasecmp(a, "SHA256") || !strcasecmp(a, "SHA-256")) return CK_SHA256;
  if (!strcasecmp(a, "MD5")) return CK_MD5;
  return CK_NONE;
}

/* ---------------- RPC ---------------- */
static const char *rpc_device(const char *m)
{
  if (!strcmp(m, "Fan")) return "fan";
  if (!strcmp(m, "Outlet")) return "outlet";
  if (!strcmp(m, "Lamp")) return "lamp";
  if (!strcmp(m, "Curtain")) return "curtain";
  return nullptr;
}

static int param_int(JsonVariantConst p)
{
  if (p.is<bool>()) return p.as<bool>();
  if (p.is<int>()) return p.as<int>();
  if (p.is<float>()) return (int)p.as<float>();
  if (p.is<const char *>()) {
    const char *s = p.as<const char *>();
    return (!strcmp(s, "true") || !strcmp(s, "on")) ? 1 : atoi(s);
  }
  if (p.is<JsonObjectConst>()) {
    for (const char *k : {"value", "on", "enabled"})
      if (!p[k].isNull()) return param_int(p[k]);
  }
  return 0;
}

#ifdef ENABLE_OTA_URL_RPC
/* RPC otaUrl (V03): chỉ có khi build với -DENABLE_OTA_URL_RPC, mặc định TẮT.
 * {"url": "<phải bắt đầu bằng COREIOT_FW_BASE>", "version": "1.0.1", "sha256": "<64 ký tự hex, bắt buộc>"}
 * sha256 do chính người gửi cung cấp nên chỉ chống lỗi đường truyền, KHÔNG chống giả mạo
 * (firmware chưa được ký số). OTA chính đi qua cơ chế firmware của CoreIOT. */
static bool is_hex64(const char *s)
{
  if (strlen(s) != 64) return false;
  for (const char *c = s; *c; c++)
    if (!isxdigit((unsigned char)*c)) return false;
  return true;
}

static void rpc_ota_url(JsonVariantConst p, JsonDocument &resp)
{
  const char *url = p["url"] | "";
  const char *ver = p["version"] | "";
  const char *sha = p["sha256"] | "";
  if (ota_running)                    { resp["ok"] = false; resp["error"] = "ota_in_progress"; return; }
  if (!*url)                          { resp["ok"] = false; resp["error"] = "missing_url"; return; }
  if (strncmp(url, COREIOT_FW_BASE "/", strlen(COREIOT_FW_BASE) + 1) != 0) {
    resp["ok"] = false; resp["error"] = "bad_host"; return;
  }
  if (!*ver)                          { resp["ok"] = false; resp["error"] = "missing_version"; return; }
  if (strlen(ver) >= sizeof(((Persist *)0)->ota_target)) { resp["ok"] = false; resp["error"] = "version_too_long"; return; }
  if (!*sha)                          { resp["ok"] = false; resp["error"] = "missing_sha256"; return; }
  if (!is_hex64(sha))                 { resp["ok"] = false; resp["error"] = "bad_sha256"; return; }

  ota = OtaJob();
  ota.url = url;
  ota.version = ver;
  ota.checksum = sha;
  ota.algo = CK_SHA256;
  ota.source = "otaUrl";
  ota_requested = true;
  ota_busy_logged = false;
  event_log("OTA (otaUrl): yêu cầu phiên bản %s, có SHA-256", ver);
  resp["ok"] = true;
}
#endif

static void handle_rpc(const char *req_id, JsonDocument &req)
{
  const char *method = req["method"] | "";
  JsonVariantConst p = req["params"];
  JsonDocument resp;
  String err;

  if (!strncmp(method, "set", 3) && rpc_device(method + 3)) {
    const char *dev = rpc_device(method + 3);
    bool ok = outputs_request(dev, param_int(p), "CoreIOT", &err);
    resp["ok"] = ok;
    if (!ok) resp["error"] = err;
    resp["value"] = outputs_value(dev);
  } else if (!strncmp(method, "get", 3) && rpc_device(method + 3)) {
    /* widget switch/slider của CoreIOT cần giá trị trần */
    const char *dev = rpc_device(method + 3);
    int v = outputs_value(dev);
    if (strcmp(dev, "curtain") == 0) resp.set(v); else resp.set(v != 0);
  } else if (!strcmp(method, "allOff")) {
    /* RuleChain gửi params {"source":"rulechain"}; gọi tay từ dashboard thì ghi là CoreIOT */
    const char *src = p["source"] | "";
    resp["ok"] = outputs_request("all", 0, !strcasecmp(src, "rulechain") ? "RuleChain" : "CoreIOT", &err);
  } else if (!strcmp(method, "getState")) {
    build_state_json(resp);
  } else if (!strcmp(method, "otaUrl")) {
#ifdef ENABLE_OTA_URL_RPC
    rpc_ota_url(p, resp);
#else
    resp["ok"] = false;
    resp["error"] = "unknown_method";     /* V03: bản nộp không có RPC này; OTA đi qua CoreIOT */
#endif
  } else {
    resp["ok"] = false;
    resp["error"] = "unknown_method";   /* không có RPC tắt báo cháy: chỉ xác nhận tại chỗ */
  }
  char topic[64];
  snprintf(topic, sizeof topic, "v1/devices/me/rpc/response/%s", req_id);
  publish(topic, resp);
}

/* ---------------- Shared attributes: OTA của CoreIOT ---------------- */
static void request_fw_attrs()
{
  mqtt.publish("v1/devices/me/attributes/request/1",
               "{\"sharedKeys\":\"fw_title,fw_version,fw_size,fw_checksum,fw_checksum_algorithm\"}");
}

static void handle_attrs(JsonVariantConst a, bool is_response)
{
  const char *title = a["fw_title"] | "";
  const char *ver = a["fw_version"] | "";
  if (!*title || !*ver) return;
  if (strcmp(title, FW_TITLE) != 0) {
    event_log("OTA: bỏ qua firmware '%s' (không phải %s)", title, FW_TITLE);
    return;
  }
  if (!strcmp(ver, FW_VERSION)) return;   /* đã đúng phiên bản */
  if (ota_running) return;
  if (strlen(ver) >= sizeof(((Persist *)0)->ota_target)) {
    send_fw_state("FAILED", "version_too_long");
    return;
  }

  const char *ck = a["fw_checksum"] | "";
  const char *algo = a["fw_checksum_algorithm"] | "";
  if (!*ck || !*algo) {
    /* Bản tin cập nhật có thể thiếu checksum: hỏi lại đủ bộ một lần */
    if (!is_response && !attrs_rerequested) { attrs_rerequested = true; request_fw_attrs(); return; }
    send_fw_state("FAILED", "missing_checksum");
    event_log("OTA: package %s thiếu checksum, bỏ qua", ver);
    return;
  }
  attrs_rerequested = false;
  ChecksumAlgo ca = parse_algo(algo);
  if (ca == CK_NONE) {
    send_fw_state("FAILED", "unsupported_checksum");
    event_log("OTA: checksum %s không hỗ trợ, hãy tạo package với SHA-256", algo);
    return;
  }

  ota = OtaJob();
  ota.url = String(COREIOT_FW_BASE) + "/api/v1/" + COREIOT_TOKEN + "/firmware?title=" + title + "&version=" + ver;
  ota.version = ver;
  ota.checksum = ck;
  ota.algo = ca;
  ota.size = a["fw_size"] | 0u;
  ota.source = "CoreIOT";
  ota_requested = true;
  ota_busy_logged = false;
  event_log("OTA: có firmware %s %s (%lu byte, %s)", title, ver, (unsigned long)ota.size, algo);
}

static void on_mqtt(char *topic, byte *payload, unsigned int len)
{
  JsonDocument d;
  if (deserializeJson(d, payload, len)) return;
  if (!strncmp(topic, "v1/devices/me/rpc/request/", 26)) handle_rpc(topic + 26, d);
  else if (!strncmp(topic, "v1/devices/me/attributes/response/", 34)) handle_attrs(d["shared"], true);
  else if (!strcmp(topic, "v1/devices/me/attributes")) handle_attrs(d.as<JsonVariantConst>(), false);
}

static void mqtt_connected()
{
  mqtt.subscribe("v1/devices/me/rpc/request/+");
  mqtt.subscribe("v1/devices/me/attributes");
  mqtt.subscribe("v1/devices/me/attributes/response/+");

  Persist ps = persist_get();
  JsonDocument a;
  a["fw_title"] = FW_TITLE;
  a["fw_version"] = FW_VERSION;
  a["ip"] = WiFi.localIP().toString();
  a["mac"] = WiFi.macAddress();
  a["boot_count"] = ps.boot_count;
  a["room_id"] = ROOM_ID;
  a["reset_reason"] = (int)esp_reset_reason();
  publish("v1/devices/me/attributes", a);

  JsonDocument fw;
  fw["current_fw_title"] = FW_TITLE;
  fw["current_fw_version"] = FW_VERSION;
  if (ps.ota_pending) {
    /* Không có rollback tự động: nếu phiên bản chạy không phải bản vừa ghi thì chỉ báo lỗi */
    bool ok = !strcmp(ps.ota_target, FW_VERSION);
    fw["fw_state"] = ok ? "UPDATED" : "FAILED";
    if (!ok) fw["fw_error"] = "version_mismatch_after_boot";
    if (ok) event_log("OTA: đang chạy phiên bản mới %s", FW_VERSION);
    else    event_log("OTA: sau khi khởi động lại đang chạy %s, không phải %s", FW_VERSION, ps.ota_target);
    persist_update([](Persist &p) { p.ota_pending = 0; });
  }
  publish("v1/devices/me/telemetry", fw);

  request_fw_attrs();
  event_log("MQTT: đã kết nối CoreIOT");
}

/* ---------------- OTA ---------------- */
struct Hasher {
  ChecksumAlgo algo;
  mbedtls_sha256_context sha;
  mbedtls_md5_context md5;

  explicit Hasher(ChecksumAlgo a) : algo(a)
  {
    if (algo == CK_SHA256) { mbedtls_sha256_init(&sha); sha256_starts(&sha); }
    if (algo == CK_MD5)    { mbedtls_md5_init(&md5);    md5_starts(&md5); }
  }
  ~Hasher()
  {
    if (algo == CK_SHA256) mbedtls_sha256_free(&sha);
    if (algo == CK_MD5)    mbedtls_md5_free(&md5);
  }
  void update(const uint8_t *b, size_t n)
  {
    if (algo == CK_SHA256) sha256_update(&sha, b, n);
    if (algo == CK_MD5)    md5_update(&md5, b, n);
  }
  String hex()
  {
    uint8_t out[32];
    size_t n = 0;
    if (algo == CK_SHA256) { sha256_finish(&sha, out); n = 32; }
    if (algo == CK_MD5)    { md5_finish(&md5, out);    n = 16; }
    char h[65];
    for (size_t i = 0; i < n; i++) sprintf(h + 2 * i, "%02x", out[i]);
    h[2 * n] = 0;
    return String(h);
  }
};

/* Đích ghi của HTTPClient::writeToStream(): ghi flash + băm + giữ MQTT/ESP-NOW sống.
 * writeToStream tự giải mã Transfer-Encoding: chunked (V17), nên header của từng chunk
 * không lọt vào firmware hay vào hash. Trả về 0 từ write() là cách báo hủy. */
class OtaSink : public Stream {
public:
  OtaSink(Hasher &h, String &e) : hash(h), err(e) {}
  size_t total = 0;

  size_t write(const uint8_t *b, size_t n) override
  {
    if (status_get().state == FS_FIRE) { err = "fire_alarm_during_ota"; return 0; }
    if (Update.write(const_cast<uint8_t *>(b), n) != n) { err = Update.errorString(); return 0; }
    hash.update(b, n);
    total += n;
    uint32_t now = millis();
    if (now - last_pump > 200) {      /* giữ MQTT sống trong lúc tải; ESP-NOW chạy bằng timer riêng */
      last_pump = now;
      mqtt.loop();
    }
    return n;
  }
  size_t write(uint8_t c) override { return write(&c, 1); }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}

private:
  Hasher &hash;
  String &err;
  uint32_t last_pump = 0;
};

/* Tải, vừa ghi flash vừa băm. Trả về true nếu đã ghi xong và (nếu có checksum) khớp.
 * Lỗi -> err, phân vùng mới bị hủy, thiết bị vẫn chạy bản cũ. */
static bool ota_download(const OtaJob &j, String &err)
{
  /* Không bắt đầu tải khi đang báo cháy; giữa lúc tải thì OtaSink::write() kiểm tra lại */
  if (status_get().state == FS_FIRE) { err = "fire_alarm_during_ota"; return false; }
  HTTPClient http;
  WiFiClient plain;
  WiFiClientSecure secure;
  bool https = j.url.startsWith("https");
  if (https) secure.setInsecure();   /* BTL: chưa kiểm tra chứng chỉ server (ghi vào phần hạn chế) */
  if (!http.begin(https ? (WiFiClient &)secure : plain, j.url)) { err = "http_begin"; return false; }
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(15000);            /* 15 s không nhận được byte nào -> lỗi */

  int code = http.GET();
  if (code != HTTP_CODE_OK) { err = "http_" + String(code); http.end(); return false; }
  int len = http.getSize();          /* -1 nếu server dùng chunked */
  if (j.size && len > 0 && (uint32_t)len != j.size) { err = "size_mismatch"; http.end(); return false; }
  if (len <= 0 && j.size) len = j.size;

  if (!Update.begin(len > 0 ? (size_t)len : UPDATE_SIZE_UNKNOWN)) {
    err = Update.errorString(); http.end(); return false;
  }

  Hasher hash(j.algo);
  OtaSink sink(hash, err);
  uint32_t t0 = millis();
  int got = http.writeToStream(&sink);
  http.end();
  if (got < 0 && !err.length()) err = "download_" + HTTPClient::errorToString(got);
  if (!err.length() && len > 0 && sink.total != (size_t)len) err = "incomplete";
  if (!err.length() && sink.total == 0) err = "empty_download";
  if (err.length()) { Update.abort(); return false; }

  event_log("OTA: tải xong %u byte sau %lu ms", (unsigned)sink.total, (unsigned long)(millis() - t0));
  send_fw_state("DOWNLOADED");

  if (j.algo != CK_NONE) {
    String got_hash = hash.hex();
    if (!got_hash.equalsIgnoreCase(j.checksum)) {
      Update.abort();
      err = "checksum_mismatch";
      return false;
    }
    send_fw_state("VERIFIED");
  }
  if (!Update.end(true)) { err = Update.errorString(); return false; }
  return true;
}

static void do_ota()
{
  if (status_get().state == FS_FIRE) {     /* không cập nhật khi đang báo cháy */
    if (!ota_busy_logged) {
      ota_busy_logged = true;
      send_fw_state("FAILED", "dang bao chay, se thu lai sau");
      event_log("OTA: hoãn vì đang báo cháy");
    }
    return;
  }
  ota_requested = false;
  ota_busy_logged = false;
  ota_running = true;
  OtaJob job = ota;
  /* Chỉ log tên và phiên bản: URL chứa access token */
  event_log("OTA: bắt đầu tải %s %s (nguồn %s)", FW_TITLE, job.version.c_str(), job.source);
  send_fw_state("DOWNLOADING");

  String err;
  bool ok = ota_download(job, err);
  ota_running = false;
  if (!ok) {
    event_log("OTA lỗi: %s, vẫn chạy %s", err.c_str(), FW_VERSION);
    send_fw_state("FAILED", err.c_str());
    if (err == "fire_alarm_during_ota") ota_requested = true;   /* thử lại sau khi hết báo cháy */
    return;
  }
  send_fw_state("UPDATING");
  String ver = job.version;
  persist_update([&](Persist &p) {
    p.ota_pending = 1;
    strlcpy(p.ota_target, ver.c_str(), sizeof p.ota_target);
  });
  event_log("OTA: khởi động lại vào %s", ver.c_str());
  delay(300);
  esp_restart();
}

/* ---------------- Mô phỏng Wokwi ---------------- */
#ifdef WOKWI_SIM
#ifndef WOKWI_PIR_PIN
#define WOKWI_PIR_PIN 10
#endif
/* Wokwi không mô phỏng ESP-NOW giữa hai board. Trong bản Wokwi, PIR nối thẳng vào Node 1
 * và được đóng gói đúng như gói PRESENCE của Node 2 (cùng ROOM_ID), rồi đi qua đúng đường
 * xử lý on_link_data(): lọc phòng, đếm gói, tính vacant_s, phát hiện mất Node 2. */
static void wokwi_fake_node2(uint32_t now)
{
  static uint32_t last = 0, seq = 0;
  static int last_motion = -1;
  int motion = digitalRead(WOKWI_PIR_PIN) == HIGH;
  if (motion == last_motion && now - last < 1000) return;
  last = now;
  last_motion = motion;
  room_link_msg_t m = {};
  m.magic = ROOM_LINK_MAGIC; m.version = ROOM_LINK_VERSION; m.type = LINK_PRESENCE;
  m.node_id = 2; m.motion = motion; m.seq = ++seq; m.uptime_ms = now; m.room_id = ROOM_ID;
  on_link_data((const uint8_t *)&m, sizeof m);
}
#endif

/* ---------------- Vòng lặp ---------------- */
void comm_task(void *)
{
  WiFi.mode(WIFI_STA);
#if BLE_ENABLE
  /* Wi-Fi và BLE dùng chung một radio: ESP-IDF bắt buộc bật modem sleep khi chạy cả hai
   * (tắt thì chip dừng với lỗi "Should enable WiFi modem sleep when both WiFi and Bluetooth
   * are enabled"). Modem sleep làm rơi thêm một phần gói ESP-NOW; BLE bù lại đường đó. */
  WiFi.setSleep(true);
#else
  WiFi.setSleep(false);   /* không có BLE: tắt modem sleep để không rơi gói ESP-NOW */
#endif
  WiFi.setAutoReconnect(true);
#ifdef WOKWI_SIM
  WiFi.begin("Wokwi-GUEST", "", 6);   /* mạng ảo của Wokwi, kênh 6, ra Internet được */
  pinMode(WOKWI_PIR_PIN, INPUT);
  event_log("WOKWI: bản mô phỏng, PIR nối thẳng GPIO %d thay cho Node 2", WOKWI_PIR_PIN);
#else
  WiFi.begin(WIFI_SSID, WIFI_PASS);
#endif
  espnow_init();
  espnow_timer_start();
  ble_start();
  web_init();

  char client_id[24];
  snprintf(client_id, sizeof client_id, "room-%06lX", (unsigned long)(ESP.getEfuseMac() & 0xFFFFFF));
  mqtt.setBufferSize(1024);
  mqtt.setCallback(on_mqtt);
  mqtt.setSocketTimeout(5);   /* chờ CONNACK tối đa 5 s (mặc định 15 s) */
  net.setTimeout(5);          /* đọc/ghi socket tối đa 5 s */

  /* V06: mất Internet nhưng còn Wi-Fi thì mỗi lần thử kết nối có thể chặn vài giây (DNS, TCP).
   * Web và ESP-NOW đã tách khỏi vòng lặp này; ở đây giãn dần khoảng thử lại 5 s -> 60 s
   * để luồng mạng không bị chặn liên tục, và nhớ IP của CoreIOT để không phải hỏi DNS mỗi lần. */
  IPAddress broker_ip;
  bool have_ip = false;
  uint32_t last_try = 0, retry_ms = 5000, last_tel = 0;
  bool wifi_was = false;

  for (;;) {
    uint32_t now = millis();
    bool wifi = WiFi.status() == WL_CONNECTED;

    if (wifi && !wifi_was) {
      event_log("Wi-Fi: %s, kênh %d", WiFi.localIP().toString().c_str(), WiFi.channel());
      if (!mdns_ok) mdns_ok = MDNS.begin(MDNS_NAME);
    } else if (!wifi && wifi_was) {
      event_log("Wi-Fi: mất kết nối");
    }
    wifi_was = wifi;

    if (wifi && !mqtt.connected() && now - last_try > retry_ms) {
      last_try = now;
      if (!have_ip) have_ip = WiFi.hostByName(COREIOT_HOST, broker_ip) == 1;
      if (have_ip) mqtt.setServer(broker_ip, COREIOT_PORT);
      if (have_ip && mqtt.connect(client_id, COREIOT_TOKEN, nullptr)) {
        retry_ms = 5000;
        mqtt_connected();
      } else {
        retry_ms = min<uint32_t>(retry_ms * 2, 60000);
        if (have_ip && mqtt.state() == MQTT_CONNECTION_TIMEOUT) have_ip = false;   /* IP có thể đã đổi */
        Serial.printf("MQTT lỗi kết nối (%s, rc=%d), thử lại sau %lu s\n", have_ip ? "tcp" : "dns",
                      mqtt.state(), (unsigned long)(retry_ms / 1000));
      }
    }
    mqtt.loop();
#ifdef WOKWI_SIM
    wokwi_fake_node2(now);
#endif

    if (mqtt.connected()) {
      RoomStatus s = status_get();
      uint32_t period = s.state >= FS_PRE_ALARM ? TELEMETRY_ALERT_MS : TELEMETRY_NORMAL_MS;
      if (g_state_dirty || now - last_tel >= period) {
        g_state_dirty = false;
        last_tel = now;
        send_telemetry();
      }
      EventRec e;
      for (int i = 0; i < 4 && event_pop_pending(&e); i++) {
        JsonDocument d;
        d["event"] = e.text;
        publish("v1/devices/me/telemetry", d);
      }
      if (ota_requested) do_ota();
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
