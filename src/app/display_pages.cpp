#include "app/display_pages.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "app/state.h"

namespace {

// Writes one line: formats, cuts at DISPLAY_COLS and pads with spaces so that
// drawing it over the previous one leaves nothing behind.
void set_line(DisplayPage& p, uint8_t i, LineColor color, const char* fmt, ...) {
    if (i >= DISPLAY_LINES) return;
    char buf[64];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    DisplayLine& l = p.lines[i];
    const size_t n = strlen(buf);
    for (uint8_t c = 0; c < DISPLAY_COLS; c++) l.text[c] = c < n ? buf[c] : ' ';
    l.text[DISPLAY_COLS] = '\0';
    l.color = color;
}

void title(DisplayPage& p, const char* name, PageId page) {
    char right[8];
    snprintf(right, sizeof(right), "%u/%u", (unsigned)page + 1, (unsigned)ROTATING_PAGES);
    set_line(p, 0, LineColor::Title, "%-*s%s", (int)(DISPLAY_COLS - strlen(right)), name, right);
}

bool inverter_up(const SystemState& s) {
    return !s.inverter.health.down && s.inverter.health.ok_total > 0;
}

bool inverter_ac_valid(const SystemState& s) { return inverter_up(s) && s.inverter.ac_rx_ms != 0; }
bool inverter_dc_valid(const SystemState& s) { return inverter_up(s) && s.inverter.dc_rx_ms != 0; }
bool grid_valid(const SystemState& s) { return inverter_up(s) && s.inverter.grid_rx_ms != 0; }

const char* grid_text(GridState g) {
    switch (g) {
        case GridState::OnGrid: return "EN RED";
        case GridState::Island: return "ISLA";
        default: return "DESCONOCIDA";
    }
}

const char* battery_text(BatteryState b) {
    switch (b) {
        case BatteryState::Charging: return "CARGANDO";
        case BatteryState::Discharging: return "DESCARGANDO";
        case BatteryState::Standby: return "EN REPOSO";
        default: return "SIN DATOS";
    }
}

// Import limit in force and where it comes from, as the resolver uses it
// (logic/resolver.cpp).
float limit_kw(const SystemState& s, const char** source) {
    const ControlConfig& cfg = s.control.config;
    if (s.control.grid.state == GridState::Island) {
        *source = "isla";
        return cfg.safe_offgrid_kw;
    }
    if (s.control.cloud.state != CloudMode::Connected) {
        *source = "modo seguro";
        return cfg.safe_ongrid_kw;
    }
    *source = "normal";
    return cfg.grid_import_kw;
}

// Estimated power of the charger: what comes from the grid plus what the
// inverter delivers (telemetria.md, section 1).
bool charger_kw(const SystemState& s, float* kw) {
    if (!inverter_ac_valid(s)) return false;
    const float grid = grid_valid(s) ? s.inverter.grid.p_kw : 0;
    *kw = grid + s.inverter.ac.p_kw;
    return true;
}

// Protections and warnings for the status line, most serious first.
void status_line(DisplayPage& p, uint8_t i, const SystemState& s) {
    const Protections& pr = s.control.protections;
    if (pr.temp_critical) return set_line(p, i, LineColor::Alarm, "TEMPERATURA CRITICA");
    if (pr.gas) return set_line(p, i, LineColor::Alarm, "ALARMA DE GAS");
    if (pr.soc_min_offgrid) return set_line(p, i, LineColor::Alarm, "SOC MINIMO EN ISLA");
    if (pr.bms_invalid) return set_line(p, i, LineColor::Warn, "Sin datos del BMS");
    if (pr.soc_min) return set_line(p, i, LineColor::Warn, "SOC minimo: sin descarga");
    if (pr.temp_high) return set_line(p, i, LineColor::Warn, "Temperatura alta");
    if (pr.dht_down) return set_line(p, i, LineColor::Warn, "Sensor DHT sin respuesta");
    if (pr.gas_sensor_down) return set_line(p, i, LineColor::Warn, "Detector de gas caido");
    set_line(p, i, LineColor::Good, "Sin avisos");
}

void summary(DisplayPage& p, const SystemState& s, const DisplayNet& net, uint32_t now_ms) {
    title(p, "2ndLife", PageId::Summary);
    const GridState g = s.control.grid.state;
    set_line(p, 1, g == GridState::OnGrid ? LineColor::Good : LineColor::Warn, "Red: %s", grid_text(g));

    if (s.control.inputs.bms_valid) {
        set_line(p, 2, LineColor::Normal, "SOC %3.0f %%  %s", s.bms.soc_pct,
                 battery_text(s.control.battery));
    } else {
        set_line(p, 2, LineColor::Dim, "SOC --     SIN DATOS");
    }

    if (grid_valid(s)) {
        set_line(p, 3, LineColor::Normal, "Red      %+6.1f kW", s.inverter.grid.p_kw);
    } else {
        set_line(p, 3, LineColor::Dim, "Red          -- kW");
    }
    if (inverter_ac_valid(s)) {
        set_line(p, 4, LineColor::Normal, "Inversor %+6.1f kW", s.inverter.ac.p_kw);
    } else {
        set_line(p, 4, LineColor::Dim, "Inversor     -- kW");
    }
    float evse = 0;
    if (charger_kw(s, &evse)) {
        set_line(p, 5, LineColor::Normal, "Cargador ~%5.1f kW", evse);
    } else {
        set_line(p, 5, LineColor::Dim, "Cargador     -- kW");
    }

    if (net.wifi_up) {
        set_line(p, 6, s.cloud.connected ? LineColor::Good : LineColor::Warn, "WiFi %d dBm  Nube %s",
                 net.rssi_dbm, s.cloud.connected ? "OK" : "NO");
    } else {
        set_line(p, 6, LineColor::Warn, "WiFi caido   Nube NO");
    }
    const bool safe = cloud_safe_mode(s.control.cloud);
    set_line(p, 7, safe ? LineColor::Warn : LineColor::Normal, "Modo seguro: %s", safe ? "SI" : "no");

    const uint32_t up = now_ms / 1000;
    const unsigned days = up / 86400;
    if (days > 0) {
        set_line(p, 8, LineColor::Normal, "Uptime %ud %02u:%02u", days, (unsigned)(up % 86400 / 3600),
                 (unsigned)(up % 3600 / 60));
    } else {
        set_line(p, 8, LineColor::Normal, "Uptime %02u:%02u:%02u", (unsigned)(up / 3600),
                 (unsigned)(up % 3600 / 60), (unsigned)(up % 60));
    }
    status_line(p, 9, s);
}

void battery(DisplayPage& p, const SystemState& s) {
    title(p, "Bateria", PageId::Battery);
    if (!s.control.inputs.bms_valid) {
        set_line(p, 1, LineColor::Alarm, "Sin datos del BMS");
        set_line(p, 2, LineColor::Dim, "(no llegan las tramas CAN)");
        return;
    }
    const BmsData& b = s.bms;
    set_line(p, 1, LineColor::Normal, "SOC %3.0f %%   SOH %3.0f %%", b.soc_pct, b.soh_pct);
    set_line(p, 2, LineColor::Normal, "%5.1f V %+6.1f A", b.voltage_v, b.current_a);
    set_line(p, 3, LineColor::Normal, "%s", battery_text(s.control.battery));
    set_line(p, 4, LineColor::Normal, "Celdas %.3f-%.3f V", b.cell_v_min, b.cell_v_max);
    set_line(p, 5, LineColor::Normal, "Temp   %.0f-%.0f C", b.temp_cell_min_c, b.temp_cell_max_c);
    set_line(p, 6, LineColor::Normal, "BMS max: C %.0f A  D %.0f A", b.max_charge_a, b.max_discharge_a);
    const bool blocked = b.charge_forbidden || b.discharge_forbidden;
    set_line(p, 7, blocked ? LineColor::Warn : LineColor::Normal, "Bloqueo: carga %s desc %s",
             b.charge_forbidden ? "SI" : "no", b.discharge_forbidden ? "SI" : "no");
    const bool flags = b.fault != 0 || b.alarm != 0 || b.protection != 0;
    set_line(p, 8, flags ? LineColor::Warn : LineColor::Normal, "Falla %02X Alarma %04X", b.fault,
             b.alarm);
    set_line(p, 9, flags ? LineColor::Warn : LineColor::Normal, "Proteccion %04X", b.protection);
}

void inverter(DisplayPage& p, const SystemState& s) {
    title(p, "Inversor", PageId::Inverter);
    if (!inverter_up(s)) {
        set_line(p, 1, LineColor::Alarm, "Sin comunicacion");
    } else {
        const InverterStatus& st = s.inverter.status;
        if (st.fault) {
            set_line(p, 1, LineColor::Alarm, "Estado: FALLA");
        } else if (st.alarm) {
            set_line(p, 1, LineColor::Warn, "Estado: ALARMA");
        } else if (st.running) {
            set_line(p, 1, LineColor::Good, "Estado: en marcha%s", st.standby ? " (standby)" : "");
        } else {
            set_line(p, 1, LineColor::Warn, "Estado: detenido");
        }
        set_line(p, 2, LineColor::Normal, "Modo: %s", grid_text(s.control.grid.state));
    }
    if (inverter_ac_valid(s)) {
        set_line(p, 3, LineColor::Normal, "AC %+6.1f kW", s.inverter.ac.p_kw);
    } else {
        set_line(p, 3, LineColor::Dim, "AC     -- kW");
    }
    if (inverter_dc_valid(s)) {
        const InverterDc& dc = s.inverter.dc;
        set_line(p, 4, LineColor::Normal, "DC %3.0f V %+6.1f A %+5.1f kW", dc.v, dc.a, dc.p_kw);
    } else {
        set_line(p, 4, LineColor::Dim, "DC     --");
    }

    const ControlOutputs& o = s.control.outputs;
    set_line(p, 5, LineColor::Dim, "Pedido:");
    set_line(p, 6, o.inverter_on ? LineColor::Normal : LineColor::Alarm, "Encendido: %s",
             o.inverter_on ? "si" : "APAGADO");
    if (s.control.grid.state == GridState::Island) {
        set_line(p, 7, LineColor::Normal, "Red: sin objetivo (isla)");
    } else {
        set_line(p, 7, LineColor::Normal, "Red: importar %.0f kW", -o.grid_setpoint_kw);
    }
    set_line(p, 8, LineColor::Normal, "Carga max    %5.1f A", o.max_charge_a);
    set_line(p, 9, LineColor::Normal, "Descarga max %5.1f A", o.max_discharge_a);
}

void grid(DisplayPage& p, const SystemState& s) {
    title(p, "Red y cargador", PageId::Grid);
    const GridState g = s.control.grid.state;
    set_line(p, 1, g == GridState::OnGrid ? LineColor::Good : LineColor::Warn, "Red: %s", grid_text(g));
    const char* source = "";
    const float limit = limit_kw(s, &source);
    set_line(p, 2, LineColor::Normal, "Limite %.0f kW (%s)", limit, source);
    if (grid_valid(s)) {
        const GridMeasurements& m = s.inverter.grid;
        set_line(p, 3, LineColor::Normal, "Importando %+6.1f kW", m.p_kw);
        set_line(p, 5, LineColor::Normal, "V %3.0f %3.0f %3.0f", m.v_a, m.v_b, m.v_c);
        set_line(p, 6, LineColor::Normal, "I %5.1f %5.1f %5.1f", m.i_a, m.i_b, m.i_c);
        set_line(p, 7, LineColor::Normal, "f %.2f Hz", m.freq_hz);
    } else {
        set_line(p, 3, LineColor::Dim, "Importando     -- kW");
    }
    float evse = 0;
    if (charger_kw(s, &evse)) {
        set_line(p, 4, LineColor::Normal, "Cargador   ~%5.1f kW", evse);
    } else {
        set_line(p, 4, LineColor::Dim, "Cargador       -- kW");
    }
}

void thermal(DisplayPage& p, const SystemState& s) {
    title(p, "Termica y gas", PageId::Thermal);
    const ControlInputs& in = s.control.inputs;
    if (in.env_ok) {
        set_line(p, 1, LineColor::Normal, "Gabinete %.1f C  %.0f %%", s.env.temp_c, s.env.humidity_pct);
    } else {
        set_line(p, 1, LineColor::Warn, "Gabinete: DHT sin datos");
    }
    if (in.bms_valid) {
        set_line(p, 2, LineColor::Normal, "Celda mas caliente %.0f C", in.bms_temp_cell_max_c);
    } else {
        set_line(p, 2, LineColor::Dim, "Celda mas caliente --");
    }
    const ControlTemperature t = control_temperature(in);
    const bool cooling = s.control.thermal.state == ThermalState::Cooling;
    if (t.known) {
        set_line(p, 3, LineColor::Normal, "Control %.1f C %s", t.c, cooling ? "ENFRIANDO" : "normal");
    } else {
        set_line(p, 3, LineColor::Warn, "Control: sin temperatura");
    }
    set_line(p, 4, LineColor::Normal, "Ventiladores %s", s.control.outputs.fans_on ? "ON" : "off");
    set_line(p, 5, LineColor::Normal, "Prenden >%.0f  apagan <%.0f", s.control.config.cool_on_c,
             s.control.config.cool_off_c);

    if (!in.gas_ok) {
        set_line(p, 7, LineColor::Warn, "Gas: detector caido");
        return;
    }
    const GasData& g = s.gas.data;
    static const char* const UNITS[] = {"%VOL", "ppm", "%LEL", "C"};
    const char* unit = g.unit < 4 ? UNITS[g.unit] : "";
    switch (g.status) {
        case GasAlarmStatus::Normal:
            set_line(p, 7, LineColor::Good, "Gas %.1f %s normal", g.concentration, unit);
            break;
        case GasAlarmStatus::AlarmLevel1:
            set_line(p, 7, LineColor::Alarm, "Gas %.1f %s NIVEL 1", g.concentration, unit);
            break;
        case GasAlarmStatus::AlarmLevel2:
            set_line(p, 7, LineColor::Alarm, "Gas %.1f %s NIVEL 2", g.concentration, unit);
            break;
        default:
            set_line(p, 7, LineColor::Warn, "Gas: falla del detector");
            break;
    }
    set_line(p, 8, LineColor::Normal, "Alarmas en %.0f y %.0f %s", g.alarm1_point, g.alarm2_point, unit);
}

void alert(DisplayPage& p, const SystemState& s) {
    set_line(p, 0, LineColor::AlertTitle, "PROTECCION ACTIVA");
    set_line(p, 1, LineColor::Alarm, "Inversor APAGADO");
    const Protections& pr = s.control.protections;
    uint8_t i = 3;
    if (pr.temp_critical) {
        set_line(p, i++, LineColor::Alarm, "Temperatura critica");
        set_line(p, i++, LineColor::Normal, " rearme: RPC thermal");
    }
    if (pr.gas) {
        set_line(p, i++, LineColor::Alarm, "Gas");
        set_line(p, i++, LineColor::Normal, " rearme: RPC gas");
    }
    if (pr.soc_min_offgrid) {
        set_line(p, i++, LineColor::Alarm, "SOC minimo en isla");
        set_line(p, i++, LineColor::Normal, " se libera con la red");
    }
}

}  // namespace

PageId display_select(DisplayRotation& r, const SystemState& s, uint32_t now_ms, uint32_t page_ms) {
    if (s.control.protections.shutdown()) {
        r.page = PageId::Alert;
        r.since_ms = now_ms;
        r.started = true;
        return r.page;
    }
    if (!r.started || r.page == PageId::Alert) {
        r.page = PageId::Summary;
        r.since_ms = now_ms;
        r.started = true;
        return r.page;
    }
    if (now_ms - r.since_ms >= page_ms) {
        r.page = (PageId)(((uint8_t)r.page + 1) % ROTATING_PAGES);
        r.since_ms = now_ms;
    }
    return r.page;
}

void display_build(PageId page, const SystemState& s, const DisplayNet& net, uint32_t now_ms,
                   DisplayPage& out) {
    for (uint8_t i = 0; i < DISPLAY_LINES; i++) set_line(out, i, LineColor::Normal, "");
    switch (page) {
        case PageId::Summary: summary(out, s, net, now_ms); break;
        case PageId::Battery: battery(out, s); break;
        case PageId::Inverter: inverter(out, s); break;
        case PageId::Grid: grid(out, s); break;
        case PageId::Thermal: thermal(out, s); break;
        case PageId::Alert: alert(out, s); break;
    }
}
