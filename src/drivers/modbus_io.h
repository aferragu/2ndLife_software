#pragma once

// Modbus RTU over RS485 (ModbusMaster, unmodified), one bus per device:
// the inverter on UART2 at 115200 bps and the gas detector on UART1 at
// 9600 bps. Hardware only: registers are decoded by logic/.
//
// A transaction blocks until the answer arrives or until the library timeout
// (2 s) expires; the agenda keeps it to one transaction per loop pass.

#include <stdint.h>

enum class ModbusBus : uint8_t { Inverter, Gas };

void modbus_init();

// Function 0x03. On success `out` holds `count` registers.
// On failure returns false and leaves the ModbusMaster code in `error`.
bool modbus_read(ModbusBus bus, uint16_t reg, uint16_t count, uint16_t* out,
                 uint8_t* error = nullptr);

// Function 0x06. Not used until stage 5.
bool modbus_write(ModbusBus bus, uint16_t reg, uint16_t value, uint8_t* error = nullptr);

// Text for a ModbusMaster result code, for the serial log.
const char* modbus_error_str(uint8_t code);
