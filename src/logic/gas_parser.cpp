#include "logic/gas_parser.h"

#include <string.h>

float gas_registers_to_float(uint16_t high, uint16_t low) {
    const uint32_t bits = ((uint32_t)high << 16) | low;
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

void gas_parse_block(const uint16_t* r, GasData& o) {
    // Offsets relative to register 7000; each field takes two registers.
    o.alarm1_point = gas_registers_to_float(r[0], r[1]);
    o.alarm2_point = gas_registers_to_float(r[2], r[3]);
    o.range = gas_registers_to_float(r[4], r[5]);
    o.resolution = gas_registers_to_float(r[6], r[7]);
    o.unit = (uint8_t)gas_registers_to_float(r[8], r[9]);
    o.gas_type = (uint8_t)gas_registers_to_float(r[10], r[11]);
    o.concentration = gas_registers_to_float(r[12], r[13]);

    const float status = gas_registers_to_float(r[14], r[15]);
    o.status = (status >= 0 && status <= 4) ? (GasAlarmStatus)(uint8_t)status
                                            : GasAlarmStatus::Unknown;
}
