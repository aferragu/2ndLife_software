// 2ndLife firmware — see docs/firmware.md.
//
// The loop of section 2: the BMS (CAN), the inverter and the gas detector
// (Modbus: one read or write per pass), the DHT, the watchdog, ThingsBoard,
// and the control cycle (machines, protections and resolver,
// docs/estados.md), whose outputs are written to the inverter and the fans.
// The display shows the state in rotating pages, and a summary is printed to
// serial every 10 s.
//
// Built with -D INVERTER_READ_ONLY (environment esp32_readonly), nothing is
// written to the inverter: the outputs are only computed and shown.

#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <esp_task_wdt.h>

#include "app/client_attributes.h"
#include "app/control.h"
#include "app/event_log.h"
#include "app/events.h"
#include "app/display_pages.h"
#include "app/inverter_writes.h"
#include "app/modbus_agenda.h"
#include "app/params_store.h"
#include "app/readings.h"
#include "app/state.h"
#include "drivers/can_mcp2515.h"
#include "drivers/display.h"
#include "drivers/dht_io.h"
#include "drivers/modbus_io.h"
#include "net/mqtt_client.h"
#include "pins.h"

#ifdef INVERTER_READ_ONLY
constexpr bool INVERTER_WRITES = false;
#else
constexpr bool INVERTER_WRITES = true;
#endif

// Set by scripts/version.py from git (tag or commit).
#ifndef FW_VERSION
#define FW_VERSION "unknown"
#endif

namespace {

// A pass longer than this restarts the ESP32. The longest normal pass is
// about 4 s (a connection attempt to ThingsBoard, or a Modbus timeout).
// Watchdog plus restart stay below the inverter EMS timeout (30 s), so a
// restart does not stop the inverter.
constexpr uint32_t WATCHDOG_TIMEOUT_S = 10;

constexpr uint32_t CONTROL_PERIOD_MS = 1000;
constexpr uint32_t DHT_PERIOD_MS = 3000;
constexpr uint32_t REPORT_PERIOD_MS = 10000;
constexpr uint32_t DISPLAY_PERIOD_MS = 1000;  // the page is built again
constexpr uint8_t VERSION_ATTEMPTS = 3;  // inverter version read, then given up

SystemState state;
ModbusAgenda agenda;
WriteTable writes;
uint32_t last_control_ms = 0;
uint32_t last_dht_ms = 0;
uint32_t last_report_ms = 0;
EventSnapshot last_snapshot;
bool have_snapshot = false;
// CAN reconfigurations: one event per silence, not one every 10 s.
uint32_t can_frames_seen = 0;
bool can_silence_logged = false;
uint32_t last_display_ms = 0;
bool display_built = false;
DisplayRotation display_rotation;
DisplayPage display_page;

// Loop watchdog: the Arduino core feeds it between passes of loop().
// esp_task_wdt_init() with (timeout, panic) is the Arduino core 2 API, the
// one of the pinned platform (platformio.ini).
void start_watchdog() {
    esp_task_wdt_init(WATCHDOG_TIMEOUT_S, true);
    enableLoopWDT();
}

AgendaTimes agenda_times() {
    AgendaTimes t;
    t.inv_measurements_ms = (uint32_t)state.params.get(ParamId::TelemetryPeriodMs);
    return t;
}

// What events_detect() compares between control cycles (app/events.h).
EventSnapshot event_snapshot() {
    const ControlState& c = state.control;
    const InverterState& inv = state.inverter;
    EventSnapshot e;
    e.protections = c.protections;
    e.inv_up = device_ok(inv.health);
    e.inv_running = inv.status.running;
    e.inv_fault = inv.status.fault;
    e.inv_alarm = inv.status.alarm;
    e.grid = c.grid.state;
    e.fans_on = c.outputs.fans_on;
    e.inverter_on = c.outputs.inverter_on;
    return e;
}

// Age of a reading in seconds, or -1 if it never arrived.
float age_s(uint32_t rx_ms, uint32_t now) {
    return rx_ms == 0 ? -1.0f : (now - rx_ms) / 1000.0f;
}

void report(uint32_t now) {
    const BmsData& b = state.bms;
    const CanStats& c = can_stats();
    const InverterState& inv = state.inverter;
    const GasState& gas = state.gas;
    const EnvState& env = state.env;
    LoopStats& l = state.loop;

    Serial.printf("\n[report] uptime %lu s\n", (unsigned long)(now / 1000));
    Serial.printf("  loop: %lu passes, max %lu ms (since boot %lu ms)\n",
                  (unsigned long)l.passes, (unsigned long)l.max_ms,
                  (unsigned long)l.max_ever_ms);
    Serial.printf("  can: %s, frames %lu, ignored %lu, overflows %lu, requests %lu, "
                  "reinits %lu\n",
                  c.ready ? "ready" : "NOT READY", (unsigned long)c.frames,
                  (unsigned long)c.ignored, (unsigned long)c.overflows,
                  (unsigned long)c.requests, (unsigned long)c.reinits);
    Serial.printf("  bms: frames 0x%02X, age %.1f s, addr %u, %.1f V, %.1f A, SOC %.0f %%, "
                  "cell %.3f-%.3f V, %.1f-%.1f C, status %u, fault 0x%02X, "
                  "alarm 0x%04X, prot 0x%04X, forbid chg %d dis %d\n",
                  b.received_mask, age_s(b.rx_ms[BMS_FRAME_4210], now), b.address, b.voltage_v,
                  b.current_a, b.soc_pct, b.cell_v_min, b.cell_v_max,
                  b.temp_cell_min_c, b.temp_cell_max_c, (unsigned)b.status, b.fault,
                  b.alarm, b.protection, b.charge_forbidden, b.discharge_forbidden);
    Serial.printf("  inverter: %s (ok %lu, fail %lu), status age %.1f s, "
                  "run %d fault %d alarm %d standby %d off-grid %d, grid present %d\n",
                  inv.health.down ? "DOWN" : "up", (unsigned long)inv.health.ok_total,
                  (unsigned long)inv.health.fail_total, age_s(inv.status_rx_ms, now),
                  inv.status.running, inv.status.fault, inv.status.alarm,
                  inv.status.standby, inv.status.off_grid, inv.grid_present);
    Serial.printf("  inverter writes: ok %lu, failed %lu\n", (unsigned long)inv.writes_ok,
                  (unsigned long)inv.writes_failed);
    Serial.printf("  inverter measurements: age %.1f s, AC %.2f kW, DC %.2f kW %.1f V "
                  "%.1f A, grid %.2f kW\n",
                  age_s(inv.ac_rx_ms, now), inv.ac.p_kw, inv.dc.p_kw, inv.dc.v, inv.dc.a,
                  inv.grid.p_kw);
    Serial.printf("  gas: %s (ok %lu, fail %lu), age %.1f s, concentration %.2f, status %u\n",
                  gas.health.down ? "DOWN" : "up", (unsigned long)gas.health.ok_total,
                  (unsigned long)gas.health.fail_total, age_s(gas.rx_ms, now),
                  gas.data.concentration, (unsigned)gas.data.status);
    Serial.printf("  cloud: %s, WiFi %s, connections %lu\n",
                  state.cloud.connected ? "connected" : "DISCONNECTED",
                  WiFi.status() == WL_CONNECTED ? "up" : "down",
                  (unsigned long)state.cloud.connections);
    const ControlState& ctl = state.control;
    const Protections& p = ctl.protections;
    const ControlOutputs& o = ctl.outputs;
    static const char* const CLOUD[] = {"STARTUP", "CONNECTED", "NO_CLOUD"};
    static const char* const GRID[] = {"UNKNOWN", "ON_GRID", "ISLAND"};
    Serial.printf("  control: cloud %s (safe mode %d), grid %s, thermal %s, battery %s\n",
                  CLOUD[(int)ctl.cloud.state], cloud_safe_mode(ctl.cloud), GRID[(int)ctl.grid.state],
                  thermal_state_name(ctl.thermal.state), battery_state_name(ctl.battery));
    Serial.printf("  protections: temp high %d, temp critical %d, gas %d, soc min %d, "
                  "soc min island %d, bms invalid %d, dht down %d, gas sensor down %d\n",
                  p.temp_high, p.temp_critical, p.gas, p.soc_min, p.soc_min_offgrid,
                  p.bms_invalid, p.dht_down, p.gas_sensor_down);
    Serial.printf("  outputs%s: inverter %s, 353 = %.1f kW, 764 charge %.1f A, "
                  "763 discharge %.1f A, 6000s %s, fans %s\n",
                  INVERTER_WRITES ? "" : " (read-only build, not written)",
                  o.inverter_on ? "ON (650)" : "OFF (651)", o.grid_setpoint_kw, o.max_charge_a,
                  o.max_discharge_a, o.bms_passthrough_valid ? "BMS values" : "currents 0",
                  o.fans_on ? "ON" : "OFF");
    Serial.printf("  dht: %s, age %.1f s, %.1f C, %.0f %%\n",
                  env.health.down ? "DOWN" : "up", age_s(env.rx_ms, now), env.temp_c,
                  env.humidity_pct);

    l.passes = 0;
    l.max_ms = 0;
}

}  // namespace

void setup() {
    // Fans off from the start; the first control cycle (first pass of the loop)
    // turns them on if needed. Relay and fans share the supply of the board:
    // switching them on while WiFi starts can reset the board (bench, 9 Dec).
    pinMode(pins::FAN_RELAY, OUTPUT);
    digitalWrite(pins::FAN_RELAY, LOW);

    Serial.begin(115200);
    delay(200);
    Serial.printf("\n[boot] 2ndLife firmware %s%s\n", FW_VERSION,
                  INVERTER_WRITES ? "" : " (read-only: no writes to the inverter)");
    state.reset_reason = reset_reason_text();
    event_log_init(&state.events);
    event_log("boot: reset %s, fw %s", state.reset_reason, FW_VERSION);

    const size_t loaded = params_load(state.params);
    Serial.printf("[params] %u values loaded from flash, the rest are defaults\n",
                  (unsigned)loaded);

    SPI.begin(pins::SPI_SCK, pins::SPI_MISO, pins::SPI_MOSI);
    display_init();
    const bool can_ok = can_init(millis());
    Serial.printf("[can] MCP2515 %s\n", can_ok ? "ready" : "NOT ANSWERING");
    modbus_init();
    inverter_writes_init(writes);
    dht_init();
    net_init(state, FW_VERSION);

    start_watchdog();
    Serial.println("[boot] ready");
}

void loop() {
    const uint32_t start = millis();

    // 1. CAN: drain the controller, without waiting.
    can_poll(start, state.bms);
    if (can_stats().frames != can_frames_seen) {
        can_frames_seen = can_stats().frames;
        can_silence_logged = false;
    }
    if (can_stats().reinits != state.can_reinits) {
        state.can_reinits = can_stats().reinits;
        if (!can_silence_logged) {
            can_silence_logged = true;
            event_log("can: no frames for 10 s, MCP2515 reconfigured, %s "
                      "(retried every 10 s while silent)",
                      can_stats().ready ? "ready" : "NOT ANSWERING");
        }
    }

    // 2. Control, once per second: fans now, inverter writes through the
    // Modbus pass.
    if (start - last_control_ms >= CONTROL_PERIOD_MS) {
        last_control_ms = start;
        control_tick(state, start);
        inverter_writes_update(writes, state);
        digitalWrite(pins::FAN_RELAY, state.control.outputs.fans_on ? HIGH : LOW);
        const EventSnapshot snapshot = event_snapshot();
        if (have_snapshot) {
            events_detect(last_snapshot, snapshot, event_log_text);
            // Why: the fault and grid bits (50-55) once, as an event.
            const bool to_island = snapshot.grid == GridState::Island &&
                                   last_snapshot.grid != GridState::Island;
            const bool fault_on = snapshot.inv_up && last_snapshot.inv_up &&
                                  snapshot.inv_fault && !last_snapshot.inv_fault;
            if (to_island || fault_on) agenda_request(agenda, ModbusTask::InvFaults);
        }
        last_snapshot = snapshot;
        have_snapshot = true;
    }

    // 3. Modbus: at most one transaction, and none in a pass that tries to
    // connect to ThingsBoard (only one wait per pass).
    agenda_tick(agenda, start, agenda_times(), state.inverter.health.down,
                state.gas.health.down);
    InverterState& inv = state.inverter;
    if (inv.version[0] == '\0' && inv.version_attempts < VERSION_ATTEMPTS &&
        inv.health.ok_total > 0 && !inv.health.down) {
        agenda_request(agenda, ModbusTask::InvVersion);
    }
    // Grid connection settings, once; same attempts as the version. A
    // register the inverter rejects is given up after those attempts.
    if (inv.health.ok_total > 0 && !inv.health.down) {
        const InverterGridConfig& g = inv.grid_config;
        if (!g.delay_ok && inv.grid_config_attempts[0] < VERSION_ATTEMPTS) {
            agenda_request(agenda, ModbusTask::InvGridDelay);
        }
        if (!g.protection_ok && inv.grid_config_attempts[1] < VERSION_ATTEMPTS) {
            agenda_request(agenda, ModbusTask::InvGridProtection);
        }
        if (!g.limits_ok && inv.grid_config_attempts[2] < VERSION_ATTEMPTS) {
            agenda_request(agenda, ModbusTask::InvReconnectLimits);
        }
    }
    if (!net_connect_due(start)) {
        run_modbus_pass(state, agenda, writes, INVERTER_WRITES, millis());
    }

    // 4. DHT
    if (millis() - last_dht_ms >= DHT_PERIOD_MS) {
        last_dht_ms = millis();
        read_dht(state, last_dht_ms);
    }

    // 5. Network
    net_loop(millis());

    // 6. Display: the page once per second; at most one line drawn per pass.
    if (!display_built || millis() - last_display_ms >= DISPLAY_PERIOD_MS) {
        last_display_ms = millis();
        DisplayNet dnet;
        dnet.wifi_up = WiFi.status() == WL_CONNECTED;
        dnet.rssi_dbm = dnet.wifi_up ? WiFi.RSSI() : 0;
        const PageId page = display_select(display_rotation, state, last_display_ms);
        display_build(page, state, dnet, last_display_ms, display_page);
        display_built = true;
    }
    display_draw_step(display_page);

    const uint32_t now = millis();
    if (now - last_report_ms >= REPORT_PERIOD_MS) {
        last_report_ms = now;
        report(now);
    }

    const uint32_t elapsed = millis() - start;
    LoopStats& l = state.loop;
    l.passes++;
    if (elapsed > l.max_ms) l.max_ms = elapsed;
    if (elapsed > l.max_ever_ms) l.max_ever_ms = elapsed;
}
