#pragma once

// Control cycle (docs/estados.md): once per second, builds the inputs from
// the system state, updates the machines and protections, and resolves the
// outputs. Pure code, tested on the host with scenarios.

#include <stdint.h>

#include "logic/control_types.h"
#include "logic/machines.h"
#include "logic/protections.h"
#include "logic/resolver.h"

struct SystemState;

struct ControlState {
    bool started = false;  // false until the first cycle
    bool bms_seen_valid = false;  // the BMS data was valid at least once
    CloudMachine cloud;
    GridMachine grid;
    ThermalMachine thermal;
    BatteryState battery = BatteryState::Offline;
    Protections protections;
    ControlOutputs outputs;
    ControlInputs inputs;  // of the last cycle (for the RPC)
    ControlConfig config;  // of the last cycle
};

ControlConfig control_config(const SystemState& s);
ControlInputs control_inputs(const SystemState& s, uint32_t now_ms);

// One control cycle.
void control_tick(SystemState& s, uint32_t now_ms);

// RPC reset_protection, against the readings of the last cycle.
ResetResult control_reset(SystemState& s, const char* target);
