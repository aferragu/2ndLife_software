// Bench test: ThingsBoard over MQTT, with fake data (docs/banco.md, 3).
// Needs only WiFi: no equipment connected. Publishes to the TEST device
// (TB_TEST_ACCESS_TOKEN) and saves parameters in a separate flash namespace,
// so the real device and the firmware's configuration are not touched.

#include <WiFi.h>
#include <math.h>

#include "../common.h"
#include "app/params_store.h"
#include "app/state.h"
#include "net/mqtt_client.h"

namespace {

SystemState state;
Params last_params;
uint32_t last_print_ms = 0;

// Values that change slowly, so that the charts in ThingsBoard move.
void fake_readings(uint32_t now) {
    const float t = now / 1000.0f;
    const float wave = sinf(t / 60.0f);

    BmsData& b = state.bms;
    b.voltage_v = 380 + 5 * wave;
    b.current_a = 20 * wave;
    b.soc_pct = 50 + 10 * wave;
    b.soh_pct = 98;
    b.cell_v_max = 3.32f + 0.02f * wave;
    b.cell_v_min = 3.30f + 0.02f * wave;
    b.temp_cell_max_c = 28 + 2 * wave;
    b.temp_cell_min_c = 25 + 2 * wave;
    b.max_charge_a = 100;
    b.max_discharge_a = 150;
    b.charge_cutoff_v = 420;
    b.discharge_cutoff_v = 330;
    for (int f = 0; f < BMS_FRAME_COUNT; f++) b.rx_ms[f] = now;
    b.received_mask = (1u << BMS_FRAME_COUNT) - 1;

    InverterState& inv = state.inverter;
    inv.health.ok_total = 1;
    inv.status.running = true;
    inv.status.grid_tied = true;
    inv.status_rx_ms = now;
    inv.grid_present = true;
    inv.ac.p_kw = 10 * wave;
    inv.ac.pf = 0.99f;
    inv.dc.p_kw = 10 * wave;
    inv.ac_rx_ms = now;
    inv.grid.freq_hz = 50;
    inv.grid.v_a = inv.grid.v_b = inv.grid.v_c = 230;
    inv.grid.p_kw = -30 - 5 * wave;
    inv.grid_rx_ms = now;
    strcpy(inv.version, "fake inverter (bench test)");

    state.env.health.ok_total = 1;
    state.env.temp_c = 24 + wave;
    state.env.humidity_pct = 55;
    state.env.rx_ms = now;
    state.gas.health.ok_total = 1;
}

// Shows each parameter that changed, as received from ThingsBoard.
void print_param_changes() {
    for (size_t i = 0; i < PARAM_COUNT; i++) {
        if (state.params.values[i] != last_params.values[i]) {
            Serial.printf("  parameter %s: %g -> %g\n", param_def((ParamId)i).key,
                          last_params.values[i], state.params.values[i]);
        }
    }
    last_params = state.params;
}

}  // namespace

void setup() {
    hil_banner("ThingsBoard (MQTT), fake data",
               "Check on the TEST device: the telemetry keys of telemetria.md and the client\n"
               "attributes appear; changing a shared attribute shows here as 'parameter ...';\n"
               "an out-of-range value appears in sys_config_rejected; the RPC reset_protection\n"
               "gets an answer. Unplug the router's internet: the loop must keep running.");
    params_load(state.params);
    last_params = state.params;
    net_init(state, "bench-test");
}

void loop() {
    const uint32_t start = millis();
    fake_readings(start);
    net_loop(start);
    print_param_changes();

    const uint32_t elapsed = millis() - start;
    if (elapsed > state.loop.max_ms) state.loop.max_ms = elapsed;

    if (start - last_print_ms >= 5000) {
        last_print_ms = start;
        Serial.printf("[%lu s] WiFi %s, MQTT %s, connections %lu, longest pass %lu ms\n",
                      (unsigned long)(start / 1000),
                      WiFi.status() == WL_CONNECTED ? "up" : "down",
                      state.cloud.connected ? "connected" : "DISCONNECTED",
                      (unsigned long)state.cloud.connections, (unsigned long)state.loop.max_ms);
        state.loop.max_ms = 0;
    }
}
