#pragma once

// Resolver of docs/estados.md, section 3: the only place that decides the
// outputs, from the state of machines A to D. Each output has its rules in
// a fixed order; the first that applies wins.

#include "logic/control_types.h"
#include "logic/machines.h"
#include "logic/protections.h"

struct ControlOutputs {
    bool inverter_on = false;      // 650 (on) or 651 (off)
    float grid_setpoint_kw = 0;    // 353: negative = import from the grid
    float max_charge_a = 0;        // 764
    float max_discharge_a = 0;     // 763
    bool bms_passthrough_valid = false;  // 6000s: BMS values, or currents 0
    bool fans_on = true;
};

ControlOutputs resolve(const ControlInputs& in, const ControlConfig& cfg, CloudMode cloud,
                       GridState grid, ThermalState thermal, const Protections& p);
