#pragma once

// Modbus agenda (docs/firmware.md, section 3): decides which single Modbus
// transaction runs in each pass of the loop. Stage 2: reads only; the writes
// of the resolver are added in stage 5.
//
// Pure code: no Arduino or hardware dependencies, tested on the host.
//
// Each task is a pending flag. Timers raise flags; agenda_next() returns the
// highest priority pending task and clears it. A flag raised again while still
// pending is not queued twice, so a slow bus never piles up work.

#include <stdint.h>

enum class ModbusTask : uint8_t {
    None = 0,
    InvStatus,     // register 32
    InvCondition,  // register 52 (grid present)
    GasBlock,      // gas detector, registers 7000-7015
    InvAc,         // registers 100-125
    InvDc,         // registers 141-143
    InvGrid,       // registers 170-179
    InvGridPower,  // register 192
    InvVersion,    // registers 0-21, once after boot
    InvFaults,     // registers 50-55, on request: grid lost, fault flag
    InvGridDelay,  // register 786, once after boot
    InvGridProtection,  // registers 790-791, once after boot
    InvReconnectLimits, // registers 890-893, once after boot
};

struct AgendaTimes {
    uint32_t inv_cycle_ms = 1000;         // status reads
    uint32_t inv_down_ms = 10000;         // inverter down: register 32 only
    uint32_t inv_measurements_ms = 15000; // AC, DC, grid (telemetry_period_ms)
    uint32_t gas_ms = 3000;
    uint32_t gas_down_ms = 30000;         // gas detector down
};

struct ModbusAgenda {
    uint32_t pending = 0;  // one bit per ModbusTask
    uint32_t last_inv_cycle_ms = 0;
    uint32_t last_inv_measurements_ms = 0;
    uint32_t last_gas_ms = 0;
    bool started = false;
};

// Raises the flags of the tasks that are due at `now`.
// With the inverter down only register 32 is polled, every inv_down_ms; with
// the gas detector down it is polled every gas_down_ms. Each attempt on a
// device that does not answer blocks the loop for the Modbus timeout (2 s), so
// a down device is polled seldom to keep CAN and MQTT going.
void agenda_tick(ModbusAgenda& a, uint32_t now, const AgendaTimes& t,
                 bool inverter_down, bool gas_down);

// Returns the highest priority pending task and clears it, or None.
ModbusTask agenda_next(ModbusAgenda& a);

// The task agenda_next() would return, without clearing it.
ModbusTask agenda_peek(const ModbusAgenda& a);

bool agenda_is_pending(const ModbusAgenda& a, ModbusTask task);

// Raises the flag of a one-off task (InvVersion, InvFaults, the grid settings).
void agenda_request(ModbusAgenda& a, ModbusTask task);
