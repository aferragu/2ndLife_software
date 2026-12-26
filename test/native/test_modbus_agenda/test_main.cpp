// Modbus agenda and device health (docs/firmware.md, section 3).

#include <unity.h>

#include "app/modbus_agenda.h"
#include "logic/device_health.h"

void setUp() {}
void tearDown() {}

namespace {

const AgendaTimes T;  // 1 s, 10 s, 15 s, 3 s, 30 s

// Runs the agenda from `from` to `to` (inclusive) one pass every `step` ms,
// executing whatever comes out; counts executions of `task`.
int count_runs(ModbusAgenda& a, uint32_t from, uint32_t to, uint32_t step,
               ModbusTask task, bool inv_down = false, bool gas_down = false) {
    int n = 0;
    for (uint32_t t = from; t <= to; t += step) {
        agenda_tick(a, t, T, inv_down, gas_down);
        if (agenda_next(a) == task) n++;
    }
    return n;
}

}  // namespace

void test_first_pass_schedules_everything_by_priority() {
    ModbusAgenda a;
    agenda_tick(a, 5000, T, false, false);
    const ModbusTask expected[] = {
        ModbusTask::InvStatus, ModbusTask::InvCondition, ModbusTask::GasBlock,
        ModbusTask::InvAc,     ModbusTask::InvDc,        ModbusTask::InvGrid,
        ModbusTask::InvGridPower, ModbusTask::None,
    };
    for (ModbusTask t : expected) {
        TEST_ASSERT_EQUAL((int)t, (int)agenda_next(a));
    }
}

void test_one_task_per_pass() {
    ModbusAgenda a;
    agenda_tick(a, 0, T, false, false);
    TEST_ASSERT_EQUAL((int)ModbusTask::InvStatus, (int)agenda_next(a));
    TEST_ASSERT_TRUE(agenda_is_pending(a, ModbusTask::InvCondition));
}

void test_status_every_second() {
    ModbusAgenda a;
    // Passes every 100 ms for 10 s: status read once per second.
    TEST_ASSERT_EQUAL(10, count_runs(a, 0, 9999, 100, ModbusTask::InvStatus));
}

void test_gas_every_3_s_and_every_30_s_when_down() {
    ModbusAgenda a;
    TEST_ASSERT_EQUAL(4, count_runs(a, 0, 11999, 100, ModbusTask::GasBlock));
    ModbusAgenda b;
    TEST_ASSERT_EQUAL(2, count_runs(b, 0, 59999, 100, ModbusTask::GasBlock, false, true));
}

void test_measurements_with_telemetry_period() {
    ModbusAgenda a;
    // 60 s with the default 15 s period: at 0, 15, 30 and 45 s.
    TEST_ASSERT_EQUAL(4, count_runs(a, 0, 59999, 100, ModbusTask::InvAc));
}

void test_inverter_down_only_status_every_10_s() {
    ModbusAgenda a;
    agenda_tick(a, 0, T, false, false);  // everything pending
    agenda_tick(a, 100, T, true, false); // inverter goes down
    TEST_ASSERT_FALSE(agenda_is_pending(a, ModbusTask::InvCondition));
    TEST_ASSERT_FALSE(agenda_is_pending(a, ModbusTask::InvAc));
    TEST_ASSERT_FALSE(agenda_is_pending(a, ModbusTask::InvGridPower));

    // 60 s down: at 0, 10, 20, 30, 40 and 50 s, not once per second.
    ModbusAgenda b;
    TEST_ASSERT_EQUAL(6, count_runs(b, 0, 59999, 100, ModbusTask::InvStatus, true));
    ModbusAgenda c;
    TEST_ASSERT_EQUAL(0, count_runs(c, 0, 59999, 100, ModbusTask::InvAc, true));
}

void test_inverter_back_up_status_every_second() {
    // 20 s down, then answering again: back to one status read per second.
    ModbusAgenda a;
    count_runs(a, 0, 19999, 100, ModbusTask::InvStatus, true);
    TEST_ASSERT_EQUAL(10, count_runs(a, 20000, 29999, 100, ModbusTask::InvStatus));
}

void test_slow_passes_do_not_pile_up() {
    // Passes of 3 s (worst case): each task is pending at most once.
    ModbusAgenda a;
    agenda_tick(a, 0, T, false, false);
    for (uint32_t t = 3000; t < 30000; t += 3000) agenda_tick(a, t, T, false, false);
    int n = 0;
    while (agenda_next(a) != ModbusTask::None) n++;
    TEST_ASSERT_EQUAL(7, n);
}

void test_millis_wraparound() {
    ModbusAgenda a;
    const uint32_t start = 0xFFFFFFFFUL - 1500;
    agenda_tick(a, start, T, false, false);
    while (agenda_next(a) != ModbusTask::None) {}
    agenda_tick(a, start + 1000, T, false, false);  // wraps past zero
    TEST_ASSERT_EQUAL((int)ModbusTask::InvStatus, (int)agenda_next(a));
}

void test_version_requested_once_with_lowest_priority() {
    ModbusAgenda a;
    agenda_tick(a, 0, T, false, false);
    agenda_request(a, ModbusTask::InvVersion);
    ModbusTask last = ModbusTask::None;
    for (ModbusTask t = agenda_next(a); t != ModbusTask::None; t = agenda_next(a)) last = t;
    TEST_ASSERT_EQUAL((int)ModbusTask::InvVersion, (int)last);
    agenda_tick(a, 1000, T, false, false);
    TEST_ASSERT_FALSE(agenda_is_pending(a, ModbusTask::InvVersion));
}

void test_health_goes_down_after_limit_and_recovers() {
    DeviceHealth h;
    health_record(h, false, 3);
    health_record(h, false, 3);
    TEST_ASSERT_FALSE(h.down);
    health_record(h, false, 3);
    TEST_ASSERT_TRUE(h.down);
    health_record(h, true, 3);
    TEST_ASSERT_FALSE(h.down);
    TEST_ASSERT_EQUAL(0, h.fail_count);
    TEST_ASSERT_EQUAL(1, h.ok_total);
    TEST_ASSERT_EQUAL(3, h.fail_total);
}

void test_faults_after_status_and_gas_before_measurements() {
    ModbusAgenda a;
    agenda_tick(a, 5000, T, false, false);
    agenda_request(a, ModbusTask::InvFaults);
    agenda_request(a, ModbusTask::InvGridDelay);
    const ModbusTask expected[] = {
        ModbusTask::InvStatus, ModbusTask::InvCondition, ModbusTask::GasBlock,
        ModbusTask::InvFaults, ModbusTask::InvAc,        ModbusTask::InvDc,
        ModbusTask::InvGrid,   ModbusTask::InvGridPower, ModbusTask::InvGridDelay,
        ModbusTask::None,
    };
    for (ModbusTask t : expected) {
        TEST_ASSERT_EQUAL((int)t, (int)agenda_next(a));
    }
}

void test_one_off_reads_dropped_while_inverter_down() {
    ModbusAgenda a;
    agenda_tick(a, 5000, T, false, false);
    agenda_request(a, ModbusTask::InvFaults);
    agenda_request(a, ModbusTask::InvGridProtection);
    agenda_request(a, ModbusTask::InvReconnectLimits);
    agenda_tick(a, 5001, T, true, false);
    TEST_ASSERT_FALSE(agenda_is_pending(a, ModbusTask::InvFaults));
    TEST_ASSERT_FALSE(agenda_is_pending(a, ModbusTask::InvGridProtection));
    TEST_ASSERT_FALSE(agenda_is_pending(a, ModbusTask::InvReconnectLimits));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_first_pass_schedules_everything_by_priority);
    RUN_TEST(test_one_task_per_pass);
    RUN_TEST(test_status_every_second);
    RUN_TEST(test_gas_every_3_s_and_every_30_s_when_down);
    RUN_TEST(test_measurements_with_telemetry_period);
    RUN_TEST(test_inverter_down_only_status_every_10_s);
    RUN_TEST(test_inverter_back_up_status_every_second);
    RUN_TEST(test_slow_passes_do_not_pile_up);
    RUN_TEST(test_millis_wraparound);
    RUN_TEST(test_version_requested_once_with_lowest_priority);
    RUN_TEST(test_health_goes_down_after_limit_and_recovers);
    RUN_TEST(test_faults_after_status_and_gas_before_measurements);
    RUN_TEST(test_one_off_reads_dropped_while_inverter_down);
    return UNITY_END();
}
