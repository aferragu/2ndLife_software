// Bench test: inverter over Modbus, reads only (docs/banco.md, 6).
// Every 2 s reads registers 32 and 52, and every 10 s the AC, DC and grid
// blocks; the version block once. Shows the time of each transaction.

#include "../common.h"
#include "drivers/modbus_io.h"
#include "logic/inverter_parser.h"
#include "logic/inverter_registers.h"

namespace {

HilTiming timing;
bool version_done = false;
uint32_t last_status_ms = 0;
uint32_t last_blocks_ms = 0;

// One read, with its time and result.
bool read(uint16_t reg, uint16_t count, uint16_t* out, const char* what) {
    uint8_t error = 0;
    const uint32_t t0 = millis();
    const bool ok = modbus_read(ModbusBus::Inverter, reg, count, out, &error);
    const uint32_t ms = millis() - t0;
    timing.add(ms, ok);
    if (!ok) Serial.printf("  %s: FAILED after %lu ms (%s)\n", what, (unsigned long)ms,
                           modbus_error_str(error));
    return ok;
}

void read_status() {
    uint16_t r32, r52;
    Serial.println();
    if (read(reg::STATUS, 1, &r32, "register 32")) {
        const InverterStatus st = inverter_parse_status(r32);
        Serial.printf("  reg 32 = 0x%04X: fault %d alarm %d running %d grid-tied %d off-grid %d "
                      "derating %d standby %d\n",
                      r32, st.fault, st.alarm, st.running, st.grid_tied, st.off_grid, st.derating,
                      st.standby);
    }
    if (read(reg::CONDITION, 1, &r52, "register 52")) {
        Serial.printf("  reg 52 = 0x%04X: bit 13 = %d -> grid present %d (Chinese column)\n", r52,
                      (r52 >> 13) & 1, inverter_grid_present(r52));
    }
}

void read_blocks() {
    uint16_t r[reg::AC_COUNT];
    if (read(reg::AC_START, reg::AC_COUNT, r, "AC block")) {
        InverterAc ac;
        inverter_parse_ac(r, ac);
        Serial.printf("  AC: %.2f Hz, %.1f/%.1f/%.1f V, %.1f/%.1f/%.1f A, P %.2f kW, Q %.2f kvar, "
                      "PF %.2f\n",
                      ac.freq_hz, ac.v_a, ac.v_b, ac.v_c, ac.i_a, ac.i_b, ac.i_c, ac.p_kw,
                      ac.q_kvar, ac.pf);
    }
    if (read(reg::DC_START, reg::DC_COUNT, r, "DC block")) {
        InverterDc dc;
        inverter_parse_dc(r, dc);
        Serial.printf("  DC: %.2f kW, %.1f V, %.1f A\n", dc.p_kw, dc.v, dc.a);
    }
    uint16_t grid_block[reg::GRID_COUNT];
    uint16_t grid_power;
    if (read(reg::GRID_START, reg::GRID_COUNT, grid_block, "grid block") &&
        read(reg::GRID_POWER, 1, &grid_power, "register 192")) {
        GridMeasurements g;
        inverter_parse_grid(grid_block, grid_power, g);
        Serial.printf("  grid: %.2f Hz, %.1f/%.1f/%.1f V, %.1f/%.1f/%.1f A, P %.2f kW\n", g.freq_hz,
                      g.v_a, g.v_b, g.v_c, g.i_a, g.i_b, g.i_c, g.p_kw);
    }
    timing.print("timing");
}

}  // namespace

void setup() {
    hil_banner("inverter (reads only)",
               "Check: every read answers; transaction times (expected tens of ms);\n"
               "the version block; register 52 bit 13 = 1 with grid and 0 without it.\n"
               "Nothing is written to the inverter.");
    modbus_init();
}

void loop() {
    const uint32_t now = millis();
    if (!version_done) {
        version_done = true;
        uint16_t v[reg::VERSION_COUNT];
        if (read(reg::VERSION_START, reg::VERSION_COUNT, v, "version block")) {
            InverterVersion ver;
            inverter_parse_version(v, ver);
            char text[96];
            inverter_format_version(ver, text, sizeof(text));
            Serial.printf("  version: %s\n", text);
        }
    }
    if (now - last_status_ms >= 2000) {
        last_status_ms = now;
        read_status();
    }
    if (now - last_blocks_ms >= 10000) {
        last_blocks_ms = now;
        read_blocks();
    }
}
