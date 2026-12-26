#include "app/client_attributes.h"

bool device_ok(const DeviceHealth& h) { return h.ok_total > 0 && !h.down; }

void client_attributes_update(const SystemState& s, uint32_t now_ms,
                              const char* fw_version, AttributeTable& t) {
    const BmsData& b = s.bms;
    const InverterState& inv = s.inverter;
    const uint32_t bms_timeout = (uint32_t)s.params.get(ParamId::BmsTimeoutMs);

    attr_set_bool(t, ClientAttr::BmsDataOk, bms_data_fresh(b, now_ms, bms_timeout));
    attr_set_bool(t, ClientAttr::InvCommOk, device_ok(inv.health));
    attr_set_bool(t, ClientAttr::EnvSensorOk, device_ok(s.env.health));
    attr_set_bool(t, ClientAttr::GasSensorOk, device_ok(s.gas.health));

    // Last known values; no value is published until the first reading.
    if (inv.status_rx_ms != 0) {
        attr_set_bool(t, ClientAttr::InvRunning, inv.status.running);
        attr_set_bool(t, ClientAttr::InvGridTied, inv.status.grid_tied);
    }
    if (bms_frame_received(b, BMS_FRAME_4220)) {
        attr_set_number(t, ClientAttr::BmsChargeCutoffV, b.charge_cutoff_v);
        attr_set_number(t, ClientAttr::BmsDischargeCutoffV, b.discharge_cutoff_v);
    }
    if (bms_frame_received(b, BMS_FRAME_4280)) {
        attr_set_bool(t, ClientAttr::BmsChargeForbidden, b.charge_forbidden);
        attr_set_bool(t, ClientAttr::BmsDischargeForbidden, b.discharge_forbidden);
    }

    attr_set_text(t, ClientAttr::SysFwVersion, fw_version);
    if (inv.version[0] != '\0') attr_set_text(t, ClientAttr::InvFwVersion, inv.version);
    // Empty when the last message had no rejected values.
    attr_set_text(t, ClientAttr::SysConfigRejected, s.cloud.config_rejected);
    attr_set_number(t, ClientAttr::SysCanReinits, (float)s.can_reinits);
    attr_set_text(t, ClientAttr::SysResetReason, s.reset_reason);
    // Grid connection settings: published once read (nothing until then).
    const InverterGridConfig& g = inv.grid_config;
    if (g.delay_ok) attr_set_number(t, ClientAttr::InvGridReconnectS, g.reconnect_delay_s);
    if (g.protection_ok) {
        attr_set_bool(t, ClientAttr::InvIslandDetection, g.island_detection);
        attr_set_bool(t, ClientAttr::InvFvrt, g.fvrt);
    }
    if (g.limits_ok) {
        attr_set_number(t, ClientAttr::InvReconnectVMaxPct, g.reconnect_v_max_pct);
        attr_set_number(t, ClientAttr::InvReconnectVMinPct, g.reconnect_v_min_pct);
        attr_set_number(t, ClientAttr::InvReconnectFMaxHz, g.reconnect_f_max_hz);
        attr_set_number(t, ClientAttr::InvReconnectFMinHz, g.reconnect_f_min_hz);
    }

    // Control: nothing until the first cycle.
    const ControlState& c = s.control;
    if (!c.started) return;
    if (c.grid.state != GridState::Unknown) {
        attr_set_bool(t, ClientAttr::OffGrid, c.grid.state == GridState::Island);
    }
    attr_set_bool(t, ClientAttr::SysSafeMode, cloud_safe_mode(c.cloud));
    attr_set_text(t, ClientAttr::SysThermalState, thermal_state_name(c.thermal.state));
    attr_set_text(t, ClientAttr::BatState, battery_state_name(c.battery));
    const Protections& p = c.protections;
    attr_set_bool(t, ClientAttr::ProtTempHigh, p.temp_high);
    attr_set_bool(t, ClientAttr::ProtTempCritical, p.temp_critical);
    attr_set_bool(t, ClientAttr::ProtGas, p.gas);
    attr_set_bool(t, ClientAttr::ProtSocMin, p.soc_min);
    attr_set_bool(t, ClientAttr::ProtSocMinOffgrid, p.soc_min_offgrid);
    attr_set_bool(t, ClientAttr::InvShutdown, p.shutdown());
}
