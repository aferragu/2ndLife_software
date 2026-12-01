#pragma once

// Everything the firmware modules share (docs/firmware.md, section 4).
// There is a single loop, so no locking is needed. Each module writes only
// its own section; times are millis() values of the last valid reading.
//
// Sections for the state machines and outputs are added in stage 4.

#include <stdint.h>

#include "app/params.h"
#include "logic/bms_parser.h"
#include "logic/gas_parser.h"
#include "logic/inverter_parser.h"

struct InverterState {
    InverterStatus status;
    bool grid_present = false;
    uint32_t status_rx_ms = 0;    // registers 32 and 52
    InverterAc ac;
    InverterDc dc;
    GridMeasurements grid;
    uint32_t measurements_rx_ms = 0;
    uint8_t fail_count = 0;       // consecutive failed transactions
};

struct GasState {
    GasData data;
    uint32_t rx_ms = 0;
    uint8_t fail_count = 0;
};

struct EnvState {
    float temp_c = 0;
    float humidity_pct = 0;
    uint32_t rx_ms = 0;
    uint8_t fail_count = 0;
};

struct SystemState {
    Params params;
    BmsData bms;
    InverterState inverter;
    GasState gas;
    EnvState env;
};
