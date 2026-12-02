#include <unity.h>

#include <math.h>
#include <string.h>

#include "app/params.h"

void setUp() {}
void tearDown() {}

void test_defaults_are_valid_and_consistent() {
    const Params p = params_defaults();
    for (size_t i = 0; i < PARAM_COUNT; i++) {
        const ParamId id = (ParamId)i;
        TEST_ASSERT_EQUAL_MESSAGE((int)ParamStatus::Ok,
                                  (int)params_check_value(id, p.values[i]),
                                  param_def(id).key);
    }
    const char* rule = nullptr;
    TEST_ASSERT_TRUE_MESSAGE(params_consistent(p, &rule), rule);
}

void test_storage_keys_fit_nvs_and_are_unique() {
    for (size_t i = 0; i < PARAM_COUNT; i++) {
        const char* k = param_def((ParamId)i).storage_key;
        TEST_ASSERT_TRUE_MESSAGE(strlen(k) <= 15, k);
        for (size_t j = i + 1; j < PARAM_COUNT; j++) {
            TEST_ASSERT_TRUE_MESSAGE(strcmp(k, param_def((ParamId)j).storage_key) != 0, k);
        }
    }
}

void test_agreed_values() {
    const Params p = params_defaults();
    TEST_ASSERT_EQUAL_FLOAT(35, p.get(ParamId::SafeLimitPower));
    TEST_ASSERT_EQUAL_FLOAT(35, p.get(ParamId::LimitPower));  // starts at the safe value
    TEST_ASSERT_EQUAL_FLOAT(25, p.get(ParamId::SafeLimitPowerOffgrid));
    TEST_ASSERT_EQUAL_FLOAT(25, p.get(ParamId::ChargeCurrentA));
    TEST_ASSERT_EQUAL_FLOAT(10, p.get(ParamId::SocMinPct));
    TEST_ASSERT_EQUAL_FLOAT(15, p.get(ParamId::SocMinOffgridPct));
    TEST_ASSERT_EQUAL_FLOAT(5000, p.get(ParamId::BmsTimeoutMs));
    TEST_ASSERT_EQUAL_FLOAT(30000, p.get(ParamId::CloudTimeoutMs));
    TEST_ASSERT_EQUAL_FLOAT(1, p.get(ParamId::InvCfgEmsTimeoutAction));
    TEST_ASSERT_EQUAL_FLOAT(50, p.get(ParamId::BatMaxChargeKw));
    TEST_ASSERT_EQUAL_FLOAT(50, p.get(ParamId::BatMaxDischargeKw));
}

// Inverter configuration written by the original EMS (Modbus captures).
void test_inverter_configuration_matches_original_ems() {
    const Params p = params_defaults();
    TEST_ASSERT_EQUAL_FLOAT(1, p.get(ParamId::InvCfgThreePhaseMode));  // 341
    TEST_ASSERT_EQUAL_FLOAT(0, p.get(ParamId::InvCfgPvSwitch));        // 652
    TEST_ASSERT_EQUAL_FLOAT(0, p.get(ParamId::InvCfgDcdcSwitch));      // 656
    TEST_ASSERT_EQUAL_FLOAT(0, p.get(ParamId::InvCfgLeakageDetect));   // 795
    TEST_ASSERT_EQUAL_FLOAT(1, p.get(ParamId::InvCfgAntiBackflow));    // 873
}

void test_find() {
    ParamId id;
    TEST_ASSERT_TRUE(params_find("safe_limit_power_offgrid", &id));
    TEST_ASSERT_EQUAL((int)ParamId::SafeLimitPowerOffgrid, (int)id);
    TEST_ASSERT_FALSE(params_find("V1", &id));
}

void test_valid_update_is_applied() {
    Params p = params_defaults();
    ParamUpdate u[] = {{"limit_power", 40}};
    TEST_ASSERT_EQUAL(1, params_apply(p, u, 1));
    TEST_ASSERT_EQUAL((int)ParamStatus::Ok, (int)u[0].status);
    TEST_ASSERT_EQUAL_FLOAT(40, p.get(ParamId::LimitPower));
}

void test_out_of_range_and_nan_are_rejected() {
    Params p = params_defaults();
    ParamUpdate u[] = {{"limit_power", 400}, {"safe_limit_power", -1}, {"charge_current_a", NAN}};
    TEST_ASSERT_EQUAL(0, params_apply(p, u, 3));
    for (auto& x : u) TEST_ASSERT_EQUAL((int)ParamStatus::OutOfRange, (int)x.status);
    TEST_ASSERT_EQUAL_FLOAT(35, p.get(ParamId::LimitPower));
    TEST_ASSERT_EQUAL_FLOAT(35, p.get(ParamId::SafeLimitPower));
    TEST_ASSERT_EQUAL_FLOAT(25, p.get(ParamId::ChargeCurrentA));
}

void test_integer_parameter_rejects_decimals() {
    Params p = params_defaults();
    ParamUpdate u[] = {{"soc_min_pct", 12.5}};
    TEST_ASSERT_EQUAL(0, params_apply(p, u, 1));
    TEST_ASSERT_EQUAL((int)ParamStatus::NotInteger, (int)u[0].status);
}

void test_unknown_keys_are_ignored_without_blocking_others() {
    Params p = params_defaults();
    ParamUpdate u[] = {{"V1", 3.3}, {"limit_power", 30}};
    TEST_ASSERT_EQUAL(1, params_apply(p, u, 2));
    TEST_ASSERT_EQUAL((int)ParamStatus::UnknownKey, (int)u[0].status);
    TEST_ASSERT_EQUAL_FLOAT(30, p.get(ParamId::LimitPower));
}

void test_inconsistent_update_is_rejected_and_others_kept() {
    Params p = params_defaults();  // cool_off 30 < cool_on 35
    ParamUpdate u[] = {{"cool_off_c", 40}, {"limit_power", 30}};
    TEST_ASSERT_EQUAL(1, params_apply(p, u, 2));
    TEST_ASSERT_EQUAL((int)ParamStatus::Inconsistent, (int)u[0].status);
    TEST_ASSERT_EQUAL((int)ParamStatus::Ok, (int)u[1].status);
    TEST_ASSERT_EQUAL_FLOAT(30, p.get(ParamId::CoolOffC));
    TEST_ASSERT_EQUAL_FLOAT(30, p.get(ParamId::LimitPower));
    TEST_ASSERT_TRUE(params_consistent(p));
}

// Raising two thresholds together is valid if the result is consistent.
void test_consistent_change_of_several_values() {
    Params p = params_defaults();  // off 30, on 35, pot 50, critical 60
    ParamUpdate u[] = {{"cool_on_c", 45}, {"cool_off_c", 40}};
    TEST_ASSERT_EQUAL(2, params_apply(p, u, 2));
    TEST_ASSERT_EQUAL_FLOAT(45, p.get(ParamId::CoolOnC));
    TEST_ASSERT_EQUAL_FLOAT(40, p.get(ParamId::CoolOffC));
}

// Rejecting one update can break another rule; the loop must settle.
void test_chained_rules_settle_on_a_consistent_set() {
    Params p = params_defaults();  // off 30, on 35, pot 50, critical 60
    // cool_on 55 breaks on < pot (50) and is rejected; then pot 36 alone
    // with on 35 is fine and is kept.
    ParamUpdate u[] = {{"cool_on_c", 55}, {"cool_pot_c", 36}};
    params_apply(p, u, 2);
    TEST_ASSERT_TRUE(params_consistent(p));
    TEST_ASSERT_EQUAL_FLOAT(35, p.get(ParamId::CoolOnC));
}

void test_bms_timeout_must_be_below_inverter_bms_timeout() {
    Params p = params_defaults();  // inverter BMS timeout 10 s
    ParamUpdate u[] = {{"inv_cfg_bms_timeout_s", 5}};  // 5 s is not above 5000 ms
    TEST_ASSERT_EQUAL(0, params_apply(p, u, 1));
    TEST_ASSERT_EQUAL((int)ParamStatus::Inconsistent, (int)u[0].status);
    TEST_ASSERT_EQUAL_FLOAT(10, p.get(ParamId::InvCfgBmsTimeoutS));
}

void test_temperature_protection_capped_at_60() {
    Params p = params_defaults();
    ParamUpdate u[] = {{"cool_critical_c", 61}, {"cool_pot_c", 61}};
    TEST_ASSERT_EQUAL(0, params_apply(p, u, 2));
    TEST_ASSERT_EQUAL((int)ParamStatus::OutOfRange, (int)u[0].status);
    TEST_ASSERT_EQUAL((int)ParamStatus::OutOfRange, (int)u[1].status);
    TEST_ASSERT_EQUAL_FLOAT(60, p.get(ParamId::CoolCriticalC));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_defaults_are_valid_and_consistent);
    RUN_TEST(test_storage_keys_fit_nvs_and_are_unique);
    RUN_TEST(test_agreed_values);
    RUN_TEST(test_inverter_configuration_matches_original_ems);
    RUN_TEST(test_find);
    RUN_TEST(test_valid_update_is_applied);
    RUN_TEST(test_out_of_range_and_nan_are_rejected);
    RUN_TEST(test_integer_parameter_rejects_decimals);
    RUN_TEST(test_unknown_keys_are_ignored_without_blocking_others);
    RUN_TEST(test_inconsistent_update_is_rejected_and_others_kept);
    RUN_TEST(test_consistent_change_of_several_values);
    RUN_TEST(test_chained_rules_settle_on_a_consistent_set);
    RUN_TEST(test_bms_timeout_must_be_below_inverter_bms_timeout);
    RUN_TEST(test_temperature_protection_capped_at_60);
    return UNITY_END();
}
