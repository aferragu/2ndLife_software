#pragma once

// Connection with ThingsBoard over MQTT (docs/firmware.md, section 8):
// WiFi, MQTT with growing retry delay, telemetry, client attributes, shared
// attributes and RPC. Keys and messages: docs/telemetria.md.

#include <stdint.h>

#include "app/state.h"

// Starts WiFi without waiting for it. `fw_version` is published as
// sys_fw_version; `s` must outlive the client.
void net_init(SystemState& s, const char* fw_version);

// True if net_loop() will try to connect in this pass. The attempt can take
// up to about 4 s (the name lookup never blocks), so the loop
// skips the Modbus transaction of the same pass: the waits never add up
// (firmware.md, section 2).
bool net_connect_due(uint32_t now_ms);

// Processes incoming messages, publishes what is due and, if due, makes one
// connection attempt.
void net_loop(uint32_t now_ms);
