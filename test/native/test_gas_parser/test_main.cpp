#include <unity.h>

#include <math.h>
#include <string.h>

#include "logic/gas_parser.h"

namespace {

// Writes a float as two registers, high word first.
void put_float(uint16_t* r, int i, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    r[i] = bits >> 16;
    r[i + 1] = bits & 0xFFFF;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_registers_to_float() {
    TEST_ASSERT_EQUAL_FLOAT(10.0f, gas_registers_to_float(0x4120, 0x0000));
    TEST_ASSERT_EQUAL_FLOAT(-2.5f, gas_registers_to_float(0xC020, 0x0000));
}

void test_block() {
    uint16_t r[gas_reg::BLOCK_COUNT] = {};
    put_float(r, 0, 20.0f);    // alarm level I
    put_float(r, 2, 50.0f);    // alarm level II
    put_float(r, 4, 100.0f);   // range
    put_float(r, 6, 0.1f);     // resolution
    put_float(r, 8, 2.0f);     // %LEL
    put_float(r, 10, 11.0f);   // LEL
    put_float(r, 12, 23.4f);   // concentration
    put_float(r, 14, 2.0f);    // alarm level II
    GasData g;
    gas_parse_block(r, g);
    TEST_ASSERT_EQUAL_FLOAT(20.0f, g.alarm1_point);
    TEST_ASSERT_EQUAL_FLOAT(50.0f, g.alarm2_point);
    TEST_ASSERT_EQUAL_FLOAT(100.0f, g.range);
    TEST_ASSERT_EQUAL_UINT8(2, g.unit);
    TEST_ASSERT_EQUAL_UINT8(11, g.gas_type);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 23.4f, g.concentration);
    TEST_ASSERT_EQUAL((int)GasAlarmStatus::AlarmLevel2, (int)g.status);
}

void test_invalid_status_is_unknown() {
    uint16_t r[gas_reg::BLOCK_COUNT] = {};
    put_float(r, 14, 9.0f);
    GasData g;
    gas_parse_block(r, g);
    TEST_ASSERT_EQUAL((int)GasAlarmStatus::Unknown, (int)g.status);

    put_float(r, 14, NAN);
    gas_parse_block(r, g);
    TEST_ASSERT_EQUAL((int)GasAlarmStatus::Unknown, (int)g.status);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_registers_to_float);
    RUN_TEST(test_block);
    RUN_TEST(test_invalid_status_is_unknown);
    return UNITY_END();
}
