#include "logic/inverter_parser.h"

#include <stdio.h>
#include "logic/inverter_registers.h"

namespace {

float s16(uint16_t raw, float factor) {
    return (int16_t)raw * factor;
}

bool bit(uint16_t value, int n) {
    return (value >> n) & 1;
}

}  // namespace

InverterStatus inverter_parse_status(uint16_t s) {
    InverterStatus o;
    o.fault = bit(s, 0);
    o.alarm = bit(s, 1);
    o.running = bit(s, 2);
    o.grid_tied = bit(s, 3);
    o.off_grid = bit(s, 4);
    o.derating = bit(s, 5);
    o.standby = bit(s, 7);
    return o;
}

bool inverter_grid_present(uint16_t reg52) {
    return bit(reg52, 13);
}

void inverter_parse_ac(const uint16_t* r, InverterAc& o) {
    // Offsets relative to register 100.
    o.freq_hz = s16(r[0], scale::FREQ_HZ);
    // r[1..3]: line voltages, not used
    o.i_a = s16(r[4], scale::CURRENT_A);
    o.i_b = s16(r[5], scale::CURRENT_A);
    o.i_c = s16(r[6], scale::CURRENT_A);
    o.v_a = s16(r[7], scale::VOLTAGE_V);
    o.v_b = s16(r[8], scale::VOLTAGE_V);
    o.v_c = s16(r[9], scale::VOLTAGE_V);
    o.p_a_kw = s16(r[10], scale::POWER_KW);
    o.p_b_kw = s16(r[11], scale::POWER_KW);
    o.p_c_kw = s16(r[12], scale::POWER_KW);
    // r[13..18]: reactive and apparent power per phase; r[19..21]: power factor per phase
    o.p_kw = s16(r[22], scale::POWER_KW);
    o.q_kvar = s16(r[23], scale::REACTIVE_KVAR);
    // r[24]: total apparent power
    o.pf = s16(r[25], scale::POWER_FACTOR);
}

void inverter_parse_dc(const uint16_t* r, InverterDc& o) {
    // Offsets relative to register 141.
    o.p_kw = s16(r[0], scale::POWER_KW);
    o.v = s16(r[1], scale::VOLTAGE_V);
    o.a = s16(r[2], scale::CURRENT_A);
}

void inverter_parse_grid(const uint16_t* r, uint16_t grid_power, GridMeasurements& o) {
    // Offsets relative to register 170.
    o.freq_hz = s16(r[0], scale::FREQ_HZ);
    // r[1..3]: line voltages, not used
    o.i_a = s16(r[4], scale::CURRENT_A);
    o.i_b = s16(r[5], scale::CURRENT_A);
    o.i_c = s16(r[6], scale::CURRENT_A);
    o.v_a = s16(r[7], scale::VOLTAGE_V);
    o.v_b = s16(r[8], scale::VOLTAGE_V);
    o.v_c = s16(r[9], scale::VOLTAGE_V);
    // Register 192 is negative when importing (bench, 9 Dec: -9.0 kW while
    // charging from the grid). Published with import positive: telemetria.md,
    // section on signs.
    o.p_kw = -s16(grid_power, scale::POWER_KW);
}

namespace {
uint32_t u32(const uint16_t* r, int i) { return ((uint32_t)r[i] << 16) | r[i + 1]; }
}  // namespace

void inverter_parse_version(const uint16_t* r, InverterVersion& out) {
    out.model = r[1];
    out.hardware = u32(r, 12);
    out.dsp = u32(r, 14);
    out.com = u32(r, 17);
    out.protocol = r[19];
}

void inverter_format_version(const InverterVersion& v, char* out, size_t size) {
    snprintf(out, size, "model %u, HW %08lX, DSP %08lX, COM %08lX, RTU %u",
             (unsigned)v.model, (unsigned long)v.hardware, (unsigned long)v.dsp,
             (unsigned long)v.com, (unsigned)v.protocol);
}

void inverter_format_faults(const uint16_t* r, char* out, size_t size) {
    // Register 52, the bits that say why the grid was dropped. Bit 13 (grid
    // normal sign) is the state itself, not a cause; 5 and 15 are unnamed.
    static const char* const NAMES_52[16] = {
        "low grid frequency", "high grid frequency", "low grid voltage",
        "high grid voltage", "grid reverse sequence", nullptr,
        "voltage fast detection", "island failure", "overcurrent",
        "N line overcurrent", "inductor overcurrent", "LVRT fault", "HVRT fault",
        nullptr, "leakage current", nullptr,
    };
    int n = snprintf(out, size, "50=%04X 51=%04X 52=%04X 53=%04X 54=%04X 55=%04X",
                     r[0], r[1], r[2], r[3], r[4], r[5]);
    bool first = true;
    for (int b = 0; b < 16 && n > 0 && (size_t)n < size; b++) {
        if (NAMES_52[b] == nullptr || !bit(r[2], b)) continue;
        n += snprintf(out + n, size - n, "%s%s", first ? ": " : ", ", NAMES_52[b]);
        first = false;
    }
}

void inverter_parse_reconnect_delay(uint16_t reg786, InverterGridConfig& out) {
    out.reconnect_delay_s = reg786;
    out.delay_ok = true;
}

void inverter_parse_grid_protection(const uint16_t* r, InverterGridConfig& out) {
    out.island_detection = r[0] != 0;
    out.fvrt = r[1] != 0;
    out.protection_ok = true;
}

void inverter_parse_reconnect_limits(const uint16_t* r, InverterGridConfig& out) {
    out.reconnect_v_max_pct = r[0] * 0.1f;  // 0.001 x Vnom
    out.reconnect_v_min_pct = r[1] * 0.1f;
    out.reconnect_f_max_hz = s16(r[2], 0.01f);
    out.reconnect_f_min_hz = s16(r[3], 0.01f);
    out.limits_ok = true;
}
