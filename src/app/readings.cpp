#include "app/readings.h"

#include <Arduino.h>

#include "drivers/dht_io.h"
#include "app/event_log.h"
#include "app/inverter_writes.h"
#include "drivers/modbus_io.h"
#include "logic/inverter_registers.h"

namespace {

// Registers 170-179 are kept until register 192 arrives: both are needed to
// decode the grid measurements.
uint16_t grid_block[reg::GRID_COUNT];
bool grid_block_ok = false;

uint8_t fail_limit(const SystemState& s) {
    return (uint8_t)s.params.get(ParamId::SensorFailCount);
}

// A Modbus exception (codes 1 to 4: illegal function, address or value,
// device failure) is an answer: the device is alive, it only rejected that
// request. It must not count towards marking the device down, or a single
// register the inverter does not accept would stop every write.
bool is_exception(uint8_t error) { return error >= 0x01 && error <= 0x04; }

void record(DeviceHealth& h, bool ok, uint8_t limit, const char* name,
            const char* what, uint8_t error) {
    const bool was_down = h.down;
    const bool answered = ok || is_exception(error);
    health_record(h, answered, limit);
    if (ok) {
        if (was_down) Serial.printf("[%s] answering again\n", name);
        return;
    }
    if (answered) {
        Serial.printf("[%s] %s rejected: %s\n", name, what, modbus_error_str(error));
        if (was_down) Serial.printf("[%s] answering again\n", name);
        return;
    }
    if (h.fail_count == 1) {
        Serial.printf("[%s] %s failed: %s\n", name, what, modbus_error_str(error));
    }
    if (h.down && !was_down) {
        Serial.printf("[%s] down after %u failures\n", name, h.fail_count);
    }
}

bool read_inverter(SystemState& s, uint16_t reg, uint16_t count, uint16_t* out,
                   const char* what) {
    uint8_t error = 0;
    const bool ok = modbus_read(ModbusBus::Inverter, reg, count, out, &error);
    record(s.inverter.health, ok, fail_limit(s), "inverter", what, error);
    return ok;
}

}  // namespace

void run_modbus_task(ModbusTask task, SystemState& s, uint32_t now_ms) {
    InverterState& inv = s.inverter;
    uint16_t r[reg::AC_COUNT];  // largest inverter block

    switch (task) {
        case ModbusTask::None:
            break;

        case ModbusTask::InvStatus:
            if (read_inverter(s, reg::STATUS, 1, r, "register 32")) {
                inv.status = inverter_parse_status(r[0]);
                inv.status_rx_ms = now_ms;
            }
            break;

        case ModbusTask::InvCondition:
            if (read_inverter(s, reg::CONDITION, 1, r, "register 52")) {
                inv.grid_present = inverter_grid_present(r[0]);
                inv.condition_rx_ms = now_ms;
            }
            break;

        case ModbusTask::InvAc:
            if (read_inverter(s, reg::AC_START, reg::AC_COUNT, r, "AC block")) {
                inverter_parse_ac(r, inv.ac);
                inv.ac_rx_ms = now_ms;
            }
            break;

        case ModbusTask::InvDc:
            if (read_inverter(s, reg::DC_START, reg::DC_COUNT, r, "DC block")) {
                inverter_parse_dc(r, inv.dc);
                inv.dc_rx_ms = now_ms;
            }
            break;

        case ModbusTask::InvGrid:
            grid_block_ok = read_inverter(s, reg::GRID_START, reg::GRID_COUNT, grid_block,
                                          "grid block");
            break;

        case ModbusTask::InvGridPower:
            if (read_inverter(s, reg::GRID_POWER, 1, r, "register 192") && grid_block_ok) {
                inverter_parse_grid(grid_block, r[0], inv.grid);
                inv.grid_rx_ms = now_ms;
            }
            grid_block_ok = false;
            break;

        case ModbusTask::InvVersion: {
            uint16_t v[reg::VERSION_COUNT];
            inv.version_attempts++;
            if (read_inverter(s, reg::VERSION_START, reg::VERSION_COUNT, v, "version block")) {
                InverterVersion ver;
                inverter_parse_version(v, ver);
                inverter_format_version(ver, inv.version, sizeof(inv.version));
                Serial.printf("[inverter] %s\n", inv.version);
            }
            break;
        }

        case ModbusTask::InvFaults: {
            uint16_t f[reg::FAULTS_COUNT];
            if (read_inverter(s, reg::FAULTS_START, reg::FAULTS_COUNT, f, "faults 50-55")) {
                for (int i = 0; i < reg::FAULTS_COUNT; i++) inv.faults[i] = f[i];
                inv.faults_rx_ms = now_ms;
                char text[EVENT_TEXT_LEN];
                inverter_format_faults(f, text, sizeof(text));
                event_log("inverter %s", text);
            }
            break;
        }

        case ModbusTask::InvGridDelay:
            inv.grid_config_attempts[0]++;
            if (read_inverter(s, reg::GRID_RECONNECT_DELAY, 1, r, "register 786")) {
                inverter_parse_reconnect_delay(r[0], inv.grid_config);
            }
            break;

        case ModbusTask::InvGridProtection:
            inv.grid_config_attempts[1]++;
            if (read_inverter(s, reg::GRID_PROTECTION_START, reg::GRID_PROTECTION_COUNT, r,
                              "registers 790-791")) {
                inverter_parse_grid_protection(r, inv.grid_config);
            }
            break;

        case ModbusTask::InvReconnectLimits:
            inv.grid_config_attempts[2]++;
            if (read_inverter(s, reg::RECONNECT_LIMITS_START, reg::RECONNECT_LIMITS_COUNT, r,
                              "registers 890-893")) {
                inverter_parse_reconnect_limits(r, inv.grid_config);
            }
            break;

        case ModbusTask::GasBlock: {
            uint16_t g[gas_reg::BLOCK_COUNT];
            uint8_t error = 0;
            const bool ok = modbus_read(ModbusBus::Gas, gas_reg::BLOCK_START,
                                        gas_reg::BLOCK_COUNT, g, &error);
            record(s.gas.health, ok, fail_limit(s), "gas", "block 7000", error);
            if (ok) {
                gas_parse_block(g, s.gas.data);
                s.gas.rx_ms = now_ms;
            }
            break;
        }
    }
}

void read_dht(SystemState& s, uint32_t now_ms) {
    const DhtReading d = dht_read();
    EnvState& env = s.env;
    const bool was_down = env.health.down;
    health_record(env.health, d.ok, fail_limit(s));
    if (d.ok) {
        env.temp_c = d.temp_c;
        env.humidity_pct = d.humidity_pct;
        env.rx_ms = now_ms;
        if (was_down) Serial.println("[dht] answering again");
    } else if (env.health.down && !was_down) {
        Serial.println("[dht] down: no valid readings");
    }
}

namespace {

void run_write(SystemState& s, WriteTable& writes, int index, uint32_t now_ms) {
    uint16_t r = 0, value = 0;
    inverter_write_wire(writes.entries[index], &r, &value);
    uint8_t error = 0;
    const bool ok = modbus_write(ModbusBus::Inverter, r, value, &error);
    char what[24];
    snprintf(what, sizeof(what), "write %u", (unsigned)r);
    record(s.inverter.health, ok, fail_limit(s), "inverter", what, error);
    write_done(writes, index, ok, now_ms);
    if (ok) {
        s.inverter.writes_ok++;
    } else {
        s.inverter.writes_failed++;
    }
}

bool is_priority_read(ModbusTask t) {
    return t == ModbusTask::InvStatus || t == ModbusTask::InvCondition ||
           t == ModbusTask::GasBlock;
}

}  // namespace

void run_modbus_pass(SystemState& s, ModbusAgenda& agenda, WriteTable& writes,
                     bool writes_enabled, uint32_t now_ms) {
    // Back from down: it may have restarted, so the configuration goes again.
    if (s.inverter.was_down && !s.inverter.health.down) write_invalidate(writes, WriteGroup::Config);
    s.inverter.was_down = s.inverter.health.down;

    const bool can_write = writes_enabled && !s.inverter.health.down;
    const bool fresh = inverter_outputs_fresh(s, now_ms);

    // 1. Writes whose value changed.
    if (can_write) {
        const int w = write_next(writes, now_ms, fresh, true);
        if (w >= 0) {
            run_write(s, writes, w, now_ms);
            return;
        }
    }
    // 2. Status reads (32, 52) and the gas detector.
    if (is_priority_read(agenda_peek(agenda))) {
        run_modbus_task(agenda_next(agenda), s, now_ms);
        return;
    }
    // 3. Refreshes that are due.
    if (can_write) {
        const int w = write_next(writes, now_ms, fresh, false);
        if (w >= 0) {
            run_write(s, writes, w, now_ms);
            return;
        }
    }
    // 4. Measurements and the version.
    run_modbus_task(agenda_next(agenda), s, now_ms);
}
