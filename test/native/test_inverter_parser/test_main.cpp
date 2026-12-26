#include <string.h>
#include <unity.h>

#include "logic/inverter_parser.h"
#include "logic/inverter_registers.h"

namespace {

uint16_t raw(int16_t v) {
    return (uint16_t)v;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_status_bits() {
    // fault, running, off_grid, standby
    const InverterStatus s = inverter_parse_status((1 << 0) | (1 << 2) | (1 << 4) | (1 << 7));
    TEST_ASSERT_TRUE(s.fault);
    TEST_ASSERT_FALSE(s.alarm);
    TEST_ASSERT_TRUE(s.running);
    TEST_ASSERT_FALSE(s.grid_tied);
    TEST_ASSERT_TRUE(s.off_grid);
    TEST_ASSERT_FALSE(s.derating);
    TEST_ASSERT_TRUE(s.standby);
}

void test_grid_present_is_bit_13() {
    TEST_ASSERT_TRUE(inverter_grid_present(1 << 13));
    TEST_ASSERT_FALSE(inverter_grid_present(0xFFFF & ~(1 << 13)));
}

void test_ac_block_offsets_and_signs() {
    uint16_t r[reg::AC_COUNT] = {};
    r[0] = 5001;        // 50.01 Hz
    r[4] = 123;         // 12.3 A
    r[7] = 2301;        // 230.1 V
    r[10] = raw(-1550); // -15.50 kW
    r[22] = raw(-4600); // -46.00 kW
    r[23] = 120;        // 1.20 kvar
    r[25] = 98;         // 0.98
    InverterAc ac;
    inverter_parse_ac(r, ac);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 50.01f, ac.freq_hz);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 12.3f, ac.i_a);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 230.1f, ac.v_a);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -15.5f, ac.p_a_kw);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -46.0f, ac.p_kw);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.2f, ac.q_kvar);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.98f, ac.pf);
}

void test_dc_block() {
    const uint16_t r[reg::DC_COUNT] = {raw(-2050), 5120, raw(-400)};
    InverterDc dc;
    inverter_parse_dc(r, dc);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -20.5f, dc.p_kw);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 512.0f, dc.v);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -40.0f, dc.a);
}

void test_grid_block_and_power() {
    uint16_t r[reg::GRID_COUNT] = {};
    r[0] = 4998;  // 49.98 Hz
    r[4] = 580;   // 58.0 A
    r[6] = 575;   // 57.5 A
    r[7] = 2295;  // 229.5 V
    r[9] = 2310;  // 231.0 V
    GridMeasurements g;
    inverter_parse_grid(r, raw(-3500), g);  // register 192: importing 35 kW
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 49.98f, g.freq_hz);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 58.0f, g.i_a);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 57.5f, g.i_c);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 229.5f, g.v_a);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 231.0f, g.v_c);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 35.0f, g.p_kw);  // import positive
    inverter_parse_grid(r, raw(1200), g);                  // exporting 12 kW
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -12.0f, g.p_kw);
}

void test_faults_text_names_grid_causes() {
    // Register 52: low grid voltage (bit 2), LVRT fault (bit 11) and grid
    // normal sign off (bit 13 = 0); 55 in hex only.
    const uint16_t r[6] = {0x0000, 0x0000, 0x0804, 0x0000, 0x0000, 0x8030};
    char out[128];
    inverter_format_faults(r, out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING(
        "50=0000 51=0000 52=0804 53=0000 54=0000 55=8030: low grid voltage, LVRT fault", out);
}

void test_faults_text_without_causes() {
    const uint16_t r[6] = {0x0000, 0x0010, 0x2000, 0x0000, 0x0000, 0x0000};  // 52: grid normal
    char out[128];
    inverter_format_faults(r, out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("50=0000 51=0010 52=2000 53=0000 54=0000 55=0000", out);
}

void test_faults_text_is_cut_to_the_buffer() {
    const uint16_t r[6] = {0, 0, 0x5FDF, 0, 0, 0};  // every named bit of 52
    char out[64];
    inverter_format_faults(r, out, sizeof(out));
    TEST_ASSERT_EQUAL(63, (int)strlen(out));
}

void test_grid_settings() {
    InverterGridConfig g;
    inverter_parse_reconnect_delay(35, g);
    const uint16_t prot[2] = {1, 0};
    inverter_parse_grid_protection(prot, g);
    const uint16_t lim[4] = {1100, 850, 10, (uint16_t)-250};
    inverter_parse_reconnect_limits(lim, g);
    TEST_ASSERT_TRUE(g.delay_ok && g.protection_ok && g.limits_ok);
    TEST_ASSERT_EQUAL(35, g.reconnect_delay_s);
    TEST_ASSERT_TRUE(g.island_detection);
    TEST_ASSERT_FALSE(g.fvrt);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 110.0f, g.reconnect_v_max_pct);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 85.0f, g.reconnect_v_min_pct);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.10f, g.reconnect_f_max_hz);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, -2.50f, g.reconnect_f_min_hz);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_status_bits);
    RUN_TEST(test_grid_present_is_bit_13);
    RUN_TEST(test_ac_block_offsets_and_signs);
    RUN_TEST(test_dc_block);
    RUN_TEST(test_grid_block_and_power);
    RUN_TEST(test_faults_text_names_grid_causes);
    RUN_TEST(test_faults_text_without_causes);
    RUN_TEST(test_faults_text_is_cut_to_the_buffer);
    RUN_TEST(test_grid_settings);
    return UNITY_END();
}
