#include "app/readings.h"

#include <Arduino.h>

#include "drivers/dht_io.h"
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

void record(DeviceHealth& h, bool ok, uint8_t limit, const char* name,
            const char* what, uint8_t error) {
    const bool was_down = h.down;
    health_record(h, ok, limit);
    if (ok) {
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
