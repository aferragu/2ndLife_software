#include "app/control.h"

#include "app/client_attributes.h"
#include "app/state.h"

ControlConfig control_config(const SystemState& s) {
    const Params& p = s.params;
    ControlConfig c;
    c.limit_power_kw = p.get(ParamId::LimitPower);
    c.safe_limit_power_kw = p.get(ParamId::SafeLimitPower);
    c.safe_limit_power_offgrid_kw = p.get(ParamId::SafeLimitPowerOffgrid);
    c.charge_current_a = p.get(ParamId::ChargeCurrentA);
    c.inv_max_discharge_a = p.get(ParamId::InvMaxDischargeA);
    c.soc_min_pct = p.get(ParamId::SocMinPct);
    c.soc_min_offgrid_pct = p.get(ParamId::SocMinOffgridPct);
    c.cool_on_c = p.get(ParamId::CoolOnC);
    c.cool_off_c = p.get(ParamId::CoolOffC);
    c.cool_pot_c = p.get(ParamId::CoolPotC);
    c.cool_critical_c = p.get(ParamId::CoolCriticalC);
    c.bat_idle_current_a = p.get(ParamId::BatIdleCurrentA);
    c.cloud_timeout_ms = (uint32_t)p.get(ParamId::CloudTimeoutMs);
    c.offgrid_confirm_ms = (uint32_t)p.get(ParamId::OffgridConfirmMs);
    return c;
}

ControlInputs control_inputs(const SystemState& s, uint32_t now_ms) {
    ControlInputs in;
    in.now_ms = now_ms;

    in.mqtt_connected = s.cloud.connected;
    in.config_messages = s.cloud.config_messages;

    in.inverter_ok = device_ok(s.inverter.health) && s.inverter.condition_rx_ms != 0;
    in.grid_present = s.inverter.grid_present;

    const BmsData& b = s.bms;
    in.bms_valid = bms_data_fresh(b, now_ms, (uint32_t)s.params.get(ParamId::BmsTimeoutMs));
    in.bms_sleep = b.status == BmsStatus::Sleep;
    in.bms_soc_pct = b.soc_pct;
    in.bms_voltage_v = b.voltage_v;
    in.bms_current_a = b.current_a;
    in.bms_max_charge_a = b.max_charge_a;
    in.bms_max_discharge_a = b.max_discharge_a;
    in.bms_temp_cell_max_c = b.temp_cell_max_c;

    in.env_ok = device_ok(s.env.health);
    in.env_temp_c = s.env.temp_c;

    in.gas_ok = device_ok(s.gas.health);
    in.gas_status = s.gas.data.status;
    return in;
}

void control_tick(SystemState& s, uint32_t now_ms) {
    ControlState& c = s.control;
    c.config = control_config(s);
    c.inputs = control_inputs(s, now_ms);

    cloud_update(c.cloud, c.inputs, c.config);
    grid_update(c.grid, c.inputs, c.config);
    thermal_update(c.thermal, control_temperature(c.inputs), c.config);
    protections_update(c.protections, c.inputs, c.config, c.grid.state);
    c.battery = battery_state(c.inputs, c.config);

    c.outputs = resolve(c.inputs, c.config, c.cloud.state, c.grid.state, c.thermal.state,
                        c.protections);
    if (c.inputs.bms_valid) c.bms_seen_valid = true;
    c.started = true;
}

ResetResult control_reset(SystemState& s, const char* target) {
    ControlState& c = s.control;
    const ResetResult r = protections_reset(c.protections, target, c.inputs, c.config);
    if (r == ResetResult::Done) {
        // Outputs follow at once, without waiting for the next cycle.
        c.outputs = resolve(c.inputs, c.config, c.cloud.state, c.grid.state, c.thermal.state,
                            c.protections);
    }
    return r;
}
