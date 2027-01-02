#include "app/modbus_agenda.h"

namespace {

uint32_t bit(ModbusTask t) { return 1UL << (uint8_t)t; }

// Highest priority first.
const ModbusTask PRIORITY[] = {
    ModbusTask::InvStatus, ModbusTask::InvCondition, ModbusTask::GasBlock,
    ModbusTask::InvFaults, ModbusTask::InvAc,        ModbusTask::InvDc,
    ModbusTask::InvGrid,   ModbusTask::InvGridPower, ModbusTask::InvVersion,
    ModbusTask::InvGridDelay, ModbusTask::InvGridProtection,
    ModbusTask::InvReconnectLimits,
};

const uint32_t INV_MEASUREMENTS = bit(ModbusTask::InvAc) | bit(ModbusTask::InvDc) |
                                  bit(ModbusTask::InvGrid) | bit(ModbusTask::InvGridPower);
// One-off reads, dropped while the inverter is down (requested again later).
const uint32_t INV_ONE_OFF = bit(ModbusTask::InvVersion) | bit(ModbusTask::InvFaults) |
                             bit(ModbusTask::InvGridDelay) |
                             bit(ModbusTask::InvGridProtection) |
                             bit(ModbusTask::InvReconnectLimits);

}  // namespace

void agenda_tick(ModbusAgenda& a, uint32_t now, const AgendaTimes& t,
                 bool inverter_down, bool gas_down) {
    if (!a.started) {
        // Everything is due on the first pass.
        a.started = true;
        a.last_inv_cycle_ms = now - t.inv_cycle_ms;
        a.last_inv_measurements_ms = now - t.inv_measurements_ms;
        a.last_gas_ms = now - t.gas_ms;
    }

    if (inverter_down) {
        // One attempt every inv_down_ms; no measurements until it answers again.
        a.pending &= ~(INV_MEASUREMENTS | bit(ModbusTask::InvCondition) | INV_ONE_OFF);
    }

    const uint32_t inv_period = inverter_down ? t.inv_down_ms : t.inv_cycle_ms;
    if (now - a.last_inv_cycle_ms >= inv_period) {
        a.last_inv_cycle_ms = now;
        a.pending |= bit(ModbusTask::InvStatus);
        if (!inverter_down) a.pending |= bit(ModbusTask::InvCondition);
    }

    if (!inverter_down && now - a.last_inv_measurements_ms >= t.inv_measurements_ms) {
        a.last_inv_measurements_ms = now;
        a.pending |= INV_MEASUREMENTS;
    }

    const uint32_t gas_period = gas_down ? t.gas_down_ms : t.gas_ms;
    if (now - a.last_gas_ms >= gas_period) {
        a.last_gas_ms = now;
        a.pending |= bit(ModbusTask::GasBlock);
    }
}

ModbusTask agenda_next(ModbusAgenda& a) {
    for (ModbusTask t : PRIORITY) {
        if (a.pending & bit(t)) {
            a.pending &= ~bit(t);
            return t;
        }
    }
    return ModbusTask::None;
}

ModbusTask agenda_peek(const ModbusAgenda& a) {
    for (ModbusTask t : PRIORITY) {
        if (a.pending & bit(t)) return t;
    }
    return ModbusTask::None;
}

bool agenda_is_pending(const ModbusAgenda& a, ModbusTask task) {
    return (a.pending & bit(task)) != 0;
}

void agenda_request(ModbusAgenda& a, ModbusTask task) { a.pending |= bit(task); }
