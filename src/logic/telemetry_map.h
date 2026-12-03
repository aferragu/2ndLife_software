#pragma once

// Telemetry keys of docs/telemetria.md, section 3.
// Pure code: fills key/value lists that the network layer serializes.
//
// Optional keys (telemetria.md, column "Opcional") are included only when
// `optional` is true; they count against the data point budget (section 7).

#include <stddef.h>
#include <stdint.h>

#include "logic/bms_parser.h"
#include "logic/inverter_parser.h"
#include "logic/resolver.h"

struct TelemetryItem {
    const char* key;
    float value;
};

// Largest group: inverter and grid with every optional key.
constexpr size_t TELEMETRY_MAX_ITEMS = 32;

// 3.1, 13 keys.
size_t telemetry_bms(const BmsData& b, TelemetryItem* out);

// 3.2 and 3.3: 5 keys (18 with the optional ones), plus 8 grid keys when
// `with_grid` (the grid block may be older or missing).
size_t telemetry_inverter(const InverterStatus& st, const InverterAc& ac,
                          const InverterDc& dc, const GridMeasurements& grid,
                          bool with_grid, bool optional, TelemetryItem* out);

// 3.4, 2 keys.
size_t telemetry_env(float temp_c, float humidity_pct, TelemetryItem* out);

// 3.5, 2 keys: the charge and discharge current limits the ESP32 writes to
// the inverter (764, 763). ThingsBoard uses the discharge limit to compute
// how much the charger can take (thingsboard.md, R3).
size_t telemetry_control(const ControlOutputs& o, TelemetryItem* out);
