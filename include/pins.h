#pragma once

// ESP32 pin map. Wiring and notes: docs/hardware_connection.md.
// If the wiring changes, update both.

#include <stdint.h>

namespace pins {

// RS485 to the inverter (UART2, MAX485 with DE and RE tied together)
constexpr uint8_t INVERTER_TX = 17;
constexpr uint8_t INVERTER_RX = 16;
constexpr uint8_t INVERTER_DE_RE = 4;

// RS485 to the gas detector (UART1, MAX485 with DE and RE tied together)
constexpr uint8_t GAS_TX = 27;
constexpr uint8_t GAS_RX = 26;
constexpr uint8_t GAS_DE_RE = 25;

// Shared SPI bus (VSPI default pins): MCP2515 and display
constexpr uint8_t SPI_SCK = 18;
constexpr uint8_t SPI_MISO = 19;
constexpr uint8_t SPI_MOSI = 23;

// MCP2515 CAN controller (BMS)
constexpr uint8_t CAN_CS = 15;   // strapping pin, see hardware_connection.md
constexpr uint8_t CAN_INT = 22;  // wired, not used: the driver polls

// ST7735 display
constexpr uint8_t TFT_CS = 5;
constexpr uint8_t TFT_DC = 21;   // was 2, shared with the LED
constexpr uint8_t TFT_RST = 32;  // was 4, shared with the inverter DE/RE

// Others
constexpr uint8_t DHT = 33;
constexpr uint8_t FAN_RELAY = 14;  // HIGH = fans on
constexpr uint8_t LED = 2;
// GPIO 12 (heating plates relay) is left unconnected: strapping pin.

}  // namespace pins
