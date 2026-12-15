#pragma once

// State machines A, B, D and E of docs/estados.md, section 2. Machine C
// (protections) is in logic/protections. Each one follows a single dimension
// of the system and changes state on its own.

#include <stdint.h>

#include "logic/control_types.h"

// --- A: connectivity with ThingsBoard (estados.md, 2.1) ---------------------

enum class CloudMode : uint8_t { Startup, Connected, NoCloud };

struct CloudMachine {
    CloudMode state = CloudMode::Startup;
    bool disconnected = false;         // MQTT down since disconnected_ms
    uint32_t disconnected_ms = 0;
    uint32_t messages_at_loss = 0;    // config_messages when NoCloud started
};

// Startup -> Connected: the shared attributes arrived (a response or an
// update that includes grid_import_kw). Connected -> NoCloud: MQTT down for more
// than cloud_timeout_ms. NoCloud -> Connected: reconnected and the attributes
// were received again (the request made at each connection).
void cloud_update(CloudMachine& m, const ControlInputs& in, const ControlConfig& cfg);

// Startup and NoCloud: sys_safe_mode.
bool cloud_safe_mode(const CloudMachine& m);

// --- B: grid (estados.md, 2.2) -------------------------------------------------

enum class GridState : uint8_t { Unknown, OnGrid, Island };

struct GridMachine {
    GridState state = GridState::Unknown;
    bool changing = false;      // the reading disagrees with the state...
    uint32_t changing_ms = 0;   // ...since this time
};

// Unknown while the inverter does not answer. A change of the grid reading
// must last offgrid_confirm_ms before the state follows (micro-outages).
void grid_update(GridMachine& m, const ControlInputs& in, const ControlConfig& cfg);

// --- D: thermal (estados.md, 2.4) ------------------------------------------------

enum class ThermalState : uint8_t { Monitor, Cooling };

struct ThermalMachine {
    ThermalState state = ThermalState::Monitor;
};

// Monitor -> Cooling above cool_on_c; Cooling -> Monitor below cool_off_c.
// Without a known temperature the state does not change.
void thermal_update(ThermalMachine& m, const ControlTemperature& t, const ControlConfig& cfg);

// --- E: battery state, observation only (estados.md, 2.5) ----------------------

enum class BatteryState : uint8_t { Offline, Standby, Charging, Discharging };

// Offline if the BMS data is invalid; otherwise by the current against
// bat_idle_current_a (positive = charging). The BMS status byte is not used:
// this BMS reports "sleep" whenever it is idle, with the contactors closed.
BatteryState battery_state(const ControlInputs& in, const ControlConfig& cfg);

// Texts of the client attributes (telemetria.md, 4).
const char* thermal_state_name(ThermalState s);
const char* battery_state_name(BatteryState s);
