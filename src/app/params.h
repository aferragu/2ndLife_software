#pragma once

// Shared attributes received from ThingsBoard (docs/telemetria.md, section 5).
//
// Every parameter has a default, a valid range fixed in the firmware, and an
// optional integer constraint. Consistency rules between parameters are
// checked as well. Values that fail are rejected and the previous value is
// kept (docs/arquitectura.md, section 4.1, principle 5).
//
// Pure code: no Arduino dependencies, tested on the host. Persistence lives
// in params_store.

#include <stddef.h>
#include <stdint.h>

enum class ParamId : uint8_t {
    // Operation
    LimitPower,
    SafeLimitPower,
    SafeLimitPowerOffgrid,
    ChargeCurrentA,
    InvMaxDischargeA,
    BatMaxChargeKw,
    BatMaxDischargeKw,
    SocMinPct,
    SocMinOffgridPct,
    // Thermal
    CoolOnC,
    CoolOffC,
    CoolPotC,
    CoolCriticalC,
    // Timing
    TelemetryPeriodMs,
    BmsTimeoutMs,
    CloudTimeoutMs,
    SensorFailCount,
    BatIdleCurrentA,
    ThermalRearmMs,
    OffgridConfirmMs,
    // Inverter configuration
    InvCfgThreePhaseMode,
    InvCfgPvSwitch,
    InvCfgDcdcSwitch,
    InvCfgLeakageDetect,
    InvCfgAntiBackflow,
    InvCfgGridSchedMode,
    InvCfgEmsTimeoutMs,
    InvCfgEmsTimeoutAction,
    InvCfgBmsTimeoutS,

    Count
};

constexpr size_t PARAM_COUNT = (size_t)ParamId::Count;

struct ParamDef {
    const char* key;          // ThingsBoard attribute key
    const char* storage_key;  // flash (NVS) key, at most 15 characters
    float default_value;
    float min;
    float max;
    bool integer;
};

const ParamDef& param_def(ParamId id);

struct Params {
    float values[PARAM_COUNT];

    float get(ParamId id) const { return values[(size_t)id]; }
};

Params params_defaults();

// Looks up a parameter by its ThingsBoard key.
bool params_find(const char* key, ParamId* id);

enum class ParamStatus : uint8_t {
    Ok,
    UnknownKey,    // not a parameter of this firmware: ignored
    OutOfRange,    // outside [min, max], or not a number
    NotInteger,    // has decimals but must be an integer
    Inconsistent,  // in range, but breaks a rule together with other values
};

const char* param_status_name(ParamStatus status);

// Range and integer check of a single value.
ParamStatus params_check_value(ParamId id, double value);

// True if every consistency rule holds. If not and `rule` is not null, it
// receives a description of the first rule that fails.
bool params_consistent(const Params& p, const char** rule = nullptr);

struct ParamUpdate {
    // Allows {key, value} initialization (C++11, the ESP32 toolchain).
    ParamUpdate(const char* k = nullptr, double v = 0)
        : key(k), value(v), status(ParamStatus::Ok), id(ParamId::Count) {}
    const char* key;
    double value;
    ParamStatus status;  // filled in by params_apply()
    ParamId id;          // filled in by params_apply()
};

// Applies a set of updates received together (for example, one MQTT message).
// Each update is checked on its own; then the consistency rules are checked on
// the resulting set, and the updates involved in a broken rule are rejected.
// Unknown keys are ignored. Returns the number of updates applied.
size_t params_apply(Params& p, ParamUpdate* updates, size_t count);
