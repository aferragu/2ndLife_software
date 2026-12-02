#include <unity.h>

#include "logic/bms_parser.h"

namespace {

uint32_t ext(uint32_t id) {
    return id | CAN_EXTENDED_FLAG;
}

// Little-endian 16-bit value at position i.
void put16(uint8_t* d, int i, uint16_t v) {
    d[i] = v & 0xFF;
    d[i + 1] = v >> 8;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_4210_voltage_current_soc_soh() {
    uint8_t d[8] = {};
    put16(d, 0, 5123);   // 512.3 V
    put16(d, 2, 30250);  // 3025.0 - 3000 = +25.0 A (charging)
    d[6] = 87;
    d[7] = 98;
    BmsData bms;
    TEST_ASSERT_TRUE(bms_parse_frame(ext(0x4210), d, 8, 1000, bms));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 512.3f, bms.voltage_v);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 25.0f, bms.current_a);
    TEST_ASSERT_EQUAL_FLOAT(87, bms.soc_pct);
    TEST_ASSERT_EQUAL_FLOAT(98, bms.soh_pct);
    TEST_ASSERT_EQUAL_UINT32(1000, bms.rx_ms[BMS_FRAME_4210]);
    TEST_ASSERT_TRUE(bms_frame_received(bms, BMS_FRAME_4210));
    TEST_ASSERT_FALSE(bms_frame_received(bms, BMS_FRAME_4220));
}

void test_4210_negative_current_is_discharge() {
    uint8_t d[8] = {};
    put16(d, 2, 29500);  // 2950.0 - 3000 = -50.0 A
    BmsData bms;
    TEST_ASSERT_TRUE(bms_parse_frame(ext(0x4210), d, 8, 0, bms));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -50.0f, bms.current_a);
}

void test_4220_limits() {
    uint8_t d[8] = {};
    put16(d, 0, 5760);   // 576.0 V
    put16(d, 2, 4320);   // 432.0 V
    put16(d, 4, 30500);  // 50.0 A
    put16(d, 6, 31000);  // 100.0 A
    BmsData bms;
    TEST_ASSERT_TRUE(bms_parse_frame(ext(0x4220), d, 8, 0, bms));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 576.0f, bms.charge_cutoff_v);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 432.0f, bms.discharge_cutoff_v);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, bms.max_charge_a);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, bms.max_discharge_a);
}

void test_4230_cell_voltages() {
    uint8_t d[8] = {};
    put16(d, 0, 3345);  // 3.345 V
    put16(d, 2, 3298);  // 3.298 V
    BmsData bms;
    TEST_ASSERT_TRUE(bms_parse_frame(ext(0x4230), d, 8, 0, bms));
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 3.345f, bms.cell_v_max);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 3.298f, bms.cell_v_min);
}

void test_4240_cell_temperatures_below_zero() {
    uint8_t d[8] = {};
    put16(d, 0, 1325);  // 132.5 - 100 = 32.5 °C
    put16(d, 2, 950);   // 95.0 - 100 = -5.0 °C
    BmsData bms;
    TEST_ASSERT_TRUE(bms_parse_frame(ext(0x4240), d, 8, 0, bms));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 32.5f, bms.temp_cell_max_c);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -5.0f, bms.temp_cell_min_c);
}

void test_4250_status_values() {
    const BmsStatus expected[] = {BmsStatus::Sleep, BmsStatus::Charge,
                                  BmsStatus::Discharge, BmsStatus::Idle};
    for (uint8_t s = 0; s < 4; s++) {
        uint8_t d[8] = {s};
        BmsData bms;
        TEST_ASSERT_TRUE(bms_parse_frame(ext(0x4250), d, 8, 0, bms));
        TEST_ASSERT_EQUAL((int)expected[s], (int)bms.status);
    }
    uint8_t reserved[8] = {5};
    BmsData bms;
    bms_parse_frame(ext(0x4250), reserved, 8, 0, bms);
    TEST_ASSERT_EQUAL((int)BmsStatus::Unknown, (int)bms.status);
}

// v1 compared (byte & 0x10) == 1, which is never true.
void test_4250_balance_and_force_charge_bits() {
    uint8_t d[8] = {0x10 | 0x08 | 0x01};
    BmsData bms;
    TEST_ASSERT_TRUE(bms_parse_frame(ext(0x4250), d, 8, 0, bms));
    TEST_ASSERT_TRUE(bms.balance_charge_request);
    TEST_ASSERT_TRUE(bms.force_charge_request);
    TEST_ASSERT_EQUAL((int)BmsStatus::Charge, (int)bms.status);
}

void test_4250_fault_alarm_protection() {
    uint8_t d[8] = {};
    d[3] = 0x21;
    put16(d, 4, 0x0300);
    put16(d, 6, 0x8001);
    BmsData bms;
    TEST_ASSERT_TRUE(bms_parse_frame(ext(0x4250), d, 8, 0, bms));
    TEST_ASSERT_EQUAL_HEX8(0x21, bms.fault);
    TEST_ASSERT_EQUAL_HEX16(0x0300, bms.alarm);
    TEST_ASSERT_EQUAL_HEX16(0x8001, bms.protection);
}

// v1 never set discharge_forbidden.
void test_4280_forbidden_flags_and_heartbeat() {
    uint8_t d[8] = {0x00, 0xAA, 42};
    BmsData bms;
    TEST_ASSERT_TRUE(bms_parse_frame(ext(0x4280), d, 8, 0, bms));
    TEST_ASSERT_FALSE(bms.charge_forbidden);
    TEST_ASSERT_TRUE(bms.discharge_forbidden);
    TEST_ASSERT_EQUAL_UINT8(42, bms.heartbeat);

    uint8_t both[8] = {0xAA, 0xAA};
    bms_parse_frame(ext(0x4280), both, 8, 0, bms);
    TEST_ASSERT_TRUE(bms.charge_forbidden);
    TEST_ASSERT_TRUE(bms.discharge_forbidden);
}

// v1 compared the ID exactly against 0x4210, so only address 0 worked.
void test_battery_address_is_masked() {
    uint8_t d[8] = {};
    d[6] = 55;
    BmsData bms;
    TEST_ASSERT_TRUE(bms_parse_frame(ext(0x4213), d, 8, 0, bms));
    TEST_ASSERT_EQUAL_FLOAT(55, bms.soc_pct);
    TEST_ASSERT_EQUAL_UINT8(3, bms.address);
}

void test_rejected_frames_leave_data_untouched() {
    uint8_t d[8] = {};
    d[6] = 77;
    BmsData bms;
    TEST_ASSERT_FALSE(bms_parse_frame(0x4210, d, 8, 0, bms));      // standard ID
    TEST_ASSERT_FALSE(bms_parse_frame(ext(0x4210), d, 7, 0, bms)); // short frame
    TEST_ASSERT_FALSE(bms_parse_frame(ext(0x4260), d, 8, 0, bms)); // not parsed
    TEST_ASSERT_FALSE(bms_parse_frame(ext(0x1234), d, 8, 0, bms)); // not a BMS ID
    TEST_ASSERT_EQUAL_FLOAT(0, bms.soc_pct);
    TEST_ASSERT_EQUAL_UINT8(0, bms.received_mask);
}

// Values seen on the test bench (2026-12-02), battery idle: raw current
// 30000 must give exactly 0 A, not a tiny positive value. (The original
// error came from the ESP32's fused multiply-add and does not show on the
// PC; this test pins down the exact result.)
void test_bench_frame_idle_current_is_exactly_zero() {
    BmsData b;
    // 0x4210: 346.5 V, 0.0 A, temperature 25.0 C, SOC 99, SOH 100
    const uint8_t d[8] = {0x89, 0x0D, 0x30, 0x75, 0xE2, 0x04, 99, 100};
    TEST_ASSERT_TRUE(bms_parse_frame(0x4210 | CAN_EXTENDED_FLAG, d, 8, 1000, b));
    TEST_ASSERT_TRUE(b.current_a == 0.0f);
    TEST_ASSERT_EQUAL_FLOAT(346.5f, b.voltage_v);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_4210_voltage_current_soc_soh);
    RUN_TEST(test_4210_negative_current_is_discharge);
    RUN_TEST(test_4220_limits);
    RUN_TEST(test_4230_cell_voltages);
    RUN_TEST(test_4240_cell_temperatures_below_zero);
    RUN_TEST(test_4250_status_values);
    RUN_TEST(test_4250_balance_and_force_charge_bits);
    RUN_TEST(test_4250_fault_alarm_protection);
    RUN_TEST(test_4280_forbidden_flags_and_heartbeat);
    RUN_TEST(test_battery_address_is_masked);
    RUN_TEST(test_rejected_frames_leave_data_untouched);
    RUN_TEST(test_bench_frame_idle_current_is_exactly_zero);
    return UNITY_END();
}
