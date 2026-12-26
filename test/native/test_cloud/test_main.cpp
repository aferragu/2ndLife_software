// Data sent to and received from ThingsBoard (docs/telemetria.md).

#include <math.h>
#include <string.h>
#include <unity.h>

#include "app/client_attributes.h"
#include "app/shared_attributes.h"
#include "logic/attribute_table.h"
#include "logic/dns_lookup.h"
#include "logic/inverter_parser.h"
#include "logic/telemetry_map.h"

void setUp() {}
void tearDown() {}

namespace {

bool has_key(const TelemetryItem* items, size_t n, const char* key) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(items[i].key, key) == 0) return true;
    }
    return false;
}

// BMS with every frame received at `t`.
BmsData bms_received_at(uint32_t t) {
    BmsData b;
    for (int f = 0; f < BMS_FRAME_COUNT; f++) {
        b.rx_ms[f] = t;
        b.received_mask |= 1u << f;
    }
    return b;
}

}  // namespace

// --- Telemetry ---------------------------------------------------------------

void test_telemetry_budget_matches_contract() {
    // telemetria.md, section 7: 30 mandatory keys, 43 with the optional ones.
    TelemetryItem items[TELEMETRY_MAX_ITEMS];
    BmsData b;
    InverterStatus st;
    InverterAc ac;
    InverterDc dc;
    GridMeasurements grid;
    const size_t bms = telemetry_bms(b, items);
    const size_t inv = telemetry_inverter(st, ac, dc, grid, true, false, items);
    const size_t inv_opt = telemetry_inverter(st, ac, dc, grid, true, true, items);
    const size_t env = telemetry_env(20, 50, items);
    const size_t ctl = telemetry_control(ControlOutputs(), items);
    TEST_ASSERT_EQUAL(30, bms + inv + env + ctl);
    TEST_ASSERT_EQUAL(43, bms + inv_opt + env + ctl);
}

void test_telemetry_control_limits() {
    // The currents the ESP32 writes to the inverter (764, 763), which
    // ThingsBoard uses to compute the charger limit (thingsboard.md, R3).
    TelemetryItem items[TELEMETRY_MAX_ITEMS];
    ControlOutputs o;
    o.max_charge_a = 12.5f;
    o.max_discharge_a = 71.4f;
    const size_t n = telemetry_control(o, items);
    TEST_ASSERT_EQUAL(2, n);
    TEST_ASSERT_EQUAL_STRING("inv_charge_limit_a", items[0].key);
    TEST_ASSERT_EQUAL_FLOAT(12.5f, items[0].value);
    TEST_ASSERT_EQUAL_STRING("inv_discharge_limit_a", items[1].key);
    TEST_ASSERT_EQUAL_FLOAT(71.4f, items[1].value);
}

void test_telemetry_keys_and_values() {
    TelemetryItem items[TELEMETRY_MAX_ITEMS];
    BmsData b;
    b.soc_pct = 57;
    const size_t n = telemetry_bms(b, items);
    TEST_ASSERT_TRUE(has_key(items, n, "bms_temp_cell_max_c"));
    TEST_ASSERT_EQUAL_STRING("bms_soc_pct", items[2].key);
    TEST_ASSERT_EQUAL_FLOAT(57, items[2].value);

    InverterStatus st;
    InverterAc ac;
    InverterDc dc;
    GridMeasurements grid;
    grid.p_kw = -12.5f;
    const size_t m = telemetry_inverter(st, ac, dc, grid, true, false, items);
    TEST_ASSERT_TRUE(has_key(items, m, "grid_p_kw"));
    TEST_ASSERT_FALSE(has_key(items, m, "inv_v_a"));  // optional
    const size_t k = telemetry_inverter(st, ac, dc, grid, false, false, items);
    TEST_ASSERT_EQUAL(5, k);
    TEST_ASSERT_FALSE(has_key(items, k, "grid_p_kw"));
}

// --- BMS validity --------------------------------------------------------------

void test_bms_fresh_needs_every_frame_recently() {
    BmsData b = bms_received_at(10000);
    TEST_ASSERT_TRUE(bms_data_fresh(b, 14000, 5000));
    TEST_ASSERT_FALSE(bms_data_fresh(b, 15001, 5000));  // too old

    b.received_mask &= ~(1u << BMS_FRAME_4280);           // one never arrived
    TEST_ASSERT_FALSE(bms_data_fresh(b, 11000, 5000));

    BmsData none;
    TEST_ASSERT_FALSE(bms_data_fresh(none, 0, 5000));     // nothing since boot
}

// --- Client attributes -----------------------------------------------------------

void test_attribute_published_only_on_change() {
    AttributeTable t;
    TEST_ASSERT_FALSE(attr_pending(t, ClientAttr::InvRunning));  // no value yet
    attr_set_bool(t, ClientAttr::InvRunning, true);
    TEST_ASSERT_TRUE(attr_pending(t, ClientAttr::InvRunning));
    attr_mark_published(t, ClientAttr::InvRunning);
    attr_set_bool(t, ClientAttr::InvRunning, true);
    TEST_ASSERT_FALSE(attr_pending(t, ClientAttr::InvRunning));
    attr_set_bool(t, ClientAttr::InvRunning, false);
    TEST_ASSERT_TRUE(attr_pending(t, ClientAttr::InvRunning));
}

void test_attributes_all_again_after_reconnection() {
    AttributeTable t;
    attr_set_text(t, ClientAttr::SysFwVersion, "v2.0");
    attr_mark_published(t, ClientAttr::SysFwVersion);
    TEST_ASSERT_FALSE(attr_pending(t, ClientAttr::SysFwVersion));
    attr_mark_all_unpublished(t);
    TEST_ASSERT_TRUE(attr_pending(t, ClientAttr::SysFwVersion));
}

void test_client_attributes_from_state() {
    SystemState s;
    s.params = params_defaults();
    AttributeTable t;
    client_attributes_update(s, 1000, "v2.0", t);
    // Nothing answered yet: every sensor flag false, no readings published.
    TEST_ASSERT_FALSE(t.current[(size_t)ClientAttr::InvCommOk].b);
    TEST_ASSERT_FALSE(t.current[(size_t)ClientAttr::BmsDataOk].b);
    TEST_ASSERT_FALSE(attr_pending(t, ClientAttr::InvRunning));
    TEST_ASSERT_FALSE(attr_pending(t, ClientAttr::BmsChargeCutoffV));
    TEST_ASSERT_EQUAL_STRING("", t.current[(size_t)ClientAttr::SysConfigRejected].text);
    TEST_ASSERT_EQUAL_STRING("v2.0", t.current[(size_t)ClientAttr::SysFwVersion].text);
    TEST_ASSERT_EQUAL_FLOAT(0, t.current[(size_t)ClientAttr::SysCanReinits].n);
    s.can_reinits = 2;
    client_attributes_update(s, 1000, "v2.0", t);
    TEST_ASSERT_EQUAL_FLOAT(2, t.current[(size_t)ClientAttr::SysCanReinits].n);
    s.reset_reason = "brownout";
    client_attributes_update(s, 1000, "v2.0", t);
    TEST_ASSERT_EQUAL_STRING("brownout", t.current[(size_t)ClientAttr::SysResetReason].text);
    // Grid settings: nothing until read, then the values.
    TEST_ASSERT_EQUAL((int)AttrType::None,
                      (int)t.current[(size_t)ClientAttr::InvGridReconnectS].type);
    inverter_parse_reconnect_delay(35, s.inverter.grid_config);
    const uint16_t prot[2] = {1, 1};
    inverter_parse_grid_protection(prot, s.inverter.grid_config);
    client_attributes_update(s, 1000, "v2.0", t);
    TEST_ASSERT_EQUAL_FLOAT(35, t.current[(size_t)ClientAttr::InvGridReconnectS].n);
    TEST_ASSERT_TRUE(t.current[(size_t)ClientAttr::InvFvrt].b);
    TEST_ASSERT_EQUAL((int)AttrType::None,
                      (int)t.current[(size_t)ClientAttr::InvReconnectVMaxPct].type);

    health_record(s.inverter.health, true, 3);
    s.inverter.status.running = true;
    s.inverter.status_rx_ms = 900;
    s.bms = bms_received_at(900);
    s.bms.charge_cutoff_v = 400.5f;
    client_attributes_update(s, 1000, "v2.0", t);
    TEST_ASSERT_TRUE(t.current[(size_t)ClientAttr::InvCommOk].b);
    TEST_ASSERT_TRUE(t.current[(size_t)ClientAttr::BmsDataOk].b);
    TEST_ASSERT_TRUE(t.current[(size_t)ClientAttr::InvRunning].b);
    TEST_ASSERT_EQUAL_FLOAT(400.5f, t.current[(size_t)ClientAttr::BmsChargeCutoffV].n);
}

// --- Shared attributes -----------------------------------------------------------

void test_shared_attributes_rejected_are_reported() {
    Params p = params_defaults();
    char rejected[128];
    const SharedAttribute attrs[] = {
        {"grid_import_kw", 40, "40"},
        {"safe_ongrid_kw", 99, "99"},      // out of range
        {"cool_on_c", 25, "25"},             // below cool_off_c (30): inconsistent
        {"V1", 3.2, "3.2"},                  // old key: ignored, not reported
        {"soc_min_pct", NAN, "\"abc\""},     // not a number
    };
    const size_t applied = shared_attributes_apply(p, attrs, 5, rejected, sizeof(rejected));
    TEST_ASSERT_EQUAL(1, applied);
    TEST_ASSERT_EQUAL_FLOAT(40, p.get(ParamId::GridImport));
    TEST_ASSERT_EQUAL_FLOAT(37, p.get(ParamId::SafeOngrid));
    TEST_ASSERT_EQUAL_STRING(
        "safe_ongrid_kw=99 (out of range); cool_on_c=25 (inconsistent); "
        "soc_min_pct=\"abc\" (out of range)",
        rejected);
}

void test_shared_attributes_rejected_text_truncated() {
    Params p = params_defaults();
    char rejected[40];
    const SharedAttribute attrs[] = {
        {"safe_ongrid_kw", 99, "99"},
        {"grid_import_kw", 99, "99"},
    };
    shared_attributes_apply(p, attrs, 2, rejected, sizeof(rejected));
    TEST_ASSERT_EQUAL_STRING("safe_ongrid_kw=99 (out of range)", rejected);
}

void test_shared_attributes_none_rejected() {
    Params p = params_defaults();
    char rejected[64] = "old";
    const SharedAttribute attrs[] = {{"telemetry_period_ms", 30000, "30000"}};
    TEST_ASSERT_EQUAL(1, shared_attributes_apply(p, attrs, 1, rejected, sizeof(rejected)));
    TEST_ASSERT_EQUAL_STRING("", rejected);
}

// --- DNS lookup -------------------------------------------------------------------

void test_dns_answer_accepted() {
    DnsLookup d;
    const uint32_t seq = dns_lookup_begin(d, 1000);
    TEST_ASSERT_EQUAL((int)DnsState::InProgress, (int)d.state);
    dns_lookup_answer(d, seq, 0x0A000001);
    TEST_ASSERT_EQUAL((int)DnsState::Done, (int)d.state);
    TEST_ASSERT_EQUAL_HEX32(0x0A000001, d.ip);
}

void test_dns_failure_and_timeout() {
    DnsLookup d;
    uint32_t seq = dns_lookup_begin(d, 1000);
    dns_lookup_answer(d, seq, 0);  // name not resolved
    TEST_ASSERT_EQUAL((int)DnsState::Failed, (int)d.state);

    dns_lookup_reset(d);
    dns_lookup_begin(d, 2000);
    dns_lookup_tick(d, 6999, 5000);
    TEST_ASSERT_EQUAL((int)DnsState::InProgress, (int)d.state);
    dns_lookup_tick(d, 7000, 5000);  // no answer in 5 s
    TEST_ASSERT_EQUAL((int)DnsState::Failed, (int)d.state);
}

void test_dns_late_answer_ignored() {
    DnsLookup d;
    const uint32_t old_seq = dns_lookup_begin(d, 1000);
    dns_lookup_tick(d, 6000, 5000);  // given up
    dns_lookup_reset(d);
    const uint32_t seq = dns_lookup_begin(d, 7000);
    dns_lookup_answer(d, old_seq, 0x0A000001);  // answer to the abandoned lookup
    TEST_ASSERT_EQUAL((int)DnsState::InProgress, (int)d.state);
    dns_lookup_answer(d, seq, 0x0A000002);
    TEST_ASSERT_EQUAL_HEX32(0x0A000002, d.ip);
    dns_lookup_answer(d, seq, 0x0A000003);  // a second answer changes nothing
    TEST_ASSERT_EQUAL_HEX32(0x0A000002, d.ip);
}

// --- Inverter version -------------------------------------------------------------

void test_inverter_version() {
    uint16_t r[22] = {};
    r[1] = 2;
    r[12] = 0x0102; r[13] = 0x0304;
    r[14] = 0x0A0B; r[15] = 0x0C0D;
    r[17] = 0x0100; r[18] = 0x0000;
    r[19] = 288;
    InverterVersion v;
    inverter_parse_version(r, v);
    char text[96];
    inverter_format_version(v, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("model 2, HW 01020304, DSP 0A0B0C0D, COM 01000000, RTU 288", text);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_telemetry_budget_matches_contract);
    RUN_TEST(test_telemetry_keys_and_values);
    RUN_TEST(test_telemetry_control_limits);
    RUN_TEST(test_bms_fresh_needs_every_frame_recently);
    RUN_TEST(test_attribute_published_only_on_change);
    RUN_TEST(test_attributes_all_again_after_reconnection);
    RUN_TEST(test_client_attributes_from_state);
    RUN_TEST(test_shared_attributes_rejected_are_reported);
    RUN_TEST(test_shared_attributes_rejected_text_truncated);
    RUN_TEST(test_shared_attributes_none_rejected);
    RUN_TEST(test_dns_answer_accepted);
    RUN_TEST(test_dns_failure_and_timeout);
    RUN_TEST(test_dns_late_answer_ignored);
    RUN_TEST(test_inverter_version);
    return UNITY_END();
}
