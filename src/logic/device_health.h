#pragma once

// Tracks whether a polled device (inverter, gas detector, DHT) is answering.
// After `fail_limit` consecutive failures the device is considered down and
// is polled less often (docs/firmware.md, section 3). One success brings it
// back.

#include <stdint.h>

struct DeviceHealth {
    uint8_t fail_count = 0;  // consecutive failures
    bool down = false;
    uint32_t ok_total = 0;
    uint32_t fail_total = 0;
};

void health_record(DeviceHealth& h, bool ok, uint8_t fail_limit);
