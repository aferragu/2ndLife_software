#include "logic/protections.h"

#include <string.h>

namespace {

bool gas_alarm(GasAlarmStatus s) {
    return s == GasAlarmStatus::AlarmLevel1 || s == GasAlarmStatus::AlarmLevel2;
}

}  // namespace

void protections_update(Protections& p, const ControlInputs& in, const ControlConfig& cfg,
                        GridState grid) {
    // Temperature (arquitectura.md, 4.3). Without a known temperature nothing
    // changes: a latch is never released without data.
    const ControlTemperature t = control_temperature(in);
    if (t.known) {
        if (t.c > cfg.cool_pot_c) {
            p.temp_high = true;
        } else if (t.c < cfg.cool_off_c) {
            p.temp_high = false;
        }
        if (t.c > cfg.cool_critical_c) p.temp_critical = true;
    }

    // Gas: alarm level 1 or 2 shuts down, with latch.
    p.gas_sensor_down = !in.gas_ok;
    if (in.gas_ok && gas_alarm(in.gas_status)) p.gas = true;

    // BMS and SOC
    p.bms_invalid = !in.bms_valid;
    if (in.bms_valid) {
        if (in.bms_soc_pct < cfg.soc_min_pct) {
            p.soc_min = true;
        } else if (in.bms_soc_pct >= cfg.soc_min_pct + SOC_MIN_RELEASE_MARGIN_PCT) {
            p.soc_min = false;
        }
        if (grid == GridState::Island && in.bms_soc_pct < cfg.soc_min_offgrid_pct) {
            p.soc_min_offgrid = true;
        }
    }
    if (grid == GridState::OnGrid) p.soc_min_offgrid = false;

    p.dht_down = !in.env_ok;
}

ResetResult protections_reset(Protections& p, const char* target, const ControlInputs& in,
                              const ControlConfig& cfg) {
    if (strcmp(target, "thermal") == 0) {
        if (!p.temp_critical) return ResetResult::NotLatched;
        const ControlTemperature t = control_temperature(in);
        if (!t.known || t.c >= cfg.cool_pot_c) return ResetResult::StillActive;
        p.temp_critical = false;
        return ResetResult::Done;
    }
    if (strcmp(target, "gas") == 0) {
        if (!p.gas) return ResetResult::NotLatched;
        if (!in.gas_ok || in.gas_status != GasAlarmStatus::Normal) return ResetResult::StillActive;
        p.gas = false;
        return ResetResult::Done;
    }
    return ResetResult::UnknownTarget;
}

const char* reset_result_text(ResetResult r) {
    switch (r) {
        case ResetResult::Done: return "reset";
        case ResetResult::StillActive: return "condition still present";
        case ResetResult::NotLatched: return "protection not active";
        default: return "unknown target";
    }
}
