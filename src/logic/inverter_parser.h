#pragma once

// Decoding of SinoSoar PCS inverter registers.
// Pure code: no Arduino or hardware dependencies, tested on the host.
// Raw values are the uint16_t words returned by Modbus; signed quantities are
// reinterpreted as int16_t.

#include <stdint.h>

struct InverterStatus {   // register 32
    bool fault = false;      // bit 0
    bool alarm = false;      // bit 1
    bool running = false;    // bit 2
    bool grid_tied = false;  // bit 3
    bool off_grid = false;   // bit 4
    bool derating = false;   // bit 5
    bool standby = false;    // bit 7
};

struct InverterAc {       // registers 100-125
    float freq_hz = 0;
    float v_a = 0, v_b = 0, v_c = 0;
    float i_a = 0, i_b = 0, i_c = 0;
    float p_a_kw = 0, p_b_kw = 0, p_c_kw = 0;
    float p_kw = 0;          // total active power
    float q_kvar = 0;        // total reactive power
    float pf = 0;            // total power factor
};

struct InverterDc {       // registers 141-143
    float p_kw = 0;
    float v = 0;
    float a = 0;
};

struct GridMeasurements { // registers 170-179 and 192
    float freq_hz = 0;
    float v_a = 0, v_b = 0, v_c = 0;
    float i_a = 0, i_b = 0, i_c = 0;
    float p_kw = 0;
};

InverterStatus inverter_parse_status(uint16_t reg32);

// Register 52, bit 13 ("grid normal sign"): 1 = grid present.
// The protocol's Chinese column says 1 = normal; the English translation says
// the opposite. To be verified on the equipment (docs/firmware.md).
bool inverter_grid_present(uint16_t reg52);

// `r` holds reg::AC_COUNT registers starting at reg::AC_START.
void inverter_parse_ac(const uint16_t* r, InverterAc& out);

// `r` holds reg::DC_COUNT registers starting at reg::DC_START.
void inverter_parse_dc(const uint16_t* r, InverterDc& out);

// `r` holds reg::GRID_COUNT registers starting at reg::GRID_START;
// `grid_power` is register reg::GRID_POWER.
void inverter_parse_grid(const uint16_t* r, uint16_t grid_power, GridMeasurements& out);
