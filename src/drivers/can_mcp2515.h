#pragma once

// MCP2515 CAN controller connected to the BMS (Pylontech HV protocol).
// Hardware only: frames are decoded by logic/bms_parser.

#include <stdint.h>

#include "logic/bms_parser.h"

struct CanStats {
    bool ready = false;          // controller configured
    uint32_t frames = 0;         // frames accepted by the parser
    uint32_t ignored = 0;        // other frames on the bus
    uint32_t overflows = 0;      // receive buffer overflows cleared
    uint32_t requests = 0;       // 0x4200 requests sent
    uint32_t reinits = 0;        // reconfigurations after a silence
    uint32_t last_frame_ms = 0;  // last accepted frame
};

// Configures the MCP2515 (8 MHz crystal, 500 kbps, normal mode) and sends the
// first 0x4200 request. Returns false if the controller does not answer.
// SPI.begin() must have been called.
bool can_init(uint32_t now_ms);

// Reads every frame waiting in the controller, without waiting for new ones,
// and decodes them into `bms`. Re-sends the 0x4200 request while the BMS is
// silent, and reconfigures the controller after a longer silence or if it did
// not answer. Called once per loop pass.
void can_poll(uint32_t now_ms, BmsData& bms);

const CanStats& can_stats();

// Sends a 0x4200 request now (bench test; the loop does it on its own).
void can_request(uint32_t now_ms);
