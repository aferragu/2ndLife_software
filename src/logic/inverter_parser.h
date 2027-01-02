#pragma once

// Decoding of SinoSoar PCS inverter registers.
// Pure code: no Arduino or hardware dependencies, tested on the host.
// Raw values are the uint16_t words returned by Modbus; signed quantities are
// reinterpreted as int16_t.

#include <stddef.h>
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
    float p_kw = 0;          // total active power; positive = delivering (battery discharging)
    float q_kvar = 0;        // total reactive power
    float pf = 0;            // total power factor
};

struct InverterDc {       // registers 141-143
    float p_kw = 0;   // positive = battery discharging (inverter convention)
    float v = 0;
    float a = 0;      // same sign as p_kw
};

struct GridMeasurements { // registers 170-179 and 192
    float freq_hz = 0;
    float v_a = 0, v_b = 0, v_c = 0;
    float i_a = 0, i_b = 0, i_c = 0;
    float p_kw = 0;   // positive = importing from the grid (register 192 negated)
};

struct InverterVersion {  // registers 0-21
    uint16_t model = 0;      // 2 = SP30HBG2 family
    uint32_t hardware = 0;   // registers 12-13
    uint32_t dsp = 0;        // registers 14-15
    uint32_t com = 0;        // registers 17-18
    uint16_t protocol = 0;   // register 19, RTU protocol version
};

// Grid connection settings, read once after boot (telemetria.md, section 4).
// Each part is valid once its read succeeded.
struct InverterGridConfig {
    bool delay_ok = false;
    uint16_t reconnect_delay_s = 0;   // 786: grid stable this long before reconnecting
    bool protection_ok = false;
    bool island_detection = false;    // 790: anti-islanding
    bool fvrt = false;                // 791: voltage and frequency ride-through
    bool limits_ok = false;
    float reconnect_v_max_pct = 0;    // 890: % of nominal voltage
    float reconnect_v_min_pct = 0;    // 891
    float reconnect_f_max_hz = 0;     // 892: offset from nominal frequency
    float reconnect_f_min_hz = 0;     // 893 (negative)
};

InverterStatus inverter_parse_status(uint16_t reg32);

// `r` holds reg::VERSION_COUNT registers starting at reg::VERSION_START.
void inverter_parse_version(const uint16_t* r, InverterVersion& out);

// Text for the inv_fw_version attribute, e.g.
// "model 2, HW 01020304, DSP 0A0B0C0D, COM 01000000, RTU 288".
void inverter_format_version(const InverterVersion& v, char* out, size_t size);

// Register 52, bit 13 ("grid normal sign"): 1 = grid present.
// The protocol's Chinese column says 1 = normal; the English translation says
// the opposite. To be verified on the equipment (docs/firmware.md).
bool inverter_grid_present(uint16_t reg52);

// `r` holds reg::FAULTS_COUNT registers starting at reg::FAULTS_START. Text
// for an event: the six words in hex, then the names of the grid faults of
// register 52 that are set, e.g.
// "50=0000 51=0000 52=0804 53=0000 54=0000 55=0000: low grid voltage, LVRT fault".
void inverter_format_faults(const uint16_t* r, char* out, size_t size);

void inverter_parse_reconnect_delay(uint16_t reg786, InverterGridConfig& out);
// `r` holds registers 790-791.
void inverter_parse_grid_protection(const uint16_t* r, InverterGridConfig& out);
// `r` holds registers 890-893.
void inverter_parse_reconnect_limits(const uint16_t* r, InverterGridConfig& out);

// `r` holds reg::AC_COUNT registers starting at reg::AC_START.
void inverter_parse_ac(const uint16_t* r, InverterAc& out);

// `r` holds reg::DC_COUNT registers starting at reg::DC_START.
void inverter_parse_dc(const uint16_t* r, InverterDc& out);

// `r` holds reg::GRID_COUNT registers starting at reg::GRID_START;
// `grid_power` is register reg::GRID_POWER.
void inverter_parse_grid(const uint16_t* r, uint16_t grid_power, GridMeasurements& out);
