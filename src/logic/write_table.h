#pragma once

// Inverter writes (docs/firmware.md, section 3). Pure code, tested on the
// host.
//
// Each register has a desired value, set every control cycle, and the value
// last written. A register is written when its value changed and, if it has
// a refresh period, again when the period expires. Changed registers go
// first, in table order: at boot everything is "changed", so the table order
// is also the start-up sequence (configuration first, power-on last, as the
// original EMS does).

#include <stdint.h>

enum class WriteGroup : uint8_t {
    Config,   // settings: written on change, and all again when asked
    Control,  // resolver outputs: written on change, and refreshed
};

struct WriteEntry {
    uint16_t reg = 0;
    WriteGroup group = WriteGroup::Config;
    uint32_t period_ms = 0;      // refresh period; 0: written only on change
    bool has_value = false;      // false: nothing to write yet
    uint16_t value = 0;          // desired raw value
    bool written = false;        // `written_value` holds what the inverter has
    uint16_t written_value = 0;
    uint32_t written_ms = 0;
    uint16_t failures = 0;       // consecutive failed writes
    uint32_t failed_ms = 0;      // time of the last failure
};

// After a failed write the register waits before the next try, 1 s per
// consecutive failure up to this many seconds, so that a register the
// inverter rejects does not hold up the ones after it.
constexpr uint16_t WRITE_RETRY_MAX_S = 10;

constexpr int WRITE_TABLE_MAX = 32;  // the table has 28 registers; a test checks they all fit

struct WriteTable {
    WriteEntry entries[WRITE_TABLE_MAX];
    int count = 0;
};

// Adds a register; the order of the calls is the priority order.
int write_add(WriteTable& t, uint16_t reg, WriteGroup group, uint32_t period_ms);

// Sets the desired value of a register; `available` false clears it (for
// example, the battery block before the first valid BMS data).
void write_set(WriteTable& t, uint16_t reg, int32_t raw, bool available = true);

// Picks the next register to write, or -1 if none is due. Changed registers
// first, then refreshes that are due. With `control_fresh` false (resolver
// outputs older than 3 s) the Control group is not written at all.
int write_next(const WriteTable& t, uint32_t now_ms, bool control_fresh, bool changed_only);

// Records the result of a write. A failed one is retried later (see above).
void write_done(WriteTable& t, int index, bool ok, uint32_t now_ms);

// Forgets what was written in a group, so that all of it is written again
// (the configuration, when the inverter answers again after being down).
void write_invalidate(WriteTable& t, WriteGroup group);

bool write_changed(const WriteEntry& e);
