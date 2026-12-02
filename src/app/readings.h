#pragma once

// Reading of the peripherals into the system state: runs one Modbus task of
// the agenda, or one DHT reading. Logs to serial only when a device fails for
// the first time, goes down or comes back.

#include <stdint.h>

#include "app/modbus_agenda.h"
#include "app/state.h"

void run_modbus_task(ModbusTask task, SystemState& s, uint32_t now_ms);

void read_dht(SystemState& s, uint32_t now_ms);
