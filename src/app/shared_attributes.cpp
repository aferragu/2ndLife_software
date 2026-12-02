#include "app/shared_attributes.h"

#include <stdio.h>

namespace {

// Largest message: every parameter at once.
constexpr size_t MAX_ATTRS = PARAM_COUNT + 16;

const char* reason(ParamStatus s) {
    switch (s) {
        case ParamStatus::OutOfRange: return "out of range";
        case ParamStatus::NotInteger: return "not an integer";
        case ParamStatus::Inconsistent: return "inconsistent";
        default: return "";
    }
}

}  // namespace

size_t shared_attributes_apply(Params& p, const SharedAttribute* attrs, size_t count,
                               char* rejected, size_t rejected_size) {
    if (count > MAX_ATTRS) count = MAX_ATTRS;
    ParamUpdate updates[MAX_ATTRS];
    for (size_t i = 0; i < count; i++) {
        updates[i].key = attrs[i].key;
        updates[i].value = attrs[i].value;
    }
    const size_t applied = params_apply(p, updates, count);

    rejected[0] = '\0';
    size_t len = 0;
    for (size_t i = 0; i < count; i++) {
        const ParamStatus st = updates[i].status;
        if (st == ParamStatus::Ok || st == ParamStatus::UnknownKey) continue;
        const int n = snprintf(rejected + len, rejected_size - len, "%s%s=%s (%s)",
                               len > 0 ? "; " : "", attrs[i].key, attrs[i].raw, reason(st));
        if (n < 0 || (size_t)n >= rejected_size - len) {
            rejected[len] = '\0';  // does not fit: keep only the complete entries
            break;
        }
        len += (size_t)n;
    }
    return applied;
}
