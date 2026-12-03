#include "app/params.h"

#include <math.h>
#include <string.h>

namespace {

// Defaults and ranges from docs/telemetria.md, section 5.
// Ranges marked as proposals there are the initial values used here.
// Inverter configuration defaults replicate what the original EMS writes
// (Modbus captures of the manufacturer EMS).
// thingsboard/params_json.py reads this table to load the defaults into a
// ThingsBoard device: keep one entry per line, in this format.
const ParamDef DEFS[PARAM_COUNT] = {
    // key                         storage   default   min       max        integer
    // Storage keys keep the names of the former limit_power,
    // safe_limit_power and safe_limit_power_offgrid, so values saved in
    // flash survive the rename.
    {"grid_import_kw",             "lim_p",   35,       0,        60,        false},
    {"safe_ongrid_kw",             "safe_p",  35,       0,        60,        false},
    {"safe_offgrid_kw",            "safe_p_og", 25,     0,        60,        false},
    {"charge_current_a",           "chg_a",   25,       0,        150,       false},
    {"inv_max_discharge_a",        "dis_a",   90,       0,        150,       false},
    // Power limits of the battery data block (6007, 6008). Fixed reference
    // values of the pack: control is done by current (6005, 6006); these only
    // act as a backstop. If never written, the inverter keeps a leftover value
    // (a 10 kW cap was seen on the test bench). To be confirmed with
    // Sebastian.
    {"bat_max_charge_kw",          "bat_chg_kw", 50,    5,        60,        false},
    {"bat_max_discharge_kw",       "bat_dis_kw", 50,    5,        60,        false},
    {"soc_min_pct",                "soc_min", 10,       5,        30,        true},
    {"soc_min_offgrid_pct",        "soc_min_og", 15,    10,       50,        true},

    {"cool_on_c",                  "cool_on", 35,       25,       60,        false},
    {"cool_off_c",                 "cool_off", 30,      20,       55,        false},
    // Upper limits at 60 C for now: a value set from ThingsBoard cannot take
    // the protection above what the cells are likely to stand (EV battery,
    // probably NMC: around 55-60 C). To be confirmed with Sebastián against
    // the pack datasheet.
    {"cool_pot_c",                 "cool_pot", 50,      35,       60,        false},
    {"cool_critical_c",            "cool_crit", 60,     40,       60,        false},

    {"telemetry_period_ms",        "tel_ms",  20000,    10000,    60000,     true},
    {"bms_timeout_ms",             "bms_to",  5000,     2000,     8000,      true},
    {"cloud_timeout_ms",           "cloud_to", 30000,   10000,    120000,    true},
    {"sensor_fail_count",          "fail_n",  3,        1,        10,        true},
    {"bat_idle_current_a",         "idle_a",  2,        0.5f,     10,        false},
    {"offgrid_confirm_ms",         "og_ms",   5000,     1000,     30000,     true},

    {"inv_cfg_three_phase_mode",   "i_3ph",   1,        0,        1,         true},
    // 652 and 656 are commands that, per the protocol table, only accept 1
    // (start) or 2 (stop). The original EMS writes 0 to both in every cycle
    // (Modbus captures), so 0 is kept as the default and allowed.
    {"inv_cfg_pv_switch",          "i_pv",    0,        0,        2,         true},
    {"inv_cfg_dcdc_switch",        "i_dcdc",  0,        0,        2,         true},
    {"inv_cfg_leakage_detect",     "i_leak",  0,        0,        1,         true},
    {"inv_cfg_anti_backflow",      "i_abf",   1,        0,        15,        true},
    {"inv_cfg_grid_sched_mode",    "i_sched", 0,        0,        3,         true},
    {"inv_cfg_ems_timeout_ms",     "i_ems_ms", 30000,   10000,    120000,    true},
    {"inv_cfg_ems_timeout_action", "i_ems_act", 1,      0,        1,         true},
    {"inv_cfg_bms_timeout_s",      "i_bms_s", 10,       5,        60,        true},
};

// value(lower) < value(upper) * factor
struct Rule {
    ParamId lower;
    ParamId upper;
    float factor;
    const char* text;
};

const Rule RULES[] = {
    {ParamId::CoolOffC, ParamId::CoolOnC, 1, "cool_off_c < cool_on_c"},
    {ParamId::CoolOnC, ParamId::CoolPotC, 1, "cool_on_c < cool_pot_c"},
    {ParamId::CoolPotC, ParamId::CoolCriticalC, 1, "cool_pot_c < cool_critical_c"},
    {ParamId::SocMinPct, ParamId::SocMinOffgridPct, 1, "soc_min_pct < soc_min_offgrid_pct"},
    {ParamId::BmsTimeoutMs, ParamId::InvCfgBmsTimeoutS, 1000,
     "bms_timeout_ms < inv_cfg_bms_timeout_s * 1000"},
};

constexpr size_t RULE_COUNT = sizeof(RULES) / sizeof(RULES[0]);

bool rule_holds(const Params& p, const Rule& r) {
    return p.get(r.lower) < p.get(r.upper) * r.factor;
}

}  // namespace

const ParamDef& param_def(ParamId id) {
    return DEFS[(size_t)id];
}

Params params_defaults() {
    Params p;
    for (size_t i = 0; i < PARAM_COUNT; i++) {
        p.values[i] = DEFS[i].default_value;
    }
    return p;
}

bool params_find(const char* key, ParamId* id) {
    for (size_t i = 0; i < PARAM_COUNT; i++) {
        if (strcmp(DEFS[i].key, key) == 0) {
            *id = (ParamId)i;
            return true;
        }
    }
    return false;
}

const char* param_status_name(ParamStatus status) {
    switch (status) {
        case ParamStatus::Ok: return "ok";
        case ParamStatus::UnknownKey: return "unknown_key";
        case ParamStatus::OutOfRange: return "out_of_range";
        case ParamStatus::NotInteger: return "not_integer";
        case ParamStatus::Inconsistent: return "inconsistent";
    }
    return "?";
}

ParamStatus params_check_value(ParamId id, double value) {
    const ParamDef& d = param_def(id);
    // Written so that NaN fails the check.
    if (!(value >= d.min && value <= d.max)) {
        return ParamStatus::OutOfRange;
    }
    if (d.integer && value != floor(value)) {
        return ParamStatus::NotInteger;
    }
    return ParamStatus::Ok;
}

bool params_consistent(const Params& p, const char** rule) {
    for (size_t i = 0; i < RULE_COUNT; i++) {
        if (!rule_holds(p, RULES[i])) {
            if (rule) *rule = RULES[i].text;
            return false;
        }
    }
    return true;
}

size_t params_apply(Params& p, ParamUpdate* updates, size_t count) {
    Params candidate = p;

    // 1. Range and type of each update on its own.
    for (size_t i = 0; i < count; i++) {
        ParamUpdate& u = updates[i];
        if (!params_find(u.key, &u.id)) {
            u.status = ParamStatus::UnknownKey;
            continue;
        }
        u.status = params_check_value(u.id, u.value);
        if (u.status == ParamStatus::Ok) {
            candidate.values[(size_t)u.id] = (float)u.value;
        }
    }

    // 2. Consistency rules on the resulting set. For each broken rule, the
    // updates of this message that take part in it are rejected and their
    // parameters go back to the previous value. Repeat until every rule holds
    // or there is nothing left to reject: the previous set is assumed
    // consistent, so going back to it always ends the loop.
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t r = 0; r < RULE_COUNT; r++) {
            const Rule& rule = RULES[r];
            if (rule_holds(candidate, rule)) continue;
            for (size_t i = 0; i < count; i++) {
                ParamUpdate& u = updates[i];
                if (u.status != ParamStatus::Ok) continue;
                if (u.id != rule.lower && u.id != rule.upper) continue;
                u.status = ParamStatus::Inconsistent;
                candidate.values[(size_t)u.id] = p.values[(size_t)u.id];
                changed = true;
            }
        }
    }

    size_t applied = 0;
    for (size_t i = 0; i < count; i++) {
        if (updates[i].status == ParamStatus::Ok) applied++;
    }
    p = candidate;
    return applied;
}
