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
