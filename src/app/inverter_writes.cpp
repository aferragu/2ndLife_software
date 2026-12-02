#include "app/inverter_writes.h"

#include <math.h>

#include "app/state.h"
#include "logic/inverter_registers.h"

namespace {

int32_t raw(float value, float scale) { return (int32_t)lroundf(value / scale); }

}  // namespace

void inverter_writes_init(WriteTable& t) {
    t = WriteTable();
    // Configuration: what the original EMS writes every cycle.
    write_add(t, reg::THREE_PHASE_MODE, WriteGroup::Config, WRITE_CONFIG_PERIOD_MS);
    write_add(t, reg::PV_SWITCH, WriteGroup::Config, WRITE_CONFIG_PERIOD_MS);
    write_add(t, reg::LEAKAGE_DETECT, WriteGroup::Config, WRITE_CONFIG_PERIOD_MS);
    write_add(t, reg::DCDC_SWITCH, WriteGroup::Config, WRITE_CONFIG_PERIOD_MS);
    write_add(t, reg::FEATURE_FLAGS, WriteGroup::Config, WRITE_CONFIG_PERIOD_MS);
    // Mode: what the original EMS writes every 10 s, plus the settings it
    // does not write and the firmware must (timeouts, dispatch mode, and the
    // automatic switch to island, which stays in the inverter if v1 left it
    // disabled).
    write_add(t, reg::BMS_MASTER_SLAVE, WriteGroup::Mode, WRITE_MODE_PERIOD_MS);
    write_add(t, reg::BMS_POWER_SCHEDULING, WriteGroup::Mode, WRITE_MODE_PERIOD_MS);
    write_add(t, reg::OFFGRID_POWER_REG, WriteGroup::Mode, WRITE_MODE_PERIOD_MS);
    write_add(t, reg::GRID_DISPATCH_MODE, WriteGroup::Mode, WRITE_MODE_PERIOD_MS);
    write_add(t, reg::AUTO_OFFGRID_DISABLE, WriteGroup::Mode, WRITE_MODE_PERIOD_MS);
    write_add(t, reg::BMS_TIMEOUT, WriteGroup::Mode, WRITE_MODE_PERIOD_MS);
    write_add(t, reg::EMS_TIMEOUT, WriteGroup::Mode, WRITE_MODE_PERIOD_MS);
    write_add(t, reg::EMS_TIMEOUT_ACTION, WriteGroup::Mode, WRITE_MODE_PERIOD_MS);
    // Battery block. The original EMS writes only 6003, 6005 and 6006; the
    // rest of the block (6000-6010) is written too, as a test of a more
    // complete hand-over: if the inverter misbehaves, these go first
    // (ems_original.md, section 8).
    write_add(t, reg::BMS_VOLTAGE, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::BMS_CURRENT, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::BMS_TEMPERATURE, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::BMS_SOC, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::BMS_SOH, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::BMS_MAX_CHARGE_CURRENT, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::BMS_MAX_DISCHARGE_CURRENT, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::BMS_MAX_CHARGE_POWER, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::BMS_MAX_DISCHARGE_POWER, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::BMS_CHARGE_CUTOFF_V, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::BMS_DISCHARGE_CUTOFF_V, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    // Limits, setpoint, and power on/off last.
    write_add(t, reg::MAX_DISCHARGE_CURRENT, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::MAX_CHARGE_CURRENT, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::GRID_POWER_SETPOINT, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
    write_add(t, reg::POWER_ON, WriteGroup::Control, WRITE_CONTROL_PERIOD_MS);
}

void inverter_writes_update(WriteTable& t, const SystemState& s) {
    const Params& p = s.params;

    write_set(t, reg::THREE_PHASE_MODE, (int32_t)p.get(ParamId::InvCfgThreePhaseMode));
    write_set(t, reg::PV_SWITCH, (int32_t)p.get(ParamId::InvCfgPvSwitch));
    write_set(t, reg::LEAKAGE_DETECT, (int32_t)p.get(ParamId::InvCfgLeakageDetect));
    write_set(t, reg::DCDC_SWITCH, (int32_t)p.get(ParamId::InvCfgDcdcSwitch));
    write_set(t, reg::FEATURE_FLAGS, (int32_t)p.get(ParamId::InvCfgAntiBackflow));

    write_set(t, reg::BMS_MASTER_SLAVE, 1);
    write_set(t, reg::BMS_POWER_SCHEDULING, 1);
    write_set(t, reg::OFFGRID_POWER_REG, 2);
    write_set(t, reg::GRID_DISPATCH_MODE, (int32_t)p.get(ParamId::InvCfgGridSchedMode));
    write_set(t, reg::AUTO_OFFGRID_DISABLE, 0);  // automatic switch to island
    write_set(t, reg::BMS_TIMEOUT, (int32_t)p.get(ParamId::InvCfgBmsTimeoutS));
    write_set(t, reg::EMS_TIMEOUT, (int32_t)(p.get(ParamId::InvCfgEmsTimeoutMs) / 100));
    write_set(t, reg::EMS_TIMEOUT_ACTION, (int32_t)p.get(ParamId::InvCfgEmsTimeoutAction));

    // Nothing from the control until its first cycle.
    const ControlState& c = s.control;
    if (!c.started) return;
    const ControlOutputs& o = c.outputs;

    // Battery block: written once the BMS was valid at least once. With the
    // BMS invalid, the last SOC with the currents at 0 (estados.md, 4.1).
    const bool bms_known = c.bms_seen_valid;
    const BmsData& b = s.bms;
    const bool valid = o.bms_passthrough_valid;
    write_set(t, reg::BMS_VOLTAGE, raw(b.voltage_v, scale::VOLTAGE_V), bms_known);
    // Sign as the BMS sends it (positive = charging): to be checked on the
    // bench, the protocol does not say which one the inverter expects.
    write_set(t, reg::BMS_CURRENT, valid ? raw(b.current_a, scale::CURRENT_A) : 0, bms_known);
    write_set(t, reg::BMS_TEMPERATURE, raw(b.temp_cell_max_c, 0.1f), bms_known);  // hottest cell
    write_set(t, reg::BMS_SOC, (int32_t)lroundf(b.soc_pct * 10), bms_known);  // 0.1 %
    write_set(t, reg::BMS_SOH, (int32_t)lroundf(b.soh_pct * 10), bms_known);  // 0.1 %
    write_set(t, reg::BMS_MAX_CHARGE_CURRENT, valid ? raw(b.max_charge_a, scale::CURRENT_LIMIT_A) : 0,
              bms_known);
    write_set(t, reg::BMS_MAX_DISCHARGE_CURRENT,
              valid ? raw(b.max_discharge_a, scale::CURRENT_LIMIT_A) : 0, bms_known);
    write_set(t, reg::BMS_MAX_CHARGE_POWER,
              raw(p.get(ParamId::BatMaxChargeKw), scale::POWER_LIMIT_KW), bms_known);
    write_set(t, reg::BMS_MAX_DISCHARGE_POWER,
              raw(p.get(ParamId::BatMaxDischargeKw), scale::POWER_LIMIT_KW), bms_known);
    write_set(t, reg::BMS_CHARGE_CUTOFF_V, raw(b.charge_cutoff_v, scale::VOLTAGE_V), bms_known);
    write_set(t, reg::BMS_DISCHARGE_CUTOFF_V, raw(b.discharge_cutoff_v, scale::VOLTAGE_V),
              bms_known);

    write_set(t, reg::MAX_DISCHARGE_CURRENT, raw(o.max_discharge_a, scale::CURRENT_LIMIT_A));
    write_set(t, reg::MAX_CHARGE_CURRENT, raw(o.max_charge_a, scale::CURRENT_LIMIT_A));
    write_set(t, reg::GRID_POWER_SETPOINT, raw(o.grid_setpoint_kw, scale::SETPOINT_KW));
    write_set(t, reg::POWER_ON, o.inverter_on ? 1 : 0);
}

void inverter_write_wire(const WriteEntry& e, uint16_t* r, uint16_t* value) {
    if (e.reg == reg::POWER_ON) {
        *r = e.value ? reg::POWER_ON : reg::POWER_OFF;
        *value = 1;
        return;
    }
    *r = e.reg;
    *value = e.value;
}

bool inverter_outputs_fresh(const SystemState& s, uint32_t now_ms) {
    return s.control.started && now_ms - s.control.inputs.now_ms < WRITE_OUTPUTS_MAX_AGE_MS;
}
