#pragma once
#include <ArduinoJson.h>
/* Trạng thái đầy đủ dạng JSON, dùng chung cho telemetry, RPC getState và web */
void build_state_json(JsonDocument &d);
