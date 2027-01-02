#include "net/mqtt_client.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "app/client_attributes.h"
#include "app/control.h"
#include "app/event_log.h"
#include "app/events.h"
#include "app/inverter_writes.h"
#include "app/params_store.h"
#include "app/shared_attributes.h"
#include "credentials.h"
#include "logic/attribute_table.h"
#include "logic/telemetry_map.h"
#include "net/dns_async.h"

// Device token. The bench test (test/hil/mqtt) builds with
// -D MQTT_TOKEN=TB_TEST_ACCESS_TOKEN, so that its fake data goes to a test
// device and not to the real one.
#ifndef MQTT_TOKEN
#define MQTT_TOKEN TB_ACCESS_TOKEN
#endif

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

// Each attempt resolves the server name again (without blocking) and
// connects to the fresh address.
constexpr uint32_t RETRY_FIRST_MS = 5000;   // then 10, 20, 30, 30, ... s
constexpr uint32_t RETRY_MAX_MS = 30000;
constexpr uint32_t DNS_TIMEOUT_MS = 5000;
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
uint32_t lost_ms = 0;  // when the connection was lost, for the reconnection event

// One event message per pass. ThingsBoard stamps each one with its arrival
// time in ms, and two with the same key and the same time are one data point:
// the second overwrites the first. Passes are a few ms apart, so one per pass
// gives each event its own time (on 1/1, four sent together after a boot lost
// the boot event). A full queue (16) still empties in well under a second.
constexpr size_t EVENTS_PER_PASS = 1;

// RPC reboot: the restart waits so the response reaches ThingsBoard first.
constexpr uint32_t REBOOT_DELAY_MS = 1000;
bool reboot_pending = false;
uint32_t reboot_requested_ms = 0;

// Outgoing payloads. A single buffer: there is one loop and the publishing
// functions never run nested.
char payload[MQTT_BUFFER_SIZE];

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

// Four messages: BMS, inverter (with grid), cabinet, control outputs. A
// group is published only with valid, recent data (arquitectura.md,
// principle 2).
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

    // The limits of the last control cycle, the same ones the inverter
    // writes use (stale outputs are not written either).
    if (inverter_outputs_fresh(s, now)) {
        publish_items(items, telemetry_control(s.control.outputs, items));
    }
}

// Queued events (app/events.h), one message each: {"sys_event": "..."}.
// ThingsBoard puts the time of arrival; one that waited says how long ago
// it happened. An event leaves the queue only once published.
void publish_events(uint32_t now) {
    EventQueue& q = state->events;
    char text[EVENT_TEXT_LEN + 24];
    if (q.lost > 0) {
        snprintf(text, sizeof(text), "events: %lu lost (queue full)", (unsigned long)q.lost);
        JsonDocument doc;
        doc["sys_event"] = text;
        serializeJson(doc, payload, sizeof(payload));
        if (!mqtt.publish(TOPIC_TELEMETRY, payload)) return;
        q.lost = 0;
        return;  // the events go from the next pass on, each with its own time
    }
    for (size_t i = 0; i < EVENTS_PER_PASS; i++) {
        const Event* e = event_queue_front(q);
        if (e == nullptr) return;
        event_format(*e, now, text, sizeof(text));
        JsonDocument doc;
        doc["sys_event"] = text;
        serializeJson(doc, payload, sizeof(payload));
        if (!mqtt.publish(TOPIC_TELEMETRY, payload)) return;
        event_queue_pop(q);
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
    // The control leaves safe mode only with the configuration from
    // ThingsBoard: a message (response or update) that includes grid_import_kw
    // (estados.md, 2.1).
    if (!obj["grid_import_kw"].isNull()) state->cloud.config_messages++;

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
        // One line per parameter that changed; values resent unchanged (all of
        // them on every connection) are not logged.
        for (size_t i = 0; i < PARAM_COUNT; i++) {
            if (before.values[i] == s.params.values[i]) continue;
            const ParamDef& d = param_def((ParamId)i);
            Serial.printf("[params] %s: %g -> %g\n", d.key, (double)before.values[i],
                          (double)s.params.values[i]);
            // charge_current_a comes from the R5 ramp with every BMS message:
            // in the telemetry (inv_charge_limit_a), not in the events.
            if ((ParamId)i != ParamId::ChargeCurrentA) {
                event_log("param %s: %g -> %g", d.key, (double)before.values[i],
                          (double)s.params.values[i]);
            }
        }
    }
    // The last message decides: empty if nothing was rejected.
    strncpy(s.cloud.config_rejected, rejected, sizeof(s.cloud.config_rejected) - 1);
    if (rejected[0] != '\0') {
        Serial.printf("[mqtt] rejected: %s\n", rejected);
        event_log("param rejected: %s", rejected);
    }
}

void handle_rpc(const char* request_id, JsonDocument& request) {
    const char* method = request["method"] | "";
    JsonDocument response;
    if (strcmp(method, "reset_protection") == 0) {
        const char* target = request["params"]["target"] | "";
        const ResetResult r = control_reset(*state, target);
        response["ok"] = r == ResetResult::Done;
        response["result"] = reset_result_text(r);
    } else if (strcmp(method, "reboot") == 0) {
        reboot_pending = true;
        reboot_requested_ms = millis();
        response["ok"] = true;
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
    event_log("rpc %s: %s", method, body);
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
    if (s.cloud.connections > 1) {
        event_log("mqtt reconnected after %lu s", (unsigned long)((now - lost_ms) / 1000));
    }

    // Subscriptions are lost with the session: always made again.
    mqtt.subscribe(TOPIC_ATTRIBUTES);
    mqtt.subscribe("v1/devices/me/attributes/response/+");
    mqtt.subscribe("v1/devices/me/rpc/request/+");
    request_shared_attributes();

    attr_mark_all_unpublished(attributes);  // every client attribute goes out again
    last_attributes_ms = now - ATTRIBUTES_CHECK_MS;
    last_telemetry_ms = now;
}

void schedule_retry(const char* why) {
    Serial.printf("[mqtt] %s, next try in %lu s\n", why, (unsigned long)(retry_delay_ms / 1000));
    retry_delay_ms = retry_delay_ms * 2 > RETRY_MAX_MS ? RETRY_MAX_MS : retry_delay_ms * 2;
}

// Connects to the address just resolved. Blocks up to about 4 s.
void connect_to(uint32_t ip) {
    char client_id[32];
    snprintf(client_id, sizeof(client_id), "2ndlife-%012llx", ESP.getEfuseMac());
    mqtt.setServer(IPAddress(ip), TB_PORT);
    if (mqtt.connect(client_id, MQTT_TOKEN, nullptr)) {
        on_connected(millis());
        return;
    }
    char why[48];
    snprintf(why, sizeof(why), "connection failed (state %d)", mqtt.state());
    schedule_retry(why);
}

bool attempt_due(uint32_t now) {
    return !attempted || now - last_attempt_ms >= retry_delay_ms;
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

bool net_connect_due(uint32_t) {
    // The name is already resolved: the next net_loop() connects.
    return !mqtt.connected() && WiFi.status() == WL_CONNECTED &&
           dns_async_lookup().state == DnsState::Done;
}

void net_loop(uint32_t now_ms) {
    SystemState& s = *state;

    if (mqtt.connected()) {
        mqtt.loop();  // incoming messages and keepalive
    }

    // millis(), not now_ms: the request was stamped during this pass, after
    // now_ms, and the unsigned difference would wrap around.
    if (reboot_pending && millis() - reboot_requested_ms >= REBOOT_DELAY_MS) {
        Serial.println("[mqtt] reboot requested by RPC");
        Serial.flush();
        mqtt.disconnect();
        ESP.restart();
    }

    const bool connected = mqtt.connected();
    if (connected) s.cloud.connected_ms = now_ms;
    if (was_connected && !connected) {
        Serial.printf("[mqtt] connection lost (state %d)\n", mqtt.state());
        lost_ms = now_ms;
        event_log("mqtt connection lost (state %d)", mqtt.state());
    }
    was_connected = connected;
    s.cloud.connected = connected;

    if (!connected) {
        if (WiFi.status() != WL_CONNECTED) {
            dns_async_reset();
            return;
        }
        // One step per pass: start the lookup, wait for it, then connect.
        switch (dns_async_poll(now_ms, DNS_TIMEOUT_MS)) {
            case DnsState::Idle:
                if (attempt_due(now_ms)) {
                    attempted = true;
                    last_attempt_ms = now_ms;
                    dns_async_start(TB_HOST, now_ms);
                }
                break;
            case DnsState::InProgress:
                break;
            case DnsState::Done: {
                const uint32_t ip = dns_async_lookup().ip;
                dns_async_reset();
                connect_to(ip);
                break;
            }
            case DnsState::Failed:
                dns_async_reset();
                schedule_retry("could not resolve the server name");
                break;
        }
        return;
    }

    // millis(), not now_ms: an RPC of this pass already queued its event
    // after now_ms (same as the reboot check).
    publish_events(millis());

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
