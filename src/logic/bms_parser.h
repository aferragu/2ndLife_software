#pragma once

// Decoding of Pylontech high-voltage BMS CAN frames.
// Source: Pylontech CAN Bus Protocol (High Voltage) V1.24.
//
// Pure code: no Arduino or hardware dependencies, tested on the host.

#include <stdint.h>

// The protocol uses 29-bit extended IDs of the form base + battery address
// (address 0..15). The MCP2515 driver marks extended frames with this flag.
constexpr uint32_t CAN_EXTENDED_FLAG = 0x80000000UL;
constexpr uint32_t CAN_EXTENDED_MASK = 0x1FFFFFFFUL;

// Request that makes the BMS report its data (byte 0 = 0: ensemble information).
constexpr uint32_t BMS_REQUEST_ID = 0x4200;

enum BmsFrame : uint8_t {
    BMS_FRAME_4210,  // pack voltage, current, SOC, SOH
    BMS_FRAME_4220,  // cutoff voltages, max charge and discharge current
    BMS_FRAME_4230,  // max and min cell voltage
    BMS_FRAME_4240,  // max and min cell temperature
    BMS_FRAME_4250,  // basic status, fault, alarm, protection
    BMS_FRAME_4280,  // charge and discharge forbidden, heartbeat
    BMS_FRAME_COUNT
};

enum class BmsStatus : uint8_t {
    Sleep     = 0,
    Charge    = 1,
    Discharge = 2,
    Idle      = 3,
    Unknown   = 0xFF,  // reserved value, or frame 0x4250 not received yet
};

struct BmsData {
    // 0x4210
    float voltage_v = 0;
    float current_a = 0;  // positive = charging, negative = discharging
    float soc_pct = 0;
    float soh_pct = 0;

    // 0x4220
    float charge_cutoff_v = 0;
    float discharge_cutoff_v = 0;
    float max_charge_a = 0;
    float max_discharge_a = 0;

    // 0x4230
    float cell_v_max = 0;
    float cell_v_min = 0;

    // 0x4240
    float temp_cell_max_c = 0;
    float temp_cell_min_c = 0;

    // 0x4250
    BmsStatus status = BmsStatus::Unknown;
    bool force_charge_request = false;
    bool balance_charge_request = false;
    uint8_t fault = 0;
    uint16_t alarm = 0;
    uint16_t protection = 0;

    // 0x4280
    bool charge_forbidden = false;
    bool discharge_forbidden = false;
    uint8_t heartbeat = 0;  // increments on every BMS response

    // Reception bookkeeping, one entry per frame type.
    uint32_t rx_ms[BMS_FRAME_COUNT] = {};  // time of the last reception
    uint8_t received_mask = 0;             // bit i set once frame i was received
    uint8_t address = 0;                   // battery address of the last frame
};

// Decodes one CAN frame into `bms` and records its reception time.
// Returns false (and leaves `bms` untouched) if the frame is not a BMS data
// frame: standard ID, unknown base ID, or length other than 8.
bool bms_parse_frame(uint32_t can_id, const uint8_t* data, uint8_t len,
                     uint32_t now_ms, BmsData& bms);

// True once the given frame type has been received at least once.
bool bms_frame_received(const BmsData& bms, BmsFrame frame);

// True if every frame type arrived within the last `timeout_ms`
// (bms_timeout_ms). This is "dato del BMS válido" in arquitectura.md, 4.2:
// complete frames, recent, and none missing since boot.
bool bms_data_fresh(const BmsData& bms, uint32_t now_ms, uint32_t timeout_ms);
