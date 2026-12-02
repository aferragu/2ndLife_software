#pragma once

// Modbus and DHT: runs one Modbus transaction (a read of the agenda or a
// write of the table), or one DHT reading, into the system state. Logs to
// serial only when a device fails for the first time, goes down or comes back.

#include <stdint.h>

#include "app/modbus_agenda.h"
#include "app/state.h"
#include "logic/write_table.h"

void run_modbus_task(ModbusTask task, SystemState& s, uint32_t now_ms);

// One Modbus transaction for this pass, in the order of firmware.md,
// section 3: changed writes, status reads and gas, refreshes, measurements.
// With `writes_enabled` false (read-only build) nothing is written. With the
// inverter down, only the agenda's status read is tried, once per cycle;
// the writes resume as soon as it answers.
void run_modbus_pass(SystemState& s, ModbusAgenda& agenda, WriteTable& writes,
                     bool writes_enabled, uint32_t now_ms);

void read_dht(SystemState& s, uint32_t now_ms);
