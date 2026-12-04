#pragma once

// Inputs and configuration of the control (docs/estados.md). Pure code: the
// application builds these from the system state and the parameters once per
// control cycle (1 s), and the machines, protections and resolver only see
// these structs.

#include <stdint.h>

#include "logic/gas_parser.h"

// Parameters used by the control (telemetria.md, section 5).
struct ControlConfig {
    float limit_power_kw = 0;
    float safe_limit_power_kw = 0;
    float safe_limit_power_offgrid_kw = 0;
    float charge_current_a = 0;
    float inv_max_discharge_a = 0;
    float soc_min_pct = 0;
    float soc_min_offgrid_pct = 0;
    float cool_on_c = 0;
    float cool_off_c = 0;
    float cool_pot_c = 0;
    float cool_critical_c = 0;
    float bat_idle_current_a = 0;
    uint32_t cloud_timeout_ms = 0;
    uint32_t offgrid_confirm_ms = 0;
};

// Snapshot of the readings at one control cycle. Each "ok"/"valid" flag
// already accounts for age (arquitectura.md, 4.1, principle 2).
struct ControlInputs {
    uint32_t now_ms = 0;

    // ThingsBoard
    bool mqtt_connected = false;
    uint32_t config_messages = 0;  // shared attribute messages with limit_power since boot

    // Inverter
    bool inverter_ok = false;  // answering (not down)
    bool grid_present = false; // register 52, bit 13

    // BMS
    bool bms_valid = false;  // every frame recent (bms_data_fresh)
    bool bms_sleep = false;
    float bms_soc_pct = 0;
    float bms_voltage_v = 0;
    float bms_current_a = 0;  // positive = charging
    float bms_max_charge_a = 0;
    float bms_max_discharge_a = 0;
    float bms_temp_cell_max_c = 0;

    // Cabinet
    bool env_ok = false;  // DHT answering
    float env_temp_c = 0;

    // Gas detector
    bool gas_ok = false;  // answering
    GasAlarmStatus gas_status = GasAlarmStatus::Unknown;
};

// Temperature for the thermal control and protections (arquitectura.md,
// 4.3): the highest of the cabinet and the hottest cell, using only the
// sources that are valid. `known` is false if neither is.
struct ControlTemperature {
    bool known = false;
    float c = 0;
};

ControlTemperature control_temperature(const ControlInputs& in);
