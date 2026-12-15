// Inverter writes (firmware.md, section 3; ems_original.md): write table and
// the values written from parameters and control outputs.

#include <unity.h>

#include "app/control.h"
#include "app/inverter_writes.h"
#include "app/state.h"
#include "logic/inverter_registers.h"

void setUp() {}
void tearDown() {}

namespace {

SystemState s;
WriteTable t;
uint32_t now = 0;

// Healthy system after one control cycle (same as test_control).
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
    b.max_charge_a = 50;
    b.max_discharge_a = 81;
    b.temp_cell_max_c = 25;
    b.soh_pct = 100;
    b.current_a = -12.5f;
    b.charge_cutoff_v = 373;
    b.discharge_cutoff_v = 265;
    b.status = BmsStatus::Idle;
    for (int f = 0; f < BMS_FRAME_COUNT; f++) b.rx_ms[f] = now;
    b.received_mask = (1u << BMS_FRAME_COUNT) - 1;
    health_record(s.env.health, true, 3);
    s.env.temp_c = 25;
    health_record(s.gas.health, true, 3);
    s.gas.data.status = GasAlarmStatus::Normal;
    control_tick(s, now);
    inverter_writes_init(t);
    inverter_writes_update(t, s);
}

int index_of(uint16_t reg) {
    for (int i = 0; i < t.count; i++) {
        if (t.entries[i].reg == reg) return i;
    }
    return -1;
}

int16_t value_of(uint16_t reg) { return (int16_t)t.entries[index_of(reg)].value; }

// Writes everything pending (all succeed) and returns the registers on the
// wire, in order.
int write_all(uint16_t* order, int max) {
    int n = 0;
    for (int w = write_next(t, now, true, true); w >= 0 && n < max;
         w = write_next(t, now, true, true)) {
        uint16_t r, v;
        inverter_write_wire(t.entries[w], &r, &v);
        order[n++] = r;
        write_done(t, w, true, now);
    }
    return n;
}

}  // namespace

void test_every_register_fits_in_the_table() {
    healthy();
    // 13 configuration + 11 battery block + 763, 764, 353, power.
    TEST_ASSERT_EQUAL(28, t.count);
    TEST_ASSERT_TRUE(index_of(reg::POWER_ON) >= 0);
}

void test_values_from_outputs_and_parameters() {
    healthy();
    TEST_ASSERT_EQUAL(-350, value_of(reg::GRID_POWER_SETPOINT));  // -grid_import_kw, 35 kW
    TEST_ASSERT_EQUAL(250, value_of(reg::MAX_CHARGE_CURRENT));    // 25 A
    TEST_ASSERT_EQUAL(810, value_of(reg::MAX_DISCHARGE_CURRENT)); // 81 A
    TEST_ASSERT_EQUAL(500, value_of(reg::BMS_SOC));               // 50.0 %
    TEST_ASSERT_EQUAL(500, value_of(reg::BMS_MAX_CHARGE_CURRENT));
    TEST_ASSERT_EQUAL(810, value_of(reg::BMS_MAX_DISCHARGE_CURRENT));
    TEST_ASSERT_EQUAL(500, value_of(reg::BMS_MAX_CHARGE_POWER));  // 50 kW
    TEST_ASSERT_EQUAL(3500, value_of(reg::BMS_VOLTAGE));          // 350.0 V
    TEST_ASSERT_EQUAL(-125, value_of(reg::BMS_CURRENT));          // -12.5 A
    TEST_ASSERT_EQUAL(250, value_of(reg::BMS_TEMPERATURE));       // 25.0 C
    TEST_ASSERT_EQUAL(1000, value_of(reg::BMS_SOH));              // 100.0 %
    TEST_ASSERT_EQUAL(3730, value_of(reg::BMS_CHARGE_CUTOFF_V));
    TEST_ASSERT_EQUAL(2650, value_of(reg::BMS_DISCHARGE_CUTOFF_V));
    TEST_ASSERT_EQUAL(1, value_of(reg::POWER_ON));
    TEST_ASSERT_EQUAL(300, value_of(reg::EMS_TIMEOUT));           // 30 s in 0.1 s
    TEST_ASSERT_EQUAL(10, value_of(reg::BMS_TIMEOUT));
    TEST_ASSERT_EQUAL(0, value_of(reg::AUTO_OFFGRID_DISABLE));    // automatic island
    TEST_ASSERT_EQUAL(2, value_of(reg::OFFGRID_POWER_REG));
}

void test_startup_sequence_ends_with_power_on() {
    healthy();
    uint16_t order[WRITE_TABLE_MAX];
    const int n = write_all(order, WRITE_TABLE_MAX);
    TEST_ASSERT_EQUAL(t.count, n);
    TEST_ASSERT_EQUAL(reg::THREE_PHASE_MODE, order[0]);  // configuration first
    TEST_ASSERT_EQUAL(reg::POWER_ON, order[n - 1]);      // power on last
    // Battery block before the limits, limits before the setpoint.
    int soc = -1, limit = -1, setpoint = -1;
    for (int i = 0; i < n; i++) {
        if (order[i] == reg::BMS_SOC) soc = i;
        if (order[i] == reg::MAX_DISCHARGE_CURRENT) limit = i;
        if (order[i] == reg::GRID_POWER_SETPOINT) setpoint = i;
    }
    TEST_ASSERT_TRUE(soc < limit && limit < setpoint);
}

void test_only_changes_then_refresh_by_period() {
    healthy();
    uint16_t order[WRITE_TABLE_MAX];
    write_all(order, WRITE_TABLE_MAX);
    TEST_ASSERT_EQUAL(-1, write_next(t, now, true, true));  // nothing changed

    // A new setpoint is written at once.
    s.params.values[(size_t)ParamId::GridImport] = 40;
    control_tick(s, now + 500);
    inverter_writes_update(t, s);
    const int sp = write_next(t, now + 500, true, false);
    TEST_ASSERT_EQUAL(index_of(reg::GRID_POWER_SETPOINT), sp);
    write_done(t, sp, true, now + 500);

    // Nothing else until the control refresh, 5 s after the start-up writes.
    TEST_ASSERT_EQUAL(-1, write_next(t, now + 4999, true, false));
    const int w = write_next(t, now + 5000, true, false);
    TEST_ASSERT_TRUE(w >= 0);
    TEST_ASSERT_EQUAL((int)WriteGroup::Control, (int)t.entries[w].group);
}

void test_configuration_not_refreshed_but_rewritten_on_request() {
    healthy();
    uint16_t order[WRITE_TABLE_MAX];
    write_all(order, WRITE_TABLE_MAX);
    int config_writes = 0, power_writes = 0;
    for (uint32_t ms = 100; ms <= 30000; ms += 100) {
        const int w = write_next(t, now + ms, true, false);
        if (w < 0) continue;
        if (t.entries[w].group == WriteGroup::Config) config_writes++;
        if (t.entries[w].reg == reg::POWER_ON) power_writes++;
        write_done(t, w, true, now + ms);
    }
    TEST_ASSERT_EQUAL(0, config_writes);
    TEST_ASSERT_TRUE(power_writes >= 5 && power_writes <= 7);  // every ~5 s

    // The inverter answers again after being down: all the configuration,
    // in table order, before anything else.
    write_invalidate(t, WriteGroup::Config);
    const int first = write_next(t, now + 30000, true, false);
    TEST_ASSERT_EQUAL(reg::THREE_PHASE_MODE, t.entries[first].reg);
    int n = 0;
    for (int w = write_next(t, now + 30000, true, true); w >= 0;
         w = write_next(t, now + 30000, true, true)) {
        TEST_ASSERT_EQUAL((int)WriteGroup::Config, (int)t.entries[w].group);
        write_done(t, w, true, now + 30000);
        n++;
    }
    TEST_ASSERT_EQUAL(13, n);
}

void test_shutdown_writes_651() {
    healthy();
    s.env.temp_c = 61;  // critical temperature
    control_tick(s, now + 1000);
    inverter_writes_update(t, s);
    const WriteEntry& e = t.entries[index_of(reg::POWER_ON)];
    uint16_t r, v;
    inverter_write_wire(e, &r, &v);
    TEST_ASSERT_EQUAL(reg::POWER_OFF, r);
    TEST_ASSERT_EQUAL(1, v);
}

void test_negative_setpoint_on_the_wire() {
    healthy();
    uint16_t r, v;
    inverter_write_wire(t.entries[index_of(reg::GRID_POWER_SETPOINT)], &r, &v);
    TEST_ASSERT_EQUAL_HEX16(0xFEA2, v);  // -350 as int16
}

void test_stale_outputs_not_written() {
    healthy();
    // Control outputs older than 3 s: only configuration and mode go out.
    TEST_ASSERT_FALSE(inverter_outputs_fresh(s, now + 3000));
    for (int w = write_next(t, now, false, true); w >= 0; w = write_next(t, now, false, true)) {
        TEST_ASSERT_TRUE(t.entries[w].group != WriteGroup::Control);
        write_done(t, w, true, now);
    }
}

void test_battery_block_waits_for_valid_bms() {
    s = SystemState();  // no BMS data since boot
    s.params = params_defaults();
    control_tick(s, now);
    inverter_writes_init(t);
    inverter_writes_update(t, s);
    TEST_ASSERT_FALSE(t.entries[index_of(reg::BMS_SOC)].has_value);
    TEST_ASSERT_TRUE(t.entries[index_of(reg::MAX_CHARGE_CURRENT)].has_value);
    TEST_ASSERT_EQUAL(0, value_of(reg::MAX_CHARGE_CURRENT));  // BMS invalid: 0 A
}

void test_bms_invalid_keeps_soc_with_currents_zero() {
    healthy();
    // Frames stop: after bms_timeout_ms the BMS is invalid.
    control_tick(s, now + 6000);
    inverter_writes_update(t, s);
    TEST_ASSERT_TRUE(t.entries[index_of(reg::BMS_SOC)].has_value);
    TEST_ASSERT_EQUAL(500, value_of(reg::BMS_SOC));
    TEST_ASSERT_EQUAL(0, value_of(reg::BMS_MAX_CHARGE_CURRENT));
    TEST_ASSERT_EQUAL(0, value_of(reg::BMS_MAX_DISCHARGE_CURRENT));
    TEST_ASSERT_EQUAL(0, value_of(reg::BMS_CURRENT));
    TEST_ASSERT_EQUAL(0, value_of(reg::MAX_CHARGE_CURRENT));
    TEST_ASSERT_EQUAL(3500, value_of(reg::BMS_VOLTAGE));  // last valid
}

void test_failed_write_does_not_block_the_rest() {
    healthy();
    // The first register is rejected: the next ones go out meanwhile.
    const int first = write_next(t, now, true, true);
    write_done(t, first, false, now);
    const int second = write_next(t, now, true, true);
    TEST_ASSERT_TRUE(second != first);
    // Retried 1 s later, then 2 s after a second failure.
    TEST_ASSERT_EQUAL(first, write_next(t, now + 1000, true, true));
    write_done(t, first, false, now + 1000);
    TEST_ASSERT_TRUE(write_next(t, now + 2999, true, true) != first);
    TEST_ASSERT_EQUAL(first, write_next(t, now + 3000, true, true));
    // A success clears the count.
    write_done(t, first, true, now + 3000);
    TEST_ASSERT_EQUAL(0, t.entries[first].failures);
}

void test_rejected_register_never_holds_power_on() {
    healthy();
    // 6009 always rejected: every other register, power on included, still
    // gets written.
    const int rejected = index_of(reg::BMS_CHARGE_CUTOFF_V);
    bool power_written = false;
    for (uint32_t ms = 0; ms < 5000; ms += 50) {
        const int w = write_next(t, now + ms, true, true);
        if (w < 0) continue;
        write_done(t, w, w != rejected, now + ms);
        if (t.entries[w].reg == reg::POWER_ON) power_written = true;
    }
    TEST_ASSERT_TRUE(power_written);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_every_register_fits_in_the_table);
    RUN_TEST(test_values_from_outputs_and_parameters);
    RUN_TEST(test_startup_sequence_ends_with_power_on);
    RUN_TEST(test_only_changes_then_refresh_by_period);
    RUN_TEST(test_configuration_not_refreshed_but_rewritten_on_request);
    RUN_TEST(test_shutdown_writes_651);
    RUN_TEST(test_negative_setpoint_on_the_wire);
    RUN_TEST(test_stale_outputs_not_written);
    RUN_TEST(test_battery_block_waits_for_valid_bms);
    RUN_TEST(test_bms_invalid_keeps_soc_with_currents_zero);
    RUN_TEST(test_failed_write_does_not_block_the_rest);
    RUN_TEST(test_rejected_register_never_holds_power_on);
    return UNITY_END();
}
