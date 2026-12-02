#pragma once

// Helpers shared by the bench tests (docs/banco.md). Each test uses the same
// drivers and parsers as the firmware, one peripheral at a time, and never
// writes to the inverter.

#include <Arduino.h>

// Prints the test name and what to look at.
inline void hil_banner(const char* name, const char* check) {
    Serial.begin(115200);
    delay(300);
    Serial.printf("\n==== Bench test: %s ====\n%s\n\n", name, check);
}

// Returns the key typed in the serial monitor, or -1. Line ends are skipped.
inline int hil_key() {
    while (Serial.available() > 0) {
        const int c = Serial.read();
        if (c != '\r' && c != '\n') return c;
    }
    return -1;
}

// Running statistics of transaction times, in ms.
struct HilTiming {
    uint32_t count = 0;
    uint32_t fails = 0;
    uint32_t min_ms = UINT32_MAX;
    uint32_t max_ms = 0;
    uint32_t total_ms = 0;

    void add(uint32_t ms, bool ok) {
        count++;
        if (!ok) fails++;
        if (ms < min_ms) min_ms = ms;
        if (ms > max_ms) max_ms = ms;
        total_ms += ms;
    }
    void print(const char* label) const {
        if (count == 0) return;
        Serial.printf("  %s: %lu transactions, %lu failed, time min %lu / avg %lu / max %lu ms\n",
                      label, (unsigned long)count, (unsigned long)fails, (unsigned long)min_ms,
                      (unsigned long)(total_ms / count), (unsigned long)max_ms);
    }
};
