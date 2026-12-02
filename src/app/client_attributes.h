#pragma once

// Computes the client attributes of telemetria.md, section 4, from the
// system state. Pure code, tested on the host.

#include <stdint.h>

#include "app/state.h"
#include "logic/attribute_table.h"

// `fw_version`: version of this firmware (sys_fw_version).
void client_attributes_update(const SystemState& s, uint32_t now_ms,
                              const char* fw_version, AttributeTable& t);

// A device counts as answering once it answered at least once and is not
// down (sensor_fail_count consecutive failures).
bool device_ok(const DeviceHealth& h);
