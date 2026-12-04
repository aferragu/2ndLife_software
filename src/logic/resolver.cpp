#include "logic/resolver.h"

namespace {

float min2(float a, float b) { return a < b ? a : b; }

}  // namespace

ControlOutputs resolve(const ControlInputs& in, const ControlConfig& cfg, CloudMode cloud,
                       GridState grid, ThermalState thermal, const Protections& p) {
    ControlOutputs out;

    // Inverter on/off
    out.inverter_on = !p.shutdown();

    // Grid setpoint (353): limit_power is what may be taken from the grid.
    if (grid == GridState::Island) {
        out.grid_setpoint_kw = 0;
    } else if (cloud != CloudMode::Connected) {
        out.grid_setpoint_kw = -cfg.safe_limit_power_kw;
    } else {
        out.grid_setpoint_kw = -cfg.limit_power_kw;
    }

    // Charge current (764)
    out.max_charge_a = p.bms_invalid ? 0 : min2(cfg.charge_current_a, in.bms_max_charge_a);

    // Discharge current (763)
    if (p.bms_invalid || p.soc_min) {
        out.max_discharge_a = 0;
    } else {
        out.max_discharge_a = min2(cfg.inv_max_discharge_a, in.bms_max_discharge_a);
        if (grid == GridState::Island) {
            // Local limit in island, even if the charger does not slow down
            // in time or there is no internet (arquitectura.md, 4.2).
            const float offgrid_a = in.bms_voltage_v > 0
                                        ? cfg.safe_limit_power_offgrid_kw * 1000 / in.bms_voltage_v
                                        : 0;
            out.max_discharge_a = min2(out.max_discharge_a, offgrid_a);
        }
    }

    // BMS -> inverter pass-through (6000s): BMS values, or currents at 0.
    out.bms_passthrough_valid = !p.bms_invalid;

    // Fans
    if (p.gas || p.temp_critical || p.dht_down) {
        out.fans_on = true;
    } else {
        out.fans_on = thermal == ThermalState::Cooling;
    }
    return out;
}
