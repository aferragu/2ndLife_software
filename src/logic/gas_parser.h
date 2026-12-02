#pragma once

// Decoding of the gas detector registers (Modbus RTU).
// Pure code: no Arduino or hardware dependencies, tested on the host.
// Each value is an IEEE 754 float spread over two registers (high word first).

#include <stdint.h>

namespace gas_reg {
constexpr uint16_t BLOCK_START = 7000;  // alarm level I set point
constexpr uint16_t BLOCK_COUNT = 16;    // 7000-7015: eight floats
}  // namespace gas_reg

enum class GasAlarmStatus : uint8_t {
    Normal = 0,
    AlarmLevel1 = 1,   // low
    AlarmLevel2 = 2,   // high
    Malfunction = 3,
    OverRange = 4,
    Unknown = 0xFF,
};

struct GasData {
    float alarm1_point = 0;
    float alarm2_point = 0;
    float range = 0;
    float resolution = 0;
    uint8_t unit = 0;       // 0 %VOL, 1 ppm, 2 %LEL, 3 °C
    uint8_t gas_type = 0;
    float concentration = 0;
    GasAlarmStatus status = GasAlarmStatus::Unknown;
};

// Combines two registers (high word first) into a float.
float gas_registers_to_float(uint16_t high, uint16_t low);

// `r` holds gas_reg::BLOCK_COUNT registers starting at gas_reg::BLOCK_START.
void gas_parse_block(const uint16_t* r, GasData& out);
