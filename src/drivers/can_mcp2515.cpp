#include "drivers/can_mcp2515.h"

#include <Arduino.h>
#include <SPI.h>
#include <mcp2515.h>

#include "pins.h"

namespace {

// The BMS starts sending its frames periodically after one 0x4200 request
// (found on the test bench with the v1 firmware). The request is repeated
// only while nothing arrives, in case the BMS restarted or missed it.
constexpr uint32_t REQUEST_RETRY_MS = 3000;

// Bound on frames read per pass. The controller holds two frames, so in
// practice a pass reads at most a few; the bound only protects the loop.
constexpr int MAX_FRAMES_PER_POLL = 16;

MCP2515* mcp = nullptr;
CanStats stats;
uint32_t last_request_ms = 0;

void send_request(uint32_t now_ms) {
    can_frame f;
    f.can_id = BMS_REQUEST_ID | CAN_EFF_FLAG;
    f.can_dlc = 8;
    for (int i = 0; i < 8; i++) f.data[i] = 0;  // byte 0 = 0: ensemble information
    if (mcp->sendMessage(&f) == MCP2515::ERROR_OK) stats.requests++;
    last_request_ms = now_ms;
}

}  // namespace

bool can_init(uint32_t now_ms) {
    if (mcp == nullptr) mcp = new MCP2515(pins::CAN_CS);
    pinMode(pins::CAN_INT, INPUT_PULLUP);

    stats.ready = mcp->reset() == MCP2515::ERROR_OK &&
                  mcp->setBitrate(CAN_500KBPS, MCP_8MHZ) == MCP2515::ERROR_OK &&
                  mcp->setNormalMode() == MCP2515::ERROR_OK;
    if (stats.ready) send_request(now_ms);
    return stats.ready;
}

void can_poll(uint32_t now_ms, BmsData& bms) {
    if (!stats.ready) return;

    can_frame f;
    for (int i = 0; i < MAX_FRAMES_PER_POLL; i++) {
        if (mcp->readMessage(&f) != MCP2515::ERROR_OK) break;
        if (bms_parse_frame(f.can_id, f.data, f.can_dlc, now_ms, bms)) {
            stats.frames++;
            stats.last_frame_ms = now_ms;
        } else {
            stats.ignored++;
        }
    }

    // A long pass can overflow the two receive buffers. The overflow flags
    // block reception until cleared.
    if (mcp->getErrorFlags() & (MCP2515::EFLG_RX0OVR | MCP2515::EFLG_RX1OVR)) {
        mcp->clearRXnOVR();
        stats.overflows++;
    }

    if (now_ms - stats.last_frame_ms >= REQUEST_RETRY_MS &&
        now_ms - last_request_ms >= REQUEST_RETRY_MS) {
        send_request(now_ms);
    }
}

const CanStats& can_stats() { return stats; }

void can_request(uint32_t now_ms) {
    if (stats.ready) send_request(now_ms);
}
