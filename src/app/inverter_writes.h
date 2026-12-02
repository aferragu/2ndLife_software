#pragma once

// What the firmware writes to the inverter (docs/firmware.md, section 3, and
// ems_original.md): the register table and its desired values, from the
// parameters and the resolver's outputs. Pure code, tested on the host.

#include <stdint.h>

#include "logic/write_table.h"

struct SystemState;

// The configuration is written at boot, on change, and all again when the
// inverter answers after being down (it may have restarted): the inverter
// keeps it, so it is not refreshed. The original EMS rewrites it every cycle
// and 329/334/351 every 10 s (ems_original.md, section 8).
//
// The control outputs are refreshed even if they do not change: the
// inverter's own timeouts need them (BMS 10 s, EMS 30 s).
constexpr uint32_t WRITE_CONTROL_PERIOD_MS = 5000;

// Resolver outputs older than this are not written (firmware.md, section 3).
constexpr uint32_t WRITE_OUTPUTS_MAX_AGE_MS = 3000;

// Fills the table in priority order, which is also the start-up sequence:
// configuration, mode, battery block, current limits, setpoint, power on.
void inverter_writes_init(WriteTable& t);

// Sets the desired values from the parameters and the last control cycle.
void inverter_writes_update(WriteTable& t, const SystemState& s);

// The power entry (reg::POWER_ON) holds 1 for on and 0 for off; on the wire
// it is 650 = 1 or 651 = 1. Fills the register and value to send.
void inverter_write_wire(const WriteEntry& e, uint16_t* reg, uint16_t* value);

// True if the control outputs are recent enough to be written.
bool inverter_outputs_fresh(const SystemState& s, uint32_t now_ms);
