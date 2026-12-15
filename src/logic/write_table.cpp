#include "logic/write_table.h"

int write_add(WriteTable& t, uint16_t reg, WriteGroup group, uint32_t period_ms) {
    if (t.count >= WRITE_TABLE_MAX) return -1;
    WriteEntry& e = t.entries[t.count];
    e = WriteEntry();
    e.reg = reg;
    e.group = group;
    e.period_ms = period_ms;
    return t.count++;
}

void write_set(WriteTable& t, uint16_t reg, int32_t raw, bool available) {
    for (int i = 0; i < t.count; i++) {
        WriteEntry& e = t.entries[i];
        if (e.reg != reg) continue;
        e.has_value = available;
        e.value = (uint16_t)(int16_t)raw;  // registers are int16 on the wire
        return;
    }
}

bool write_changed(const WriteEntry& e) {
    return e.has_value && (!e.written || e.written_value != e.value);
}

namespace {

bool waiting_retry(const WriteEntry& e, uint32_t now_ms) {
    if (e.failures == 0) return false;
    const uint32_t wait_s = e.failures < WRITE_RETRY_MAX_S ? e.failures : WRITE_RETRY_MAX_S;
    return now_ms - e.failed_ms < wait_s * 1000;
}

}  // namespace

int write_next(const WriteTable& t, uint32_t now_ms, bool control_fresh, bool changed_only) {
    // 1. Changed values, in table order.
    for (int i = 0; i < t.count; i++) {
        const WriteEntry& e = t.entries[i];
        if (e.group == WriteGroup::Control && !control_fresh) continue;
        if (write_changed(e) && !waiting_retry(e, now_ms)) return i;
    }
    if (changed_only) return -1;
    // 2. Refreshes: the one waiting longest past its period.
    int best = -1;
    uint32_t best_late = 0;
    for (int i = 0; i < t.count; i++) {
        const WriteEntry& e = t.entries[i];
        if (!e.has_value || e.period_ms == 0 || waiting_retry(e, now_ms)) continue;
        if (e.group == WriteGroup::Control && !control_fresh) continue;
        const uint32_t age = now_ms - e.written_ms;
        if (age < e.period_ms) continue;
        const uint32_t late = age - e.period_ms;
        if (best < 0 || late > best_late) {
            best = i;
            best_late = late;
        }
    }
    return best;
}

void write_done(WriteTable& t, int index, bool ok, uint32_t now_ms) {
    if (index < 0 || index >= t.count) return;
    WriteEntry& e = t.entries[index];
    if (!ok) {
        if (e.failures < 0xFFFF) e.failures++;
        e.failed_ms = now_ms;
        return;
    }
    e.failures = 0;
    e.written = true;
    e.written_value = e.value;
    e.written_ms = now_ms;
}

void write_invalidate(WriteTable& t, WriteGroup group) {
    for (int i = 0; i < t.count; i++) {
        if (t.entries[i].group == group) t.entries[i].written = false;
    }
}
