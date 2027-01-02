#pragma once

// Modbus register map of the SinoSoar PCS inverter.
// Source: PCS Modbus Communication Protocol V2.0 (Data Table 1).
// The inverter accepts function 0x03 (read) and 0x06 (write single register).

#include <stdint.h>

namespace reg {

// --- Read: identification --------------------------------------------------
constexpr uint16_t VERSION_START = 0;   // 0-21: model and firmware versions
constexpr uint16_t VERSION_COUNT = 22;

// --- Read: state ---------------------------------------------------------
constexpr uint16_t STATUS = 32;      // bit field, see inverter_parse_status()
constexpr uint16_t CONDITION = 52;   // bit 13: grid present
constexpr uint16_t FAULTS_START = 50; // 50-55: fault and grid status bits
constexpr uint16_t FAULTS_COUNT = 6;

// --- Read: grid connection settings (sheet "Grid connection protocol") ---
constexpr uint16_t GRID_RECONNECT_DELAY = 786;  // s
constexpr uint16_t GRID_PROTECTION_START = 790; // 790 island detection, 791 FVRT
constexpr uint16_t GRID_PROTECTION_COUNT = 2;
constexpr uint16_t RECONNECT_LIMITS_START = 890; // 890-893: voltage and frequency window
constexpr uint16_t RECONNECT_LIMITS_COUNT = 4;

// --- Read: measurements --------------------------------------------------
constexpr uint16_t AC_START = 100;   // 100-125: inverter AC side
constexpr uint16_t AC_COUNT = 26;
constexpr uint16_t DC_START = 141;   // 141-143: DC (battery) side
constexpr uint16_t DC_COUNT = 3;
constexpr uint16_t GRID_START = 170; // 170-179: grid side
constexpr uint16_t GRID_COUNT = 10;
constexpr uint16_t GRID_POWER = 192; // total grid power

// --- Write: operation ----------------------------------------------------
constexpr uint16_t POWER_ON = 650;           // write 1 to start
constexpr uint16_t POWER_OFF = 651;          // write 1 to stop
constexpr uint16_t AUTO_OFFGRID_DISABLE = 655; // 1 = no automatic switch to island (v1 used it)
constexpr uint16_t GRID_POWER_SETPOINT = 353;// kW, 0.1 kW; negative = import from grid.
                                             // A target, not a cap: without load, the
                                             // surplus charges the battery up to 764
constexpr uint16_t MAX_DISCHARGE_CURRENT = 763;  // A, 0.1 A
constexpr uint16_t MAX_CHARGE_CURRENT = 764;     // A, 0.1 A

// --- Write: battery data from the EMS (inverter as BMS slave) -------------
constexpr uint16_t BMS_VOLTAGE = 6000;
constexpr uint16_t BMS_CURRENT = 6001;
constexpr uint16_t BMS_TEMPERATURE = 6002;
constexpr uint16_t BMS_SOC = 6003;
constexpr uint16_t BMS_SOH = 6004;
constexpr uint16_t BMS_MAX_CHARGE_CURRENT = 6005;
constexpr uint16_t BMS_MAX_DISCHARGE_CURRENT = 6006;
constexpr uint16_t BMS_MAX_CHARGE_POWER = 6007;     // kW, 0.1 kW
constexpr uint16_t BMS_MAX_DISCHARGE_POWER = 6008;  // kW, 0.1 kW
constexpr uint16_t BMS_CHARGE_CUTOFF_V = 6009;      // V, 0.1 V
constexpr uint16_t BMS_DISCHARGE_CUTOFF_V = 6010;   // V, 0.1 V

// --- Write: configuration --------------------------------------------------
constexpr uint16_t BMS_TIMEOUT = 324;          // s, 0 = disabled
constexpr uint16_t BMS_MASTER_SLAVE = 329;     // 1 = inverter takes battery data from 6000+
constexpr uint16_t EMS_TIMEOUT = 331;          // 0.1 s, 0 = disabled
constexpr uint16_t BMS_POWER_SCHEDULING = 334; // 1 = power limited by the BMS
constexpr uint16_t EMS_TIMEOUT_ACTION = 339;   // 0 standby, 1 power off
constexpr uint16_t THREE_PHASE_MODE = 341;     // 0 total, 1 per phase
constexpr uint16_t OFFGRID_POWER_REG = 351;    // the original EMS writes 2 (undocumented value)
constexpr uint16_t PV_SWITCH = 652;            // the original EMS writes 0
constexpr uint16_t DCDC_SWITCH = 656;          // the original EMS writes 0
constexpr uint16_t GRID_DISPATCH_MODE = 758;   // 0 AC constant power
constexpr uint16_t LEAKAGE_DETECT = 795;
constexpr uint16_t FEATURE_FLAGS = 873;        // bit 0: anti-backflow

}  // namespace reg

// Scale factors: physical value = raw (int16) * scale.
namespace scale {
constexpr float FREQ_HZ = 0.01f;
constexpr float VOLTAGE_V = 0.1f;
constexpr float CURRENT_A = 0.1f;
constexpr float POWER_KW = 0.01f;
constexpr float REACTIVE_KVAR = 0.01f;
constexpr float POWER_FACTOR = 0.01f;
constexpr float SETPOINT_KW = 0.1f;    // register 353
constexpr float CURRENT_LIMIT_A = 0.1f; // registers 763, 764, 6005, 6006
constexpr float POWER_LIMIT_KW = 0.1f;  // registers 6007, 6008
}  // namespace scale
