#include "logic/telemetry_map.h"

namespace {

struct Builder {
    explicit Builder(TelemetryItem* items) : out(items) {}
    TelemetryItem* out;
    size_t n = 0;
    void add(const char* key, float value) {
        if (n < TELEMETRY_MAX_ITEMS) out[n++] = {key, value};
    }
};

}  // namespace

size_t telemetry_bms(const BmsData& b, TelemetryItem* out) {
    Builder t{out};
    t.add("bms_voltage_v", b.voltage_v);
    t.add("bms_current_a", b.current_a);
    t.add("bms_soc_pct", b.soc_pct);
    t.add("bms_soh_pct", b.soh_pct);
    t.add("bms_cell_v_max", b.cell_v_max);
    t.add("bms_cell_v_min", b.cell_v_min);
    t.add("bms_temp_cell_max_c", b.temp_cell_max_c);
    t.add("bms_temp_cell_min_c", b.temp_cell_min_c);
    t.add("bms_max_charge_a", b.max_charge_a);
    t.add("bms_max_discharge_a", b.max_discharge_a);
    t.add("bms_fault", b.fault);
    t.add("bms_alarm", b.alarm);
    t.add("bms_protection", b.protection);
    return t.n;
}

size_t telemetry_inverter(const InverterStatus& st, const InverterAc& ac,
                          const InverterDc& dc, const GridMeasurements& grid,
                          bool with_grid, bool optional, TelemetryItem* out) {
    Builder t{out};
    t.add("inv_fault", st.fault);
    t.add("inv_alarm", st.alarm);
    t.add("inv_p_kw", ac.p_kw);
    t.add("inv_pf", ac.pf);
    t.add("inv_dc_p_kw", dc.p_kw);
    if (optional) {
        t.add("inv_freq_hz", ac.freq_hz);
        t.add("inv_v_a", ac.v_a);
        t.add("inv_v_b", ac.v_b);
        t.add("inv_v_c", ac.v_c);
        t.add("inv_i_a", ac.i_a);
        t.add("inv_i_b", ac.i_b);
        t.add("inv_i_c", ac.i_c);
        t.add("inv_p_a_kw", ac.p_a_kw);
        t.add("inv_p_b_kw", ac.p_b_kw);
        t.add("inv_p_c_kw", ac.p_c_kw);
        t.add("inv_q_kvar", ac.q_kvar);
        t.add("inv_dc_v", dc.v);
        t.add("inv_dc_a", dc.a);
    }
    if (with_grid) {
        t.add("grid_freq_hz", grid.freq_hz);
        t.add("grid_v_a", grid.v_a);
        t.add("grid_v_b", grid.v_b);
        t.add("grid_v_c", grid.v_c);
        t.add("grid_i_a", grid.i_a);
        t.add("grid_i_b", grid.i_b);
        t.add("grid_i_c", grid.i_c);
        t.add("grid_p_kw", grid.p_kw);
    }
    return t.n;
}

size_t telemetry_env(float temp_c, float humidity_pct, TelemetryItem* out) {
    Builder t{out};
    t.add("env_temp_c", temp_c);
    t.add("env_hum_pct", humidity_pct);
    return t.n;
}

size_t telemetry_control(const ControlOutputs& o, TelemetryItem* out) {
    Builder t{out};
    t.add("inv_charge_limit_a", o.max_charge_a);
    t.add("inv_discharge_limit_a", o.max_discharge_a);
    return t.n;
}
