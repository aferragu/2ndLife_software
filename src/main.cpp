// 2ndLife firmware — see docs/firmware.md.
//
// Stage 2: reading. The loop of section 2 with the BMS (CAN), the inverter
// and the gas detector (Modbus agenda, reads only), the DHT and the watchdog.
// Nothing is written to the inverter yet. A summary of the state is printed
// to serial every 10 s.

#include <Arduino.h>
#include <SPI.h>
#include <esp_idf_version.h>
#include <esp_task_wdt.h>

#include "app/modbus_agenda.h"
#include "app/params_store.h"
#include "app/readings.h"
#include "app/state.h"
#include "drivers/can_mcp2515.h"
#include "drivers/dht_io.h"
#include "drivers/display.h"
#include "drivers/modbus_io.h"
#include "pins.h"

namespace {

// The worst pass is about 3 s (one Modbus timeout of 2 s plus the rest);
// a pass longer than this restarts the ESP32. A restart takes far less than
// the inverter EMS timeout (30 s), so it does not stop the inverter.
constexpr uint32_t WATCHDOG_TIMEOUT_S = 10;

constexpr uint32_t DHT_PERIOD_MS = 3000;
constexpr uint32_t REPORT_PERIOD_MS = 10000;

SystemState state;
ModbusAgenda agenda;
uint32_t last_dht_ms = 0;
uint32_t last_report_ms = 0;

// Loop watchdog: the Arduino core feeds it between passes of loop().
void start_watchdog() {
#if ESP_IDF_VERSION_MAJOR >= 5
    // Arduino core 3: the watchdog is already running; only its timeout
    // changes. Same idle task check as the core default (CPU 0).
    esp_task_wdt_config_t cfg;
    cfg.timeout_ms = WATCHDOG_TIMEOUT_S * 1000;
    cfg.idle_core_mask = 1 << 0;
    cfg.trigger_panic = true;
    esp_task_wdt_reconfigure(&cfg);
#else
    esp_task_wdt_init(WATCHDOG_TIMEOUT_S, true);
#endif
    enableLoopWDT();
}

AgendaTimes agenda_times() {
    AgendaTimes t;
    t.inv_measurements_ms = (uint32_t)state.params.get(ParamId::TelemetryPeriodMs);
    return t;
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
    Serial.printf("  can: %s, frames %lu, ignored %lu, overflows %lu, requests %lu\n",
                  c.ready ? "ready" : "NOT READY", (unsigned long)c.frames,
                  (unsigned long)c.ignored, (unsigned long)c.overflows,
                  (unsigned long)c.requests);
    Serial.printf("  bms: age %.1f s, addr %u, %.1f V, %.1f A, SOC %.0f %%, "
                  "cell %.3f-%.3f V, %.1f-%.1f C, status %u, fault 0x%02X, "
                  "alarm 0x%04X, prot 0x%04X, forbid chg %d dis %d\n",
                  age_s(b.rx_ms[BMS_FRAME_4210], now), b.address, b.voltage_v,
                  b.current_a, b.soc_pct, b.cell_v_min, b.cell_v_max,
                  b.temp_cell_min_c, b.temp_cell_max_c, (unsigned)b.status, b.fault,
                  b.alarm, b.protection, b.charge_forbidden, b.discharge_forbidden);
    Serial.printf("  inverter: %s (ok %lu, fail %lu), status age %.1f s, "
                  "run %d fault %d alarm %d standby %d off-grid %d, grid present %d\n",
                  inv.health.down ? "DOWN" : "up", (unsigned long)inv.health.ok_total,
                  (unsigned long)inv.health.fail_total, age_s(inv.status_rx_ms, now),
                  inv.status.running, inv.status.fault, inv.status.alarm,
                  inv.status.standby, inv.status.off_grid, inv.grid_present);
    Serial.printf("  inverter measurements: age %.1f s, AC %.2f kW, DC %.2f kW %.1f V "
                  "%.1f A, grid %.2f kW\n",
                  age_s(inv.ac_rx_ms, now), inv.ac.p_kw, inv.dc.p_kw, inv.dc.v, inv.dc.a,
                  inv.grid.p_kw);
    Serial.printf("  gas: %s (ok %lu, fail %lu), age %.1f s, concentration %.2f, status %u\n",
                  gas.health.down ? "DOWN" : "up", (unsigned long)gas.health.ok_total,
                  (unsigned long)gas.health.fail_total, age_s(gas.rx_ms, now),
                  gas.data.concentration, (unsigned)gas.data.status);
    Serial.printf("  dht: %s, age %.1f s, %.1f C, %.0f %%\n",
                  env.health.down ? "DOWN" : "up", age_s(env.rx_ms, now), env.temp_c,
                  env.humidity_pct);

    l.passes = 0;
    l.max_ms = 0;
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.println("\n[boot] 2ndLife firmware v2 (stage 2: reading)");

    const size_t loaded = params_load(state.params);
    Serial.printf("[params] %u values loaded from flash, the rest are defaults\n",
                  (unsigned)loaded);

    // Fans on until the control takes over (stage 4): with no decision
    // made yet, cooling is the safe side (estados.md, resolver).
    pinMode(pins::FAN_RELAY, OUTPUT);
    digitalWrite(pins::FAN_RELAY, HIGH);

    SPI.begin(pins::SPI_SCK, pins::SPI_MISO, pins::SPI_MOSI);
    display_init();
    const bool can_ok = can_init(millis());
    Serial.printf("[can] MCP2515 %s\n", can_ok ? "ready" : "NOT ANSWERING");
    modbus_init();
    dht_init();

    start_watchdog();
    Serial.println("[boot] ready");
}

void loop() {
    const uint32_t start = millis();

    // 1. CAN: drain the controller, without waiting.
    can_poll(start, state.bms);

    // 2. Control: stage 4.

    // 3. Modbus: at most one transaction.
    agenda_tick(agenda, start, agenda_times(), state.inverter.health.down,
                state.gas.health.down);
    run_modbus_task(agenda_next(agenda), state, millis());

    // 4. DHT
    if (millis() - last_dht_ms >= DHT_PERIOD_MS) {
        last_dht_ms = millis();
        read_dht(state, last_dht_ms);
    }

    // 5. Network: stage 3. 6. Display: stage 6.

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
