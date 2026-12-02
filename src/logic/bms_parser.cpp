#include "logic/bms_parser.h"

namespace {

// Multi-byte values are little-endian ("Report Sending is LSB").
uint16_t u16(const uint8_t* d, int i) {
    return (uint16_t)(d[i] | (d[i + 1] << 8));
}

// Value with 0.1 resolution and an offset, as used by most fields. The
// offset is applied in tenths, in integers, before converting to float, so a
// raw value equal to the offset gives exactly 0. Computed as raw * 0.1 - 3000
// in floats, the ESP32 fuses the multiply and the subtraction and 0 A came
// out as +0.00004 A: a tiny "charging" current seen on the test bench with
// the battery idle.
float scaled(const uint8_t* d, int i, int32_t offset_tenths) {
    return ((int32_t)u16(d, i) + offset_tenths) * 0.1f;
}

bool frame_for_base(uint32_t base, BmsFrame* frame) {
    switch (base) {
        case 0x4210: *frame = BMS_FRAME_4210; return true;
        case 0x4220: *frame = BMS_FRAME_4220; return true;
        case 0x4230: *frame = BMS_FRAME_4230; return true;
        case 0x4240: *frame = BMS_FRAME_4240; return true;
        case 0x4250: *frame = BMS_FRAME_4250; return true;
        case 0x4280: *frame = BMS_FRAME_4280; return true;
        default: return false;
    }
}

}  // namespace

bool bms_parse_frame(uint32_t can_id, const uint8_t* d, uint8_t len,
                     uint32_t now_ms, BmsData& bms) {
    if ((can_id & CAN_EXTENDED_FLAG) == 0 || len != 8) {
        return false;
    }
    const uint32_t id = can_id & CAN_EXTENDED_MASK;
    BmsFrame frame;
    if (!frame_for_base(id & ~0xFUL, &frame)) {
        return false;
    }

    switch (frame) {
        case BMS_FRAME_4210:
            bms.voltage_v = scaled(d, 0, 0);
            bms.current_a = scaled(d, 2, -30000);
            // bytes 4-5: BMS board temperature, not used
            bms.soc_pct = d[6];
            bms.soh_pct = d[7];
            break;

        case BMS_FRAME_4220:
            bms.charge_cutoff_v = scaled(d, 0, 0);
            bms.discharge_cutoff_v = scaled(d, 2, 0);
            bms.max_charge_a = scaled(d, 4, -30000);
            bms.max_discharge_a = scaled(d, 6, -30000);
            break;

        case BMS_FRAME_4230:
            bms.cell_v_max = u16(d, 0) * 0.001f;
            bms.cell_v_min = u16(d, 2) * 0.001f;
            break;

        case BMS_FRAME_4240:
            bms.temp_cell_max_c = scaled(d, 0, -1000);
            bms.temp_cell_min_c = scaled(d, 2, -1000);
            // bytes 4-7: cell numbers, not used (not reliable in this BMS)
            break;

        case BMS_FRAME_4250: {
            const uint8_t s = d[0] & 0x07;  // bits 0-2
            bms.status = (s <= 3) ? (BmsStatus)s : BmsStatus::Unknown;
            bms.force_charge_request = (d[0] & 0x08) != 0;    // bit 3
            bms.balance_charge_request = (d[0] & 0x10) != 0;  // bit 4
            // bytes 1-2: cycle period, not used
            bms.fault = d[3];
            bms.alarm = u16(d, 4);
            bms.protection = u16(d, 6);
            break;
        }

        case BMS_FRAME_4280:
            bms.charge_forbidden = (d[0] == 0xAA);
            bms.discharge_forbidden = (d[1] == 0xAA);
            bms.heartbeat = d[2];
            // byte 3: state of energy, not used (not reliable in this BMS)
            break;

        default:
            return false;
    }

    bms.rx_ms[frame] = now_ms;
    bms.received_mask |= (uint8_t)(1u << frame);
    bms.address = (uint8_t)(id & 0xF);
    return true;
}

bool bms_frame_received(const BmsData& bms, BmsFrame frame) {
    return (bms.received_mask & (1u << frame)) != 0;
}

bool bms_data_fresh(const BmsData& bms, uint32_t now_ms, uint32_t timeout_ms) {
    for (int f = 0; f < BMS_FRAME_COUNT; f++) {
        if (!bms_frame_received(bms, (BmsFrame)f)) return false;
        if (now_ms - bms.rx_ms[f] > timeout_ms) return false;
    }
    return true;
}
