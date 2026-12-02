#include "app/params_store.h"

#include <Preferences.h>

namespace {
// The bench test hil_mqtt uses its own namespace, so that values received by
// the test device do not end up in the firmware's configuration.
#ifndef PARAMS_NAMESPACE
#define PARAMS_NAMESPACE "params"
#endif
constexpr const char* NAMESPACE = PARAMS_NAMESPACE;
}

size_t params_load(Params& p) {
    p = params_defaults();

    Preferences prefs;
    if (!prefs.begin(NAMESPACE, /*readOnly=*/true)) {
        return 0;  // nothing saved yet
    }

    ParamUpdate updates[PARAM_COUNT];
    size_t count = 0;
    for (size_t i = 0; i < PARAM_COUNT; i++) {
        const ParamDef& d = param_def((ParamId)i);
        if (prefs.isKey(d.storage_key)) {
            updates[count].key = d.key;
            updates[count].value = prefs.getFloat(d.storage_key, d.default_value);
            count++;
        }
    }
    prefs.end();

    // Same validation as values coming from ThingsBoard.
    return params_apply(p, updates, count);
}

void params_save_changes(const Params& before, const Params& after) {
    Preferences prefs;
    if (!prefs.begin(NAMESPACE, /*readOnly=*/false)) {
        return;
    }
    for (size_t i = 0; i < PARAM_COUNT; i++) {
        if (before.values[i] != after.values[i]) {
            prefs.putFloat(param_def((ParamId)i).storage_key, after.values[i]);
        }
    }
    prefs.end();
}
