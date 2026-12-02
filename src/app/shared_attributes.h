#pragma once

// Shared attributes (ThingsBoard -> ESP32): validation of one received
// message against the parameter table (telemetria.md, section 5).
// Pure code, tested on the host; the network layer parses the JSON.

#include <stddef.h>

#include "app/params.h"

struct SharedAttribute {
    const char* key;
    double value;     // NaN if the JSON value is not a number
    const char* raw;  // value as received, for sys_config_rejected
};

// Applies the attributes of one message to `p` (see params_apply). Unknown
// keys are ignored. Writes in `rejected` the rejected ones, as
// "key=value (reason); ...", or an empty string if none was rejected.
// Returns the number of values applied.
size_t shared_attributes_apply(Params& p, const SharedAttribute* attrs, size_t count,
                               char* rejected, size_t rejected_size);
