// Control scenarios (docs/estados.md, arquitectura.md 4.2, firmware.md 11):
// machines, protections and resolver driven through app/control with a
// simulated system state.

#include <string.h>
#include <unity.h>

#include "app/client_attributes.h"
#include "app/control.h"
#include "app/state.h"

void setUp() {}
void tearDown() {}

namespace {

SystemState s;
uint32_t now = 0;

// Everything healthy: connected to ThingsBoard, grid present, BMS valid at
// 50 % and 350 V, 25 C everywhere, gas normal.
void healthy() {
    s = SystemState();
    s.params = params_defaults();
    now = 100000;

    s.cloud.connected = true;
    s.cloud.config_messages = 1;

    health_record(s.inverter.health, true, 3);
    s.inverter.condition_rx_ms = now;
    s.inverter.grid_present = true;

    BmsData& b = s.bms;
    b.soc_pct = 50;
    b.voltage_v = 350;
    b.current_a = 0;
    b.max_charge_a = 50;
    b.max_discharge_a = 81;
    b.temp_cell_max_c = 25;
    b.status = BmsStatus::Idle;

    health_record(s.env.health, true, 3);
    s.env.temp_c = 25;

    health_record(s.gas.health, true, 3);
    s.gas.data.status = GasAlarmStatus::Normal;
}

// Advances the time by `ms` in steps of 1 s, keeping the BMS frames fresh
// (unless `bms_alive` is false), with one control cycle per step.
void run(uint32_t ms, bool bms_alive = true) {
    for (uint32_t t = 0; t < ms; t += 1000) {
        now += 1000;
        if (bms_alive) {
            for (int f = 0; f < BMS_FRAME_COUNT; f++) s.bms.rx_ms[f] = now;
            s.bms.received_mask = (1u << BMS_FRAME_COUNT) - 1;
        }
        control_tick(s, now);
    }
}

const ControlOutputs& out() { return s.control.outputs; }
const Protections& prot() { return s.control.protections; }

}  // namespace

// --- Normal operation ------------------------------------------------------------

void test_normal_operation() {
    healthy();
    s.params.values[(size_t)ParamId::GridImport] = 40;
    run(1000);
    TEST_ASSERT_EQUAL((int)CloudMode::Connected, (int)s.control.cloud.state);
    TEST_ASSERT_EQUAL((int)GridState::OnGrid, (int)s.control.grid.state);
    TEST_ASSERT_TRUE(out().inverter_on);
    TEST_ASSERT_EQUAL_FLOAT(-40, out().grid_setpoint_kw);
    TEST_ASSERT_EQUAL_FLOAT(25, out().max_charge_a);      // charge_current_a < BMS 50
    TEST_ASSERT_EQUAL_FLOAT(81, out().max_discharge_a);   // BMS 81 < inv_max 90
    TEST_ASSERT_TRUE(out().bms_passthrough_valid);
    TEST_ASSERT_FALSE(out().fans_on);                     // 25 C < cool_on 35
    TEST_ASSERT_FALSE(prot().shutdown());
}

void test_charge_limited_by_bms() {
    healthy();
    s.bms.max_charge_a = 10;
    run(1000);
    TEST_ASSERT_EQUAL_FLOAT(10, out().max_charge_a);
}

// --- A: ThingsBoard ----------------------------------------------------------------

void test_startup_safe_mode_until_attributes() {
    healthy();
    s.params.values[(size_t)ParamId::GridImport] = 40;
    s.cloud.config_messages = 0;  // connected, but no attributes yet
    run(5000);
    TEST_ASSERT_EQUAL((int)CloudMode::Startup, (int)s.control.cloud.state);
    TEST_ASSERT_EQUAL_FLOAT(-35, out().grid_setpoint_kw);  // safe_ongrid_kw
    s.cloud.config_messages = 1;
    run(1000);
    TEST_ASSERT_EQUAL_FLOAT(-40, out().grid_setpoint_kw);
}

void test_cloud_lost_and_back() {
    healthy();
    s.params.values[(size_t)ParamId::GridImport] = 40;
    run(1000);
    s.cloud.connected = false;
    run(30000);  // cloud_timeout_ms 30 s: not yet
    TEST_ASSERT_EQUAL((int)CloudMode::Connected, (int)s.control.cloud.state);
    run(2000);
    TEST_ASSERT_EQUAL((int)CloudMode::NoCloud, (int)s.control.cloud.state);
    TEST_ASSERT_EQUAL_FLOAT(-35, out().grid_setpoint_kw);

    s.cloud.connected = true;  // reconnected, attributes not read again yet
    run(2000);
    TEST_ASSERT_EQUAL((int)CloudMode::NoCloud, (int)s.control.cloud.state);
    s.cloud.config_messages++;
    run(1000);
    TEST_ASSERT_EQUAL((int)CloudMode::Connected, (int)s.control.cloud.state);
    TEST_ASSERT_EQUAL_FLOAT(-40, out().grid_setpoint_kw);
}

void test_short_disconnection_keeps_connected() {
    healthy();
    run(1000);
    s.cloud.connected = false;
    run(10000);
    s.cloud.connected = true;
    run(1000);
    TEST_ASSERT_EQUAL((int)CloudMode::Connected, (int)s.control.cloud.state);
}

// --- B: grid -------------------------------------------------------------------------

void test_island_limits_discharge() {
    healthy();
    s.inverter.grid_present = false;
    run(1000);  // first reading: no confirmation time
    TEST_ASSERT_EQUAL((int)GridState::Island, (int)s.control.grid.state);
    TEST_ASSERT_EQUAL_FLOAT(0, out().grid_setpoint_kw);
    // safe_offgrid_kw 25 kW / 350 V = 71.4 A, below BMS 81 A
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 71.4f, out().max_discharge_a);
    TEST_ASSERT_TRUE(out().inverter_on);
}

void test_micro_outage_ignored() {
    healthy();
    run(1000);
    s.inverter.grid_present = false;
    run(4000);  // offgrid_confirm_ms 5 s
    TEST_ASSERT_EQUAL((int)GridState::OnGrid, (int)s.control.grid.state);
    s.inverter.grid_present = true;
    run(1000);
    s.inverter.grid_present = false;
    run(4000);  // the count started again
    TEST_ASSERT_EQUAL((int)GridState::OnGrid, (int)s.control.grid.state);
    // The count starts at the first cycle that sees no grid: 5 s after it,
    // that is, at the sixth cycle.
    run(2000);
    TEST_ASSERT_EQUAL((int)GridState::Island, (int)s.control.grid.state);
}

void test_inverter_down_grid_unknown() {
    healthy();
    run(1000);
    for (int i = 0; i < 3; i++) health_record(s.inverter.health, false, 3);
    run(1000);
    TEST_ASSERT_EQUAL((int)GridState::Unknown, (int)s.control.grid.state);
    TEST_ASSERT_EQUAL_FLOAT(-35, out().grid_setpoint_kw);  // not island
}

// --- C: protections -------------------------------------------------------------------

void test_bms_invalid_currents_zero() {
    healthy();
    run(1000);
    run(6000, false);  // no frames for more than bms_timeout_ms (5 s)
    TEST_ASSERT_TRUE(prot().bms_invalid);
    TEST_ASSERT_EQUAL_FLOAT(0, out().max_charge_a);
    TEST_ASSERT_EQUAL_FLOAT(0, out().max_discharge_a);
    TEST_ASSERT_FALSE(out().bms_passthrough_valid);
    TEST_ASSERT_TRUE(out().inverter_on);  // limitation, not shutdown
    run(1000);
    TEST_ASSERT_FALSE(prot().bms_invalid);  // back automatically
}

void test_temperature_critical_latch_and_manual_reset() {
    healthy();
    run(1000);
    s.env.temp_c = 61;  // above cool_critical_c 60
    run(1000);
    TEST_ASSERT_TRUE(prot().temp_critical);
    TEST_ASSERT_FALSE(out().inverter_on);
    TEST_ASSERT_TRUE(out().fans_on);

    s.env.temp_c = 40;  // cooled down: still latched
    run(60000);
    TEST_ASSERT_TRUE(prot().temp_critical);
    TEST_ASSERT_FALSE(out().inverter_on);

    s.env.temp_c = 55;  // above cool_pot_c 50: reset rejected
    run(1000);
    TEST_ASSERT_EQUAL((int)ResetResult::StillActive, (int)control_reset(s, "thermal"));
    s.env.temp_c = 45;
    run(1000);
    TEST_ASSERT_EQUAL((int)ResetResult::Done, (int)control_reset(s, "thermal"));
    TEST_ASSERT_TRUE(out().inverter_on);  // at once
    TEST_ASSERT_EQUAL((int)ResetResult::NotLatched, (int)control_reset(s, "thermal"));
}

void test_temperature_from_hottest_cell() {
    healthy();
    s.bms.temp_cell_max_c = 61;  // cabinet at 25, one cell at 61
    run(1000);
    TEST_ASSERT_TRUE(prot().temp_critical);
}

void test_temperature_high_hysteresis() {
    healthy();
    run(1000);
    s.env.temp_c = 51;  // above cool_pot_c 50
    run(1000);
    TEST_ASSERT_TRUE(prot().temp_high);
    TEST_ASSERT_TRUE(out().inverter_on);  // warning only
    s.env.temp_c = 40;
    run(1000);
    TEST_ASSERT_TRUE(prot().temp_high);   // released below cool_off_c 30
    s.env.temp_c = 29;
    run(1000);
    TEST_ASSERT_FALSE(prot().temp_high);
}

void test_gas_latch_and_manual_reset() {
    healthy();
    run(1000);
    s.gas.data.status = GasAlarmStatus::AlarmLevel1;
    run(1000);
    TEST_ASSERT_TRUE(prot().gas);
    TEST_ASSERT_FALSE(out().inverter_on);
    TEST_ASSERT_TRUE(out().fans_on);
    TEST_ASSERT_EQUAL((int)ResetResult::StillActive, (int)control_reset(s, "gas"));

    s.gas.data.status = GasAlarmStatus::Normal;
    run(10000);
    TEST_ASSERT_TRUE(prot().gas);  // latch
    for (int i = 0; i < 3; i++) health_record(s.gas.health, false, 3);  // detector down
    run(1000);
    TEST_ASSERT_EQUAL((int)ResetResult::StillActive, (int)control_reset(s, "gas"));
    health_record(s.gas.health, true, 3);
    run(1000);
    TEST_ASSERT_EQUAL((int)ResetResult::Done, (int)control_reset(s, "gas"));
    TEST_ASSERT_TRUE(out().inverter_on);
}

void test_gas_malfunction_only_reported() {
    healthy();
    s.gas.data.status = GasAlarmStatus::Malfunction;
    run(1000);
    TEST_ASSERT_FALSE(prot().gas);
    TEST_ASSERT_TRUE(out().inverter_on);
}

void test_soc_min_hysteresis() {
    healthy();
    s.bms.soc_pct = 9;  // below soc_min_pct 10
    run(1000);
    TEST_ASSERT_TRUE(prot().soc_min);
    TEST_ASSERT_EQUAL_FLOAT(0, out().max_discharge_a);
    TEST_ASSERT_EQUAL_FLOAT(25, out().max_charge_a);  // charging still allowed
    s.bms.soc_pct = 14;
    run(1000);
    TEST_ASSERT_TRUE(prot().soc_min);
    s.bms.soc_pct = 15;
    run(1000);
    TEST_ASSERT_FALSE(prot().soc_min);
    TEST_ASSERT_EQUAL_FLOAT(81, out().max_discharge_a);
}

void test_low_soc_in_island_shuts_down_until_grid() {
    healthy();
    s.inverter.grid_present = false;
    s.bms.soc_pct = 14;  // below soc_min_offgrid_pct 15
    run(1000);
    TEST_ASSERT_TRUE(prot().soc_min_offgrid);
    TEST_ASSERT_FALSE(out().inverter_on);
    s.bms.soc_pct = 20;  // released only by the grid, not by the SOC
    run(1000);
    TEST_ASSERT_TRUE(prot().soc_min_offgrid);
    s.inverter.grid_present = true;
    run(6000);  // offgrid_confirm_ms from the first cycle with grid
    TEST_ASSERT_EQUAL((int)GridState::OnGrid, (int)s.control.grid.state);
    TEST_ASSERT_FALSE(prot().soc_min_offgrid);
    TEST_ASSERT_TRUE(out().inverter_on);
}

void test_dht_down_fans_on_and_cell_temperature() {
    healthy();
    for (int i = 0; i < 3; i++) health_record(s.env.health, false, 3);
    run(1000);
    TEST_ASSERT_TRUE(prot().dht_down);
    TEST_ASSERT_TRUE(out().fans_on);
    s.bms.temp_cell_max_c = 61;  // still protected by the cell temperature
    run(1000);
    TEST_ASSERT_TRUE(prot().temp_critical);
}

void test_no_temperature_keeps_latch() {
    healthy();
    s.env.temp_c = 61;
    run(1000);
    TEST_ASSERT_TRUE(prot().temp_critical);
    for (int i = 0; i < 3; i++) health_record(s.env.health, false, 3);
    run(6000, false);  // DHT down and BMS invalid: no temperature at all
    TEST_ASSERT_TRUE(prot().temp_critical);
    TEST_ASSERT_EQUAL((int)ResetResult::StillActive, (int)control_reset(s, "thermal"));
}

// --- D: thermal ----------------------------------------------------------------------

void test_fans_follow_thermal_machine() {
    healthy();
    s.env.temp_c = 36;  // above cool_on_c 35
    run(1000);
    TEST_ASSERT_EQUAL((int)ThermalState::Cooling, (int)s.control.thermal.state);
    TEST_ASSERT_TRUE(out().fans_on);
    s.env.temp_c = 31;  // between cool_off and cool_on: stays
    run(1000);
    TEST_ASSERT_TRUE(out().fans_on);
    s.env.temp_c = 29;
    run(1000);
    TEST_ASSERT_FALSE(out().fans_on);
}

// --- E: battery ------------------------------------------------------------------------

void test_battery_state() {
    healthy();
    s.bms.current_a = 5;
    run(1000);
    TEST_ASSERT_EQUAL((int)BatteryState::Charging, (int)s.control.battery);
    s.bms.current_a = -5;
    run(1000);
    TEST_ASSERT_EQUAL((int)BatteryState::Discharging, (int)s.control.battery);
    s.bms.current_a = 1;  // below bat_idle_current_a 2
    run(1000);
    TEST_ASSERT_EQUAL((int)BatteryState::Standby, (int)s.control.battery);
    // This BMS reports sleep whenever it is idle: still STANDBY, and the
    // status does not hide a current.
    s.bms.status = BmsStatus::Sleep;
    s.bms.current_a = 0;
    run(1000);
    TEST_ASSERT_EQUAL((int)BatteryState::Standby, (int)s.control.battery);
    s.bms.current_a = 5;
    run(1000);
    TEST_ASSERT_EQUAL((int)BatteryState::Charging, (int)s.control.battery);
    // Offline only with the BMS data invalid.
    run(6000, false);
    TEST_ASSERT_EQUAL((int)BatteryState::Offline, (int)s.control.battery);
}

// --- Attributes -------------------------------------------------------------------------

void test_every_attribute_has_a_key() {
    for (size_t i = 0; i < CLIENT_ATTR_COUNT; i++) {
        TEST_ASSERT_NOT_NULL(client_attr_key((ClientAttr)i));
    }
}

void test_control_attributes() {
    healthy();
    AttributeTable t;
    client_attributes_update(s, now, "v", t);
    TEST_ASSERT_FALSE(attr_pending(t, ClientAttr::InvShutdown));  // before the first cycle

    s.inverter.grid_present = false;
    s.env.temp_c = 61;
    run(1000);
    client_attributes_update(s, now, "v", t);
    TEST_ASSERT_TRUE(t.current[(size_t)ClientAttr::OffGrid].b);
    TEST_ASSERT_TRUE(t.current[(size_t)ClientAttr::ProtTempCritical].b);
    TEST_ASSERT_TRUE(t.current[(size_t)ClientAttr::InvShutdown].b);
    TEST_ASSERT_FALSE(t.current[(size_t)ClientAttr::SysSafeMode].b);
    TEST_ASSERT_EQUAL_STRING("COOLING", t.current[(size_t)ClientAttr::SysThermalState].text);
    TEST_ASSERT_EQUAL_STRING("STANDBY", t.current[(size_t)ClientAttr::BatState].text);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_normal_operation);
    RUN_TEST(test_charge_limited_by_bms);
    RUN_TEST(test_startup_safe_mode_until_attributes);
    RUN_TEST(test_cloud_lost_and_back);
    RUN_TEST(test_short_disconnection_keeps_connected);
    RUN_TEST(test_island_limits_discharge);
    RUN_TEST(test_micro_outage_ignored);
    RUN_TEST(test_inverter_down_grid_unknown);
    RUN_TEST(test_bms_invalid_currents_zero);
    RUN_TEST(test_temperature_critical_latch_and_manual_reset);
    RUN_TEST(test_temperature_from_hottest_cell);
    RUN_TEST(test_temperature_high_hysteresis);
    RUN_TEST(test_gas_latch_and_manual_reset);
    RUN_TEST(test_gas_malfunction_only_reported);
    RUN_TEST(test_soc_min_hysteresis);
    RUN_TEST(test_low_soc_in_island_shuts_down_until_grid);
    RUN_TEST(test_dht_down_fans_on_and_cell_temperature);
    RUN_TEST(test_no_temperature_keeps_latch);
    RUN_TEST(test_fans_follow_thermal_machine);
    RUN_TEST(test_battery_state);
    RUN_TEST(test_every_attribute_has_a_key);
    RUN_TEST(test_control_attributes);
    return UNITY_END();
}
