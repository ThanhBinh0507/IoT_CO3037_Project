#!/usr/bin/env python3
"""
Sinh coreiot/dashboard_phong_ktx.json: dashboard "Phòng KTX" để import vào CoreIOT
(Dashboards -> + -> Import dashboard). Chạy lại script khi đổi khóa telemetry hoặc bố cục:

    python3 coreiot/make_dashboard.py

Widget dùng tên đầy đủ (typeFullFqn) của thư viện widget hệ thống ThingsBoard, có trong
cả bản 3.9 lẫn 4.x. CoreIOT dựng trên ThingsBoard (có tab "Calculated fields" => bản 4.x).
Entity alias chọn theo device profile KTX_Room, nên file không chứa ID thiết bị hay token:
import vào tài khoản nào cũng được, Phong_A101 và Phong_A102 chọn ở thanh công cụ.
"""
import copy
import json
import pathlib
import uuid

OUT = pathlib.Path(__file__).resolve().parent / "dashboard_phong_ktx.json"
PROFILE = "KTX_Room"          # tên device profile trên CoreIOT (phải khớp từng ký tự)
NS = uuid.UUID("6b74785f-0000-4b1d-9a5e-5a6d61727401")
ALIAS = str(uuid.uuid5(NS, "alias-phong"))


def wid(name):
    return str(uuid.uuid5(NS, "widget-" + name))


FONT = lambda size, weight="500", lh="1": {"family": "Roboto", "size": size, "sizeUnit": "px",
                                           "style": "normal", "weight": weight, "lineHeight": lh}


def key(name, label, color="#2196f3", ktype="timeseries", units=None, decimals=None, settings=None):
    return {"name": name, "type": ktype, "label": label, "color": color, "settings": settings or {},
            "_hash": round(uuid.uuid5(NS, name + label).int % 10**8 / 10**8, 8),
            "units": units, "decimals": decimals, "funcBody": None,
            "usePostProcessing": None, "postFuncBody": None, "aggregationType": None}


def entity_ds(keys):
    return [{"type": "entity", "name": "", "entityAliasId": ALIAS, "filterId": None,
             "dataKeys": keys, "alarmFilterConfig": {"statusList": ["ACTIVE"]}}]


BASE = {"showTitle": True, "backgroundColor": "#ffffff", "color": "rgba(0, 0, 0, 0.87)", "padding": "8px",
        "dropShadow": True, "enableFullscreen": False, "widgetStyle": {}, "actions": {}, "widgetCss": "",
        "titleStyle": {"fontSize": "16px", "fontWeight": 400}, "showTitleIcon": False, "titleTooltip": "",
        "noDataDisplayMessage": "", "pageSize": 1024, "showLegend": False, "useDashboardTimewindow": True,
        "displayTimewindow": True, "configMode": "advanced"}

widgets, layout = {}, {}


def add(name, fqn, wtype, col, row, sx, sy, config):
    i = wid(name)
    cfg = copy.deepcopy(BASE)
    cfg.update(config)
    widgets[i] = {"typeFullFqn": fqn, "type": wtype, "sizeX": sx, "sizeY": sy, "config": cfg, "id": i}
    layout[i] = {"sizeX": sx, "sizeY": sy, "row": row, "col": col}


# ---------- 1. Trạng thái phòng (màu theo state) ----------
STATE_FN = r"""
var d = data && data.length ? data[0] : {};
var st = d['state'] || '—';
var bg = {NORMAL: '#2e7d32', PRE_ALARM: '#f9a825', FIRE: '#c62828', WARMUP: '#546e7a'}[st] || '#546e7a';
var vi = {NORMAL: 'Bình thường', PRE_ALARM: 'Cảnh báo sớm', FIRE: 'CÓ CHÁY', WARMUP: 'Đang khởi động'}[st] || st;
var sim = (d['sim'] === true || d['sim'] === 'true') ? ' <span style="font-size:13px;border:1px solid #fff;border-radius:4px;padding:1px 6px">SIM</span>' : '';
var faults = d['fault_names'] && d['fault_names'] !== '-' ? d['fault_names'] : 'không có';
return '<div style="height:100%;box-sizing:border-box;padding:14px 18px;border-radius:8px;color:#fff;background:' + bg + ';font-family:Roboto,sans-serif">' +
  '<div style="font-size:13px;opacity:.85">' + (d['entityName'] || '') + ' · trạng thái phòng</div>' +
  '<div style="font-size:34px;font-weight:600;margin:6px 0">' + vi + sim + '</div>' +
  '<div style="font-size:14px">Lý do: <b>' + (d['cause'] || '—') + '</b></div>' +
  '<div style="font-size:14px">Lỗi cảm biến: <b>' + faults + '</b></div>' +
  '</div>';
"""
add("state", "system.cards.markdown_card", "latest", 0, 0, 8, 4, {
    "showTitle": False, "padding": "0px", "backgroundColor": "rgba(0,0,0,0)",
    "datasources": entity_ds([key("state", "state"), key("cause", "cause"),
                              key("fault_names", "fault_names"), key("sim", "sim")]),
    "settings": {"useMarkdownTextFunction": True, "markdownTextFunction": STATE_FN.strip(),
                 "markdownTextPattern": "${state}", "applyDefaultMarkdownStyle": False,
                 "markdownCss": ""},
    "title": "Trạng thái phòng"})


# ---------- 2. Value card: nhiệt, ẩm, ánh sáng, phòng trống ----------
def value_card(name, k, label, icon, units, decimals, col, color="#5469FF"):
    # TB 4.x tự đổi đơn vị theo ký hiệu (°C, %, s) và có bản làm value card quay vòng mãi:
    # không đặt units cho widget, ghi đơn vị vào nhãn.
    if units:
        label = f"{label} ({units})"
    units = None
    col_cfg = lambda c: {"type": "constant", "color": c, "colorFunction": "return '" + c + "';"}
    add(name, "system.cards.value_card", "latest", col, 0, 4, 4, {
        # luôn lấy giá trị MỚI NHẤT: không theo khung thời gian / gộp AVG của dashboard
        # (CoreIOT 4.3: ô số dùng timewindow có AVG bị đứng ở giá trị cũ)
        "useDashboardTimewindow": False, "displayTimewindow": False,
        "timewindow": {"realtime": {"interval": 1000, "timewindowMs": 60000},
                       "aggregation": {"type": "NONE", "limit": 1}},
        "showTitle": False, "padding": "0px", "backgroundColor": "rgba(0, 0, 0, 0)",
        "datasources": entity_ds([key(k, label, units=units, decimals=decimals)]),
        "units": units, "decimals": decimals, "title": label,
        "settings": {"labelPosition": "top", "layout": "square", "showLabel": True, "labelFont": FONT(16),
                     "labelColor": col_cfg("rgba(0, 0, 0, 0.87)"), "showIcon": True, "iconSize": 40,
                     "iconSizeUnit": "px", "icon": icon, "iconColor": col_cfg(color),
                     "valueFont": FONT(48), "valueColor": col_cfg("rgba(0, 0, 0, 0.87)"),
                     "showDate": True, "dateFormat": {"format": None, "lastUpdateAgo": True, "custom": False},
                     "dateFont": FONT(12), "dateColor": col_cfg("rgba(0, 0, 0, 0.38)"),
                     "background": {"type": "color", "color": "#fff",
                                    "overlay": {"enabled": False, "color": "rgba(255,255,255,0.72)", "blur": 3}}}})


value_card("temp", "temperature", "Nhiệt độ", "thermostat", "°C", 1, 8, "#e53935")
value_card("hum", "humidity", "Độ ẩm", "water_drop", "%", 0, 12, "#1e88e5")
value_card("light", "light", "Ánh sáng", "light_mode", "", 0, 16, "#f9a825")
value_card("vacant", "vacant_s", "Phòng trống", "timer", "s", 0, 20, "#6d4c41")


# ---------- 3. Công tắc RPC (single switch): trạng thái đọc từ telemetry, bật/tắt gọi RPC ----------
TO_BOOL = "return data === true || data === 'true' || data === 1 || data === '1';"
RPC = lambda method: {"method": method, "requestTimeout": 5000, "requestPersistent": False,
                      "persistentPollingInterval": 1000}
GET_TS = lambda k, fn: {"action": "GET_TIME_SERIES", "defaultValue": False, "executeRpc": RPC("get" + k.title()),
                        "getAttribute": {"key": k, "scope": None}, "getTimeSeries": {"key": k},
                        "getAlarmStatus": {"severityList": None, "typeList": None},
                        "dataToValue": {"type": "FUNCTION", "compareToValue": True, "dataToValueFunction": fn}}
DISABLED = {"action": "DO_NOTHING", "defaultValue": False, "getAttribute": {"key": "state", "scope": None},
            "getTimeSeries": {"key": "state"}, "getAlarmStatus": {"severityList": None, "typeList": None},
            "dataToValue": {"type": "NONE", "compareToValue": True, "dataToValueFunction": "return data;"}}


def set_rpc(method, vtype, const=None):
    return {"action": "EXECUTE_RPC", "executeRpc": RPC(method),
            "setAttribute": {"key": "state", "scope": "SERVER_SCOPE"}, "putTimeSeries": {"key": "state"},
            "valueToData": {"type": vtype, "constantValue": const,
                            "valueToDataFunction": "return value;"}}


def switch(name, k, label, icon, col, row):
    m = k.title()   # fan -> Fan
    add(name, "system.single_switch", "rpc", col, row, 6, 2, {
        "showTitle": False, "padding": "0px", "title": label,
        "targetDevice": {"type": "entity", "entityAliasId": ALIAS},
        "settings": {"initialState": GET_TS(k, TO_BOOL), "disabledState": DISABLED,
                     "onUpdateState": set_rpc("set" + m, "CONSTANT", True),
                     "offUpdateState": set_rpc("set" + m, "CONSTANT", False),
                     "layout": "right", "autoScale": True, "showLabel": True, "label": label,
                     "labelFont": FONT(16, lh="24px"), "labelColor": "rgba(0, 0, 0, 0.76)",
                     "showIcon": True, "icon": icon, "iconSize": 24, "iconSizeUnit": "px",
                     "iconColor": "rgba(0, 0, 0, 0.76)", "showOnLabel": True, "onLabel": "Bật",
                     "showOffLabel": True, "offLabel": "Tắt",
                     "background": {"type": "color", "color": "#fff",
                                    "overlay": {"enabled": False, "color": "rgba(255,255,255,0.72)", "blur": 3}},
                     "padding": "12px"}})


switch("sw_fan", "fan", "Quạt", "mdi:fan", 0, 4)
switch("sw_outlet", "outlet", "Ổ cắm", "mdi:power-socket-eu", 6, 4)
switch("sw_lamp", "lamp", "Đèn", "mdi:lightbulb-outline", 12, 4)

# ---------- 4. Slider cửa sổ ----------
add("curtain", "system.slider", "rpc", 0, 6, 18, 3, {
    "showTitle": True, "title": "Cửa sổ (% mở)", "padding": "0px",
    "targetDevice": {"type": "entity", "entityAliasId": ALIAS},
    "settings": {"initialState": dict(GET_TS("curtain", "return Number(data) || 0;"), defaultValue=0),
                 "disabledState": DISABLED,
                 "valueChange": set_rpc("setCurtain", "VALUE", 0),
                 "layout": "default", "autoScale": True, "showValue": True, "valueUnits": "%",
                 "valueDecimals": 0, "showTicks": True, "tickMin": 0, "tickMax": 100,
                 "background": {"type": "color", "color": "#fff",
                                "overlay": {"enabled": False, "color": "rgba(255,255,255,0.72)", "blur": 3}},
                 "padding": "12px"}})

# ---------- 5. Liên kết Node 2 (ESP-NOW T06, BLE T03) + firmware ----------
LINK_FN = r"""
var d = data && data.length ? data[0] : {};
function on(v) { return v === true || v === 'true'; }
function dot(v) { return '<span style="display:inline-block;width:10px;height:10px;border-radius:50%;margin-right:6px;background:' + (on(v) ? '#2e7d32' : '#c62828') + '"></span>'; }
function row(k, v) { return '<tr><td style="padding:3px 8px 3px 0;color:#666">' + k + '</td><td style="padding:3px 0"><b>' + v + '</b></td></tr>'; }
var rx = Number(d['node2_rx'] || 0), lost = Number(d['node2_lost'] || 0);
var pct = rx + lost > 0 ? (100 * rx / (rx + lost)).toFixed(1) + ' %' : '—';
return '<div style="font-family:Roboto,sans-serif;font-size:14px;padding:4px 6px">' +
  '<table style="border-collapse:collapse;width:100%">' +
  row('Node 2', dot(d['node2_online']) + (on(d['node2_online']) ? 'online' : 'mất liên lạc')) +
  row('ESP-NOW (T06)', dot(d['espnow_online']) + 'nhận ' + rx + ', mất ' + lost + ' (' + pct + ')') +
  row('BLE (T03)', dot(d['ble_online']) + 'nhận ' + (d['ble_rx'] || 0)) +
  row('Chuyển động', on(d['motion']) ? 'có người' : 'không') +
  row('Firmware', (d['current_fw_version'] || '—') + (d['fw_state'] ? ' · ' + d['fw_state'] : '')) +
  row('Wi-Fi RSSI', d['rssi'] !== undefined && d['rssi'] !== '' ? d['rssi'] + ' dBm' : '—') +
  '</table></div>';
"""
add("link", "system.cards.markdown_card", "latest", 18, 4, 6, 5, {
    "title": "Node 2 và firmware",
    "datasources": entity_ds([key(k, k) for k in ("node2_online", "espnow_online", "ble_online", "ble_rx",
                                                  "node2_rx", "node2_lost", "motion", "current_fw_version",
                                                  "fw_state", "rssi")]),
    "settings": {"useMarkdownTextFunction": True, "markdownTextFunction": LINK_FN.strip(),
                 "markdownTextPattern": "${node2_online}", "applyDefaultMarkdownStyle": False, "markdownCss": ""}})


# ---------- 6. Biểu đồ theo thời gian ----------
def line(k, label, color, units, decimals, yaxis="default"):
    label = f"{label} ({units})" if units else label   # như value_card: không đặt units
    return key(k, label, color, units=None, decimals=decimals, settings={
        "yAxisId": yaxis, "showInLegend": True, "dataHiddenByDefault": False, "type": "line",
        "lineSettings": {"showLine": True, "step": False, "stepType": "start", "smooth": True,
                         "lineType": "solid", "lineWidth": 2, "showPoints": False, "showPointLabel": False,
                         "pointLabelPosition": "top", "pointLabelFont": FONT(11, "400"),
                         "pointLabelColor": "rgba(0, 0, 0, 0.76)", "pointShape": "circle", "pointSize": 14,
                         "fillAreaSettings": {"type": "none", "opacity": 0.4, "gradient": {"start": 100, "end": 0}}}})


AXIS = lambda pos: {"show": True, "label": "", "labelFont": FONT(12, "600"), "labelColor": "rgba(0, 0, 0, 0.54)",
                    "position": pos, "showTickLabels": True, "tickLabelFont": FONT(11, "400"),
                    "tickLabelColor": "rgba(0, 0, 0, 0.54)", "showTicks": True, "ticksColor": "rgba(0, 0, 0, 0.54)",
                    "showLine": True, "lineColor": "rgba(0, 0, 0, 0.54)", "showSplitLines": True,
                    "splitLinesColor": "rgba(0, 0, 0, 0.12)"}


def chart(name, title, keys, col, row):
    add(name, "system.time_series_chart", "timeseries", col, row, 12, 6, {
        "title": title, "datasources": entity_ds(keys),
        "settings": {"showLegend": True,
                     "legendConfig": {"direction": "row", "position": "bottom", "sortDataKeys": False,
                                      "showMin": True, "showMax": True, "showAvg": False, "showTotal": False,
                                      "showLatest": True},
                     "thresholds": [], "dataZoom": True, "stack": False, "yAxis": AXIS("left"),
                     "xAxis": dict(AXIS("bottom"), ticksFormat={}), "showTooltip": True,
                     "tooltipTrigger": "axis", "tooltipShowDate": True,
                     "background": {"type": "color", "color": "#fff",
                                    "overlay": {"enabled": False, "color": "rgba(255,255,255,0.72)", "blur": 3}}}})


chart("ch_th", "Nhiệt độ và độ ẩm", [line("temperature", "Nhiệt độ", "#e53935", "°C", 1),
                                    line("humidity", "Độ ẩm", "#1e88e5", "%", 0)], 0, 9)
chart("ch_light", "Ánh sáng", [line("light", "Ánh sáng", "#f9a825", "", 0)], 12, 9)

# ---------- 7. Alarm và nhật ký sự kiện ----------
ALARM_KEYS = [key("createdTime", "Thời điểm", ktype="alarm"), key("type", "Loại", "#f44336", ktype="alarm"),
              key("severity", "Mức", "#ffc107", ktype="alarm"), key("status", "Trạng thái", "#607d8b", ktype="alarm")]
add("alarms", "system.alarm_widgets.alarms_table", "alarm", 0, 15, 12, 7, {
    "title": "Cảnh báo (alarm)", "useDashboardTimewindow": False,
    "timewindow": {"realtime": {"interval": 1000, "timewindowMs": 7 * 86400000},
                   "aggregation": {"type": "NONE", "limit": 200}},
    "alarmSource": {"type": "entity", "name": "alarms", "entityAliasId": ALIAS, "filterId": None,
                    "dataKeys": ALARM_KEYS},
    "alarmSearchStatus": "ANY", "alarmsPollingInterval": 5, "alarmStatusList": [], "alarmSeverityList": [],
    "alarmTypeList": [], "searchPropagatedAlarms": False, "alarmFilterConfig": {"statusList": []},
    "settings": {"enableSelection": True, "enableSearch": True, "displayDetails": True,
                 "allowAcknowledgment": True, "allowClear": True, "allowAssign": False, "displayActivity": False,
                 "displayPagination": True, "defaultPageSize": 10, "defaultSortOrder": "-createdTime",
                 "enableSelectColumnDisplay": True, "enableStickyAction": False, "enableFilter": True,
                 "entitiesTitle": None, "alarmsTitle": "Cảnh báo"}})

add("events", "system.cards.timeseries_table", "timeseries", 12, 15, 12, 7, {
    "title": "Nhật ký sự kiện (Node 1)", "useDashboardTimewindow": False,
    "timewindow": {"realtime": {"interval": 1000, "timewindowMs": 86400000},
                   "aggregation": {"type": "NONE", "limit": 500}},
    "datasources": entity_ds([key("event", "Sự kiện")]),
    "settings": {"showTimestamp": True, "displayPagination": True, "defaultPageSize": 10,
                 "enableSearch": True, "enableSelectColumnDisplay": False, "enableStickyHeader": True,
                 "hideEmptyLines": True, "showMilliseconds": False, "useEntityLabel": False,
                 "reserveSpaceForHiddenAction": "true"}})

# ---------- Dashboard ----------
dash = {
    "title": "Phòng KTX",
    "image": None, "mobileHide": False, "mobileOrder": None, "name": "Phòng KTX", "resources": [],
    "configuration": {
        "description": "Phòng KTX thông minh (BTL IoT): trạng thái, cảm biến, điều khiển RPC, liên kết Node 2 "
                       "(ESP-NOW + BLE), alarm, nhật ký. Sinh bởi coreiot/make_dashboard.py.",
        "widgets": widgets,
        "states": {"default": {"name": "Phòng KTX", "root": True, "layouts": {"main": {
            "widgets": layout,
            "gridSettings": {"backgroundColor": "#eeeeee", "color": "rgba(0,0,0,0.870588)", "columns": 24,
                             "margin": 10, "outerMargin": True, "backgroundSizeMode": "100%",
                             "autoFillHeight": False, "rowHeight": 70, "mobileAutoFillHeight": False,
                             "mobileRowHeight": 70}}}}},
        "entityAliases": {ALIAS: {"id": ALIAS, "alias": "Phòng", "filter": {
            "type": "deviceType", "resolveMultiple": False, "deviceNameFilter": "", "deviceTypes": [PROFILE]}}},
        "filters": {},
        "timewindow": {"displayValue": "", "selectedTab": 0, "hideInterval": False, "hideAggregation": False,
                       "hideAggInterval": False, "hideTimezone": False,
                       "realtime": {"realtimeType": 0, "interval": 5000, "timewindowMs": 3600000,
                                    "quickInterval": "CURRENT_DAY"},
                       "history": {"historyType": 0, "interval": 5000, "timewindowMs": 3600000},
                       "aggregation": {"type": "NONE", "limit": 25000}},
        "settings": {"stateControllerId": "entity", "showTitle": True, "showDashboardsSelect": False,
                     "showEntitiesSelect": True, "showDashboardTimewindow": True, "showDashboardExport": True,
                     "toolbarAlwaysOpen": True, "titleColor": "rgba(0,0,0,0.870588)", "showFilters": False,
                     "showDashboardLogo": False, "showUpdateDashboardImage": False},
    },
}
OUT.write_text(json.dumps(dash, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
print(f"{OUT.name}: {len(widgets)} widget")
