#pragma once

// Everything the firmware modules share (docs/firmware.md, section 4).
// There is a single loop, so no locking is needed. Each module writes only
// its own section; times are millis() values of the last valid reading.
//
// Sections for the network, the state machines and the outputs are added in
// stages 3 and 4.

#include <stdint.h>

#include "app/params.h"
#include "logic/bms_parser.h"
#include "logic/device_health.h"
#include "logic/gas_parser.h"
#include "logic/inverter_parser.h"

struct InverterState {
    InverterStatus status;
    uint32_t status_rx_ms = 0;        // register 32
    bool grid_present = false;
    uint32_t condition_rx_ms = 0;     // register 52
    InverterAc ac;
    uint32_t ac_rx_ms = 0;
    InverterDc dc;
    uint32_t dc_rx_ms = 0;
    GridMeasurements grid;
    uint32_t grid_rx_ms = 0;
    DeviceHealth health;
};

struct GasState {
    GasData data;
    uint32_t rx_ms = 0;
    DeviceHealth health;
};

struct EnvState {
    float temp_c = 0;
    float humidity_pct = 0;
    uint32_t rx_ms = 0;
    DeviceHealth health;
};

struct LoopStats {
    uint32_t passes = 0;        // since the last report
    uint32_t max_ms = 0;        // longest pass since the last report
    uint32_t max_ever_ms = 0;   // longest pass since boot
};

struct SystemState {
    Params params;
    BmsData bms;
    InverterState inverter;
    GasState gas;
    EnvState env;
    LoopStats loop;
};
