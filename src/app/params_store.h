#pragma once

// Persistence of parameters in flash (NVS), so that a restart without a
// connection starts with the last configuration received.

#include "app/params.h"

// Loads the parameters saved in flash. Missing values, values out of range
// and values that break a consistency rule fall back to their defaults.
// Returns the number of values loaded from flash.
size_t params_load(Params& p);

// Saves the values that differ between `before` and `after`.
// Only changed values are written, to limit flash wear.
void params_save_changes(const Params& before, const Params& after);
