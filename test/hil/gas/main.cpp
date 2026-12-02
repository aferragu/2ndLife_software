// Bench test: gas detector over Modbus (docs/banco.md, 5).
// Reads the block 7000-7015 every 3 s; shows raw registers and decoded data.

#include "../common.h"
#include "drivers/modbus_io.h"
#include "logic/gas_parser.h"

namespace {

HilTiming timing;
uint32_t last_read_ms = 0;

const char* status_name(GasAlarmStatus s) {
    switch (s) {
        case GasAlarmStatus::Normal: return "normal";
        case GasAlarmStatus::AlarmLevel1: return "ALARM LEVEL 1";
        case GasAlarmStatus::AlarmLevel2: return "ALARM LEVEL 2";
        case GasAlarmStatus::Malfunction: return "malfunction";
        case GasAlarmStatus::OverRange: return "over range";
        default: return "unknown";
    }
}

}  // namespace

void setup() {
    hil_banner("gas detector",
               "Check: the detector answers (address 1, 9600 bps, function 0x03);\n"
               "decoded values make sense (range, unit, concentration near 0 in clean air);\n"
               "if possible, a test gas or the detector's test button raises the alarm status.");
    modbus_init();
}

void loop() {
    const uint32_t now = millis();
    if (now - last_read_ms < 3000) return;
    last_read_ms = now;

    uint16_t r[gas_reg::BLOCK_COUNT];
    uint8_t error = 0;
    const uint32_t t0 = millis();
    const bool ok = modbus_read(ModbusBus::Gas, gas_reg::BLOCK_START, gas_reg::BLOCK_COUNT, r, &error);
    timing.add(millis() - t0, ok);

    Serial.println();
    if (!ok) {
        Serial.printf("  read FAILED: %s\n", modbus_error_str(error));
    } else {
        Serial.print("  raw:");
        for (uint16_t i = 0; i < gas_reg::BLOCK_COUNT; i++) Serial.printf(" %04X", r[i]);
        GasData g;
        gas_parse_block(r, g);
        Serial.printf("\n  alarm points %.2f / %.2f, range %.2f, resolution %.3f, unit %u, gas type %u\n",
                      g.alarm1_point, g.alarm2_point, g.range, g.resolution, g.unit, g.gas_type);
        Serial.printf("  concentration %.3f, status %s\n", g.concentration, status_name(g.status));
    }
    timing.print("timing");
}
