#pragma once

// Everything the firmware modules share (docs/firmware.md, section 4).
// There is a single loop, so no locking is needed. Each module writes only
// its own section; times are millis() values of the last valid reading.
//
// The control section (machines, protections, outputs) is written only by
// app/control.

#include <stdint.h>

#include "app/control.h"
#include "app/events.h"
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
    char version[96] = {};            // inv_fw_version; empty until read
    uint8_t version_attempts = 0;     // the read is given up after a few
    uint16_t faults[6] = {};          // registers 50-55, last read on request
    uint32_t faults_rx_ms = 0;
    InverterGridConfig grid_config;   // inv_grid_* attributes; read once
    uint8_t grid_config_attempts[3] = {};  // 786, 790-791, 890-893
    bool was_down = false;            // to notice when it answers again
    uint32_t writes_ok = 0;
    uint32_t writes_failed = 0;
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

struct CloudState {
    bool connected = false;           // MQTT session with ThingsBoard
    uint32_t connected_ms = 0;        // last time it was seen connected
    uint32_t connections = 0;         // successful connections since boot
    uint32_t config_messages = 0;     // shared attribute messages with grid_import_kw
    char config_rejected[128] = {};   // sys_config_rejected; empty if none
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
    CloudState cloud;
    ControlState control;
    LoopStats loop;
    uint32_t can_reinits = 0;  // MCP2515 reconfigurations (drivers/can_mcp2515)
    const char* reset_reason = "";  // sys_reset_reason (app/event_log)
    EventQueue events;              // sys_event, until published
};
