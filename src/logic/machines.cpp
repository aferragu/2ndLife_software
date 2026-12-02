#include "logic/machines.h"

ControlTemperature control_temperature(const ControlInputs& in) {
    ControlTemperature t;
    if (in.env_ok) {
        t.known = true;
        t.c = in.env_temp_c;
    }
    if (in.bms_valid && (!t.known || in.bms_temp_cell_max_c > t.c)) {
        t.known = true;
        t.c = in.bms_temp_cell_max_c;
    }
    return t;
}

// --- A ----------------------------------------------------------------------------

void cloud_update(CloudMachine& m, const ControlInputs& in, const ControlConfig& cfg) {
    if (in.mqtt_connected) {
        m.disconnected = false;
    } else if (!m.disconnected) {
        m.disconnected = true;
        m.disconnected_ms = in.now_ms;
    }

    switch (m.state) {
        case CloudMode::Startup:
            if (in.mqtt_connected && in.config_messages > 0) m.state = CloudMode::Connected;
            break;
        case CloudMode::Connected:
            if (m.disconnected && in.now_ms - m.disconnected_ms > cfg.cloud_timeout_ms) {
                m.state = CloudMode::NoCloud;
                m.messages_at_loss = in.config_messages;
            }
            break;
        case CloudMode::NoCloud:
            if (in.mqtt_connected && in.config_messages > m.messages_at_loss) {
                m.state = CloudMode::Connected;
            }
            break;
    }
}

bool cloud_safe_mode(const CloudMachine& m) { return m.state != CloudMode::Connected; }

// --- B ----------------------------------------------------------------------------

void grid_update(GridMachine& m, const ControlInputs& in, const ControlConfig& cfg) {
    if (!in.inverter_ok) {
        m.state = GridState::Unknown;
        m.changing = false;
        return;
    }
    const GridState reading = in.grid_present ? GridState::OnGrid : GridState::Island;
    if (m.state == GridState::Unknown) {
        m.state = reading;  // first reading: no confirmation time
        m.changing = false;
        return;
    }
    if (reading == m.state) {
        m.changing = false;
        return;
    }
    if (!m.changing) {
        m.changing = true;
        m.changing_ms = in.now_ms;
    }
    if (in.now_ms - m.changing_ms >= cfg.offgrid_confirm_ms) {
        m.state = reading;
        m.changing = false;
    }
}

// --- D ----------------------------------------------------------------------------

void thermal_update(ThermalMachine& m, const ControlTemperature& t, const ControlConfig& cfg) {
    if (!t.known) return;
    if (m.state == ThermalState::Monitor && t.c > cfg.cool_on_c) {
        m.state = ThermalState::Cooling;
    } else if (m.state == ThermalState::Cooling && t.c < cfg.cool_off_c) {
        m.state = ThermalState::Monitor;
    }
}

// --- E ----------------------------------------------------------------------------

BatteryState battery_state(const ControlInputs& in, const ControlConfig& cfg) {
    if (!in.bms_valid || in.bms_sleep) return BatteryState::Offline;
    if (in.bms_current_a > cfg.bat_idle_current_a) return BatteryState::Charging;
    if (in.bms_current_a < -cfg.bat_idle_current_a) return BatteryState::Discharging;
    return BatteryState::Standby;
}

const char* thermal_state_name(ThermalState s) {
    return s == ThermalState::Cooling ? "COOLING" : "MONITOR";
}

const char* battery_state_name(BatteryState s) {
    switch (s) {
        case BatteryState::Standby: return "STANDBY";
        case BatteryState::Charging: return "CARGANDO";
        case BatteryState::Discharging: return "DESCARGANDO";
        default: return "OFFLINE";
    }
}
