#pragma once

// Machine C of docs/estados.md: the local protections of arquitectura.md,
// section 4.2. Each one triggers and releases on its own; the resolver only
// looks at which are active.

#include "logic/control_types.h"
#include "logic/machines.h"

// Hysteresis of the minimum SOC: discharge is blocked below soc_min_pct and
// released above soc_min_pct + this (10 % and 15 % by default; to be
// confirmed with Sebastián).
constexpr float SOC_MIN_RELEASE_MARGIN_PCT = 5;

struct Protections {
    // Shut the inverter down
    bool temp_critical = false;   // latch, reset by RPC
    bool gas = false;             // latch, reset by RPC
    bool soc_min_offgrid = false; // released when the grid comes back

    // Limit
    bool bms_invalid = true;      // until the first valid BMS data
    bool soc_min = false;

    // Warning only
    bool temp_high = false;
    bool dht_down = true;         // until the first DHT reading
    bool gas_sensor_down = true;  // until the first answer

    // True if a protection keeps the inverter off (inv_shutdown).
    bool shutdown() const { return temp_critical || gas || soc_min_offgrid; }
};

void protections_update(Protections& p, const ControlInputs& in, const ControlConfig& cfg,
                        GridState grid);

enum class ResetResult : uint8_t { Done, StillActive, NotLatched, UnknownTarget };

// Manual reset by RPC (reset_protection). `target` is "thermal" or "gas".
// Rejected while the condition is still present: temperature not known or
// not below cool_pot_c; gas detector not answering or not in normal status.
ResetResult protections_reset(Protections& p, const char* target, const ControlInputs& in,
                              const ControlConfig& cfg);

const char* reset_result_text(ResetResult r);
