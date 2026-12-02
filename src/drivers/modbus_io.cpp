#include "drivers/modbus_io.h"

#include <Arduino.h>
#include <ModbusMaster.h>

#include "pins.h"

namespace {

constexpr uint32_t INVERTER_BAUD = 115200;
constexpr uint8_t INVERTER_ID = 1;  // set with the inverter ADDR DIP switch
constexpr uint32_t GAS_BAUD = 9600;
constexpr uint8_t GAS_ID = 1;

ModbusMaster inverter;
ModbusMaster gas;

// DE and RE of each MAX485 are tied together: HIGH transmits, LOW receives.
// With RE on GND the transceiver kept listening while transmitting and reads
// failed (found on the test bench).
void inverter_pre() { digitalWrite(pins::INVERTER_DE_RE, HIGH); }
void inverter_post() { digitalWrite(pins::INVERTER_DE_RE, LOW); }
void gas_pre() { digitalWrite(pins::GAS_DE_RE, HIGH); }
void gas_post() { digitalWrite(pins::GAS_DE_RE, LOW); }

ModbusMaster& node(ModbusBus bus) { return bus == ModbusBus::Inverter ? inverter : gas; }

}  // namespace

void modbus_init() {
    pinMode(pins::INVERTER_DE_RE, OUTPUT);
    digitalWrite(pins::INVERTER_DE_RE, LOW);
    Serial2.begin(INVERTER_BAUD, SERIAL_8N1, pins::INVERTER_RX, pins::INVERTER_TX);
    inverter.begin(INVERTER_ID, Serial2);
    inverter.preTransmission(inverter_pre);
    inverter.postTransmission(inverter_post);

    pinMode(pins::GAS_DE_RE, OUTPUT);
    digitalWrite(pins::GAS_DE_RE, LOW);
    Serial1.begin(GAS_BAUD, SERIAL_8N1, pins::GAS_RX, pins::GAS_TX);
    gas.begin(GAS_ID, Serial1);
    gas.preTransmission(gas_pre);
    gas.postTransmission(gas_post);
}

bool modbus_read(ModbusBus bus, uint16_t reg, uint16_t count, uint16_t* out, uint8_t* error) {
    ModbusMaster& n = node(bus);
    const uint8_t result = n.readHoldingRegisters(reg, count);
    if (error) *error = result;
    if (result != ModbusMaster::ku8MBSuccess) return false;
    for (uint16_t i = 0; i < count; i++) out[i] = n.getResponseBuffer(i);
    return true;
}

bool modbus_write(ModbusBus bus, uint16_t reg, uint16_t value, uint8_t* error) {
    const uint8_t result = node(bus).writeSingleRegister(reg, value);
    if (error) *error = result;
    return result == ModbusMaster::ku8MBSuccess;
}

const char* modbus_error_str(uint8_t code) {
    switch (code) {
        case 0x00: return "ok";
        case 0x01: return "illegal function";
        case 0x02: return "illegal data address";
        case 0x03: return "illegal data value";
        case 0x04: return "slave device failure";
        case 0xE0: return "invalid slave ID";
        case 0xE1: return "invalid function";
        case 0xE2: return "response timed out";
        case 0xE3: return "invalid CRC";
        default: return "unknown error";
    }
}
