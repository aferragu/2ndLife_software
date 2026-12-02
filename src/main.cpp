// 2ndLife firmware — see docs/firmware.md.
//
// Stage 1: skeleton. Loads the parameters from flash and reports them.
// Drivers, network and control are added in the following stages.

#include <Arduino.h>

#include "app/params_store.h"
#include "app/state.h"

namespace {

SystemState state;

void print_params(const Params& p) {
    Serial.println("[params] current values:");
    for (size_t i = 0; i < PARAM_COUNT; i++) {
        Serial.printf("  %-28s %g\n", param_def((ParamId)i).key, p.values[i]);
    }
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.println("\n[boot] 2ndLife firmware v2 (stage 1)");

    const size_t loaded = params_load(state.params);
    Serial.printf("[params] %u values loaded from flash, the rest are defaults\n",
                  (unsigned)loaded);
    print_params(state.params);
}

void loop() {
    static uint32_t last_report_ms = 0;
    const uint32_t now = millis();
    if (now - last_report_ms >= 10000) {
        last_report_ms = now;
        Serial.printf("[loop] uptime %lu s\n", (unsigned long)(now / 1000));
    }
}
