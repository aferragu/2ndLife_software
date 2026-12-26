#include "logic/attribute_table.h"

#include <string.h>

namespace {

const char* const KEYS[CLIENT_ATTR_COUNT] = {
    "bms_data_ok",
    "inv_comm_ok",
    "env_sensor_ok",
    "gas_sensor_ok",
    "inv_running",
    "inv_grid_tied",
    "bms_charge_cutoff_v",
    "bms_discharge_cutoff_v",
    "bms_charge_forbidden",
    "bms_discharge_forbidden",
    "sys_fw_version",
    "inv_fw_version",
    "sys_config_rejected",
    "sys_can_reinits",
    "sys_reset_reason",
    "inv_grid_reconnect_s",
    "inv_island_detection",
    "inv_fvrt",
    "inv_reconnect_v_max_pct",
    "inv_reconnect_v_min_pct",
    "inv_reconnect_f_max_hz",
    "inv_reconnect_f_min_hz",
    "off_grid",
    "sys_safe_mode",
    "sys_thermal_state",
    "bat_state",
    "prot_temp_high",
    "prot_temp_critical",
    "prot_gas",
    "prot_soc_min",
    "prot_soc_min_offgrid",
    "inv_shutdown",
};

bool same(const AttrValue& x, const AttrValue& y) {
    if (x.type != y.type) return false;
    switch (x.type) {
        case AttrType::None: return true;
        case AttrType::Bool: return x.b == y.b;
        case AttrType::Number: return x.n == y.n;
        case AttrType::Text: return strcmp(x.text, y.text) == 0;
    }
    return false;
}

}  // namespace

const char* client_attr_key(ClientAttr a) { return KEYS[(size_t)a]; }

void attr_set_bool(AttributeTable& t, ClientAttr a, bool value) {
    AttrValue& v = t.current[(size_t)a];
    v.type = AttrType::Bool;
    v.b = value;
}

void attr_set_number(AttributeTable& t, ClientAttr a, float value) {
    AttrValue& v = t.current[(size_t)a];
    v.type = AttrType::Number;
    v.n = value;
}

void attr_set_text(AttributeTable& t, ClientAttr a, const char* value) {
    AttrValue& v = t.current[(size_t)a];
    v.type = AttrType::Text;
    strncpy(v.text, value, ATTR_TEXT_SIZE - 1);
    v.text[ATTR_TEXT_SIZE - 1] = '\0';
}

bool attr_pending(const AttributeTable& t, ClientAttr a) {
    const AttrValue& cur = t.current[(size_t)a];
    return cur.type != AttrType::None && !same(cur, t.published[(size_t)a]);
}

void attr_mark_published(AttributeTable& t, ClientAttr a) {
    t.published[(size_t)a] = t.current[(size_t)a];
}

void attr_mark_all_unpublished(AttributeTable& t) {
    for (AttrValue& v : t.published) v = AttrValue();
}
