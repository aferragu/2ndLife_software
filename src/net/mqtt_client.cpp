#include "net/mqtt_client.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "app/client_attributes.h"
#include "app/params_store.h"
#include "app/shared_attributes.h"
#include "credentials.h"
#include "logic/attribute_table.h"
#include "logic/telemetry_map.h"

namespace {

constexpr const char* TB_HOST = "thingsboard.cloud";
constexpr uint16_t TB_PORT = 1883;

constexpr const char* TOPIC_TELEMETRY = "v1/devices/me/telemetry";
constexpr const char* TOPIC_ATTRIBUTES = "v1/devices/me/attributes";
constexpr const char* TOPIC_ATTR_REQUEST = "v1/devices/me/attributes/request/1";
constexpr const char* TOPIC_ATTR_RESPONSE = "v1/devices/me/attributes/response/";
constexpr const char* TOPIC_RPC_REQUEST = "v1/devices/me/rpc/request/";
constexpr const char* TOPIC_RPC_RESPONSE = "v1/devices/me/rpc/response/";

// One connection attempt waits at most TCP_TIMEOUT_S to open the socket plus
// MQTT_SOCKET_TIMEOUT_S for the broker's answer.
constexpr uint32_t TCP_TIMEOUT_S = 2;
constexpr uint16_t MQTT_SOCKET_TIMEOUT_S = 2;
constexpr uint16_t MQTT_BUFFER_SIZE = 2048;  // the attribute response is ~1 KB

constexpr uint32_t RETRY_FIRST_MS = 5000;   // then 10, 20, 40, 60, 60, ... s
constexpr uint32_t RETRY_MAX_MS = 60000;
constexpr uint32_t ATTRIBUTES_CHECK_MS = 1000;

// Optional telemetry keys (telemetria.md, section 3): build with
// -D TELEMETRY_OPTIONAL to publish them.
#ifdef TELEMETRY_OPTIONAL
constexpr bool OPTIONAL_KEYS = true;
#else
constexpr bool OPTIONAL_KEYS = false;
#endif

SystemState* state = nullptr;
const char* fw_version = "";

WiFiClient wifi_client;
PubSubClient mqtt(wifi_client);
AttributeTable attributes;

uint32_t retry_delay_ms = RETRY_FIRST_MS;
uint32_t last_attempt_ms = 0;
bool attempted = false;
uint32_t last_telemetry_ms = 0;
uint32_t last_attributes_ms = 0;
bool was_connected = false;

// Outgoing payloads. A single buffer: there is one loop and the publishing
// functions never run nested.
char payload[MQTT_BUFFER_SIZE];

// --- Server address -----------------------------------------------------------
// Resolved once with the standard WiFi.hostByName() and kept, in its own
// pass; repeated only after many failed connections, in case the server
// address changed. If the DNS server does not answer, hostByName() waits up to
// 15 s and the watchdog (10 s) restarts the ESP32: accepted, as unlikely.

constexpr uint8_t FAILURES_BEFORE_RESOLVING_AGAIN = 10;

IPAddress server_ip;  // 0.0.0.0: not resolved
uint8_t failed_connections = 0;

bool resolved() { return (uint32_t)server_ip != 0; }

void resolve_server() {
    IPAddress ip;
    if (WiFi.hostByName(TB_HOST, ip) == 1 && (uint32_t)ip != 0) {
        server_ip = ip;
        Serial.printf("[mqtt] %s is %s\n", TB_HOST, server_ip.toString().c_str());
        return;
    }
    Serial.printf("[mqtt] could not resolve %s, next try in %lu s\n", TB_HOST,
                  (unsigned long)(retry_delay_ms / 1000));
    retry_delay_ms = retry_delay_ms * 2 > RETRY_MAX_MS ? RETRY_MAX_MS : retry_delay_ms * 2;
}

// --- Publishing -------------------------------------------------------------

bool publish_items(const TelemetryItem* items, size_t n) {
    if (n == 0) return true;
    JsonDocument doc;
    for (size_t i = 0; i < n; i++) doc[items[i].key] = items[i].value;
    serializeJson(doc, payload, sizeof(payload));
    return mqtt.publish(TOPIC_TELEMETRY, payload);
}

bool fresh(uint32_t rx_ms, uint32_t now, uint32_t max_age_ms) {
    return rx_ms != 0 && now - rx_ms <= max_age_ms;
}

// Three messages: BMS, inverter (with grid), cabinet. A group is published
// only with valid, recent data (arquitectura.md, principle 2).
void publish_telemetry(uint32_t now) {
    const SystemState& s = *state;
    const uint32_t period = (uint32_t)s.params.get(ParamId::TelemetryPeriodMs);
    const uint32_t bms_timeout = (uint32_t)s.params.get(ParamId::BmsTimeoutMs);
    TelemetryItem items[TELEMETRY_MAX_ITEMS];

    if (bms_data_fresh(s.bms, now, bms_timeout)) {
        publish_items(items, telemetry_bms(s.bms, items));
    }

    const InverterState& inv = s.inverter;
    if (device_ok(inv.health) && fresh(inv.ac_rx_ms, now, 2 * period)) {
        const bool with_grid = fresh(inv.grid_rx_ms, now, 2 * period);
        publish_items(items, telemetry_inverter(inv.status, inv.ac, inv.dc, inv.grid,
                                                with_grid, OPTIONAL_KEYS, items));
    }

    if (device_ok(s.env.health)) {
        publish_items(items, telemetry_env(s.env.temp_c, s.env.humidity_pct, items));
    }
}

// Client attributes that changed, in one message.
void publish_attributes(uint32_t now) {
    client_attributes_update(*state, now, fw_version, attributes);

    JsonDocument doc;
    bool any = false;
    for (size_t i = 0; i < CLIENT_ATTR_COUNT; i++) {
        const ClientAttr a = (ClientAttr)i;
        if (!attr_pending(attributes, a)) continue;
        const AttrValue& v = attributes.current[i];
        const char* key = client_attr_key(a);
        switch (v.type) {
            case AttrType::Bool: doc[key] = v.b; break;
            case AttrType::Number: doc[key] = v.n; break;
            case AttrType::Text: doc[key] = v.text; break;
            case AttrType::None: continue;
        }
        any = true;
    }
    if (!any) return;

    serializeJson(doc, payload, sizeof(payload));
    if (!mqtt.publish(TOPIC_ATTRIBUTES, payload)) return;  // retried next check
    for (size_t i = 0; i < CLIENT_ATTR_COUNT; i++) {
        if (attr_pending(attributes, (ClientAttr)i)) attr_mark_published(attributes, (ClientAttr)i);
    }
}

// --- Incoming messages ------------------------------------------------------

void handle_shared_attributes(JsonObject obj) {
    constexpr size_t MAX_ATTRS = PARAM_COUNT + 16;
    SharedAttribute attrs[MAX_ATTRS];
    char raw[MAX_ATTRS][24];
    size_t n = 0;

    for (JsonPair kv : obj) {
        if (n == MAX_ATTRS) break;
        JsonVariant v = kv.value();
        double value = NAN;
        if (v.is<double>()) {
            value = v.as<double>();
        } else if (v.is<const char*>()) {
            // Numbers saved as text from a dashboard.
            const char* text = v.as<const char*>();
            char* end = nullptr;
            const double parsed = strtod(text, &end);
            if (end != text && *end == '\0') value = parsed;
        }
        serializeJson(v, raw[n], sizeof(raw[n]));
        attrs[n] = {kv.key().c_str(), value, raw[n]};
        n++;
    }

    SystemState& s = *state;
    const Params before = s.params;
    char rejected[sizeof(s.cloud.config_rejected)];
    const size_t applied =
        shared_attributes_apply(s.params, attrs, n, rejected, sizeof(rejected));
    if (applied > 0) {
        params_save_changes(before, s.params);
        Serial.printf("[mqtt] %u shared attributes applied\n", (unsigned)applied);
    }
    // The last message decides: empty if nothing was rejected.
    strncpy(s.cloud.config_rejected, rejected, sizeof(s.cloud.config_rejected) - 1);
    if (rejected[0] != '\0') Serial.printf("[mqtt] rejected: %s\n", rejected);
}

void handle_rpc(const char* request_id, JsonDocument& request) {
    const char* method = request["method"] | "";
    JsonDocument response;
    if (strcmp(method, "reset_protection") == 0) {
        // The protections are added in stage 4.
        response["ok"] = false;
        response["error"] = "protections not implemented yet";
    } else {
        response["ok"] = false;
        response["error"] = "unknown method";
    }
    char topic[64];
    snprintf(topic, sizeof(topic), "%s%s", TOPIC_RPC_RESPONSE, request_id);
    char body[128];
    serializeJson(response, body, sizeof(body));
    mqtt.publish(topic, body);
    Serial.printf("[mqtt] rpc %s: %s\n", method, body);
}

void on_message(char* topic, uint8_t* data, unsigned int length) {
    JsonDocument doc;
    if (deserializeJson(doc, data, length)) {
        Serial.printf("[mqtt] invalid JSON on %s\n", topic);
        return;
    }
    if (strcmp(topic, TOPIC_ATTRIBUTES) == 0) {
        handle_shared_attributes(doc.as<JsonObject>());
    } else if (strncmp(topic, TOPIC_ATTR_RESPONSE, strlen(TOPIC_ATTR_RESPONSE)) == 0) {
        handle_shared_attributes(doc["shared"].as<JsonObject>());
    } else if (strncmp(topic, TOPIC_RPC_REQUEST, strlen(TOPIC_RPC_REQUEST)) == 0) {
        handle_rpc(topic + strlen(TOPIC_RPC_REQUEST), doc);
    }
}

// Asks ThingsBoard for every shared attribute of the parameter table.
void request_shared_attributes() {
    String keys;
    for (size_t i = 0; i < PARAM_COUNT; i++) {
        if (i > 0) keys += ',';
        keys += param_def((ParamId)i).key;
    }
    JsonDocument doc;
    doc["sharedKeys"] = keys;
    serializeJson(doc, payload, sizeof(payload));
    mqtt.publish(TOPIC_ATTR_REQUEST, payload);
}

// --- Connection -------------------------------------------------------------

void on_connected(uint32_t now) {
    SystemState& s = *state;
    s.cloud.connections++;
    retry_delay_ms = RETRY_FIRST_MS;
    Serial.println("[mqtt] connected");

    // Subscriptions are lost with the session: always made again.
    mqtt.subscribe(TOPIC_ATTRIBUTES);
    mqtt.subscribe("v1/devices/me/attributes/response/+");
    mqtt.subscribe("v1/devices/me/rpc/request/+");
    request_shared_attributes();

    attr_mark_all_unpublished(attributes);  // every client attribute goes out again
    last_attributes_ms = now - ATTRIBUTES_CHECK_MS;
    last_telemetry_ms = now;
}

// One blocking step per call: resolve the address or connect.
void try_connect(uint32_t now) {
    attempted = true;
    last_attempt_ms = now;
    if (!resolved()) {
        resolve_server();
        return;
    }
    char client_id[32];
    snprintf(client_id, sizeof(client_id), "2ndlife-%012llx", ESP.getEfuseMac());
    mqtt.setServer(server_ip, TB_PORT);
    if (mqtt.connect(client_id, TB_ACCESS_TOKEN, nullptr)) {
        failed_connections = 0;
        on_connected(millis());
        return;
    }
    Serial.printf("[mqtt] connection failed (state %d), next try in %lu s\n", mqtt.state(),
                  (unsigned long)(retry_delay_ms / 1000));
    retry_delay_ms = retry_delay_ms * 2 > RETRY_MAX_MS ? RETRY_MAX_MS : retry_delay_ms * 2;
    if (++failed_connections >= FAILURES_BEFORE_RESOLVING_AGAIN) {
        failed_connections = 0;
        server_ip = IPAddress((uint32_t)0);
    }
}

}  // namespace

void net_init(SystemState& s, const char* version) {
    state = &s;
    fw_version = version;

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    wifi_client.setTimeout(TCP_TIMEOUT_S);  // seconds in Arduino core 2
    mqtt.setBufferSize(MQTT_BUFFER_SIZE);
    mqtt.setSocketTimeout(MQTT_SOCKET_TIMEOUT_S);
    mqtt.setCallback(on_message);
}

bool net_connect_due(uint32_t now_ms) {
    if (mqtt.connected() || WiFi.status() != WL_CONNECTED) return false;
    return !attempted || now_ms - last_attempt_ms >= retry_delay_ms;
}

void net_loop(uint32_t now_ms) {
    SystemState& s = *state;

    if (mqtt.connected()) {
        mqtt.loop();  // incoming messages and keepalive
    }

    const bool connected = mqtt.connected();
    if (connected) s.cloud.connected_ms = now_ms;
    if (was_connected && !connected) {
        Serial.printf("[mqtt] connection lost (state %d)\n", mqtt.state());
    }
    was_connected = connected;
    s.cloud.connected = connected;

    if (!connected) {
        if (net_connect_due(now_ms)) try_connect(now_ms);
        return;
    }

    const uint32_t period = (uint32_t)s.params.get(ParamId::TelemetryPeriodMs);
    if (now_ms - last_telemetry_ms >= period) {
        last_telemetry_ms = now_ms;
        publish_telemetry(now_ms);
    }
    if (now_ms - last_attributes_ms >= ATTRIBUTES_CHECK_MS) {
        last_attributes_ms = now_ms;
        publish_attributes(now_ms);
    }
}
