// Bench test: BMS over CAN (docs/banco.md, 4).
// Key 'r': send a 0x4200 request by hand.

#include <SPI.h>

#include "../common.h"
#include "drivers/can_mcp2515.h"
#include "logic/bms_parser.h"
#include "pins.h"

namespace {

BmsData bms;
uint32_t last_print_ms = 0;

const char* const FRAME_NAMES[BMS_FRAME_COUNT] = {"4210", "4220", "4230", "4240", "4250", "4280"};

const char* status_name(BmsStatus s) {
    switch (s) {
        case BmsStatus::Sleep: return "sleep";
        case BmsStatus::Charge: return "charge";
        case BmsStatus::Discharge: return "discharge";
        case BmsStatus::Idle: return "idle";
        default: return "unknown";
    }
}

void print_state(uint32_t now) {
    const CanStats& c = can_stats();
    Serial.printf("\n[%lu s] frames %lu, ignored %lu, overflows %lu, requests %lu, address %u\n",
                  (unsigned long)(now / 1000), (unsigned long)c.frames, (unsigned long)c.ignored,
                  (unsigned long)c.overflows, (unsigned long)c.requests, bms.address);
    Serial.print("  received (age s):");
    for (int f = 0; f < BMS_FRAME_COUNT; f++) {
        if (bms_frame_received(bms, (BmsFrame)f)) {
            Serial.printf(" %s(%.1f)", FRAME_NAMES[f], (now - bms.rx_ms[f]) / 1000.0f);
        } else {
            Serial.printf(" %s(--)", FRAME_NAMES[f]);
        }
    }
    Serial.printf("\n  all six frames recent: %s\n",
                  bms_data_fresh(bms, now, 5000) ? "YES" : "NO");
    Serial.printf("  %.1f V, %.1f A (%s), SOC %.0f %%, SOH %.0f %%\n", bms.voltage_v,
                  bms.current_a,
                  bms.current_a > 0 ? "positive: should be CHARGING"
                                    : (bms.current_a < 0 ? "negative: should be DISCHARGING" : "zero"),
                  bms.soc_pct, bms.soh_pct);
    Serial.printf("  cutoff charge %.1f V / discharge %.1f V, max charge %.1f A / discharge %.1f A\n",
                  bms.charge_cutoff_v, bms.discharge_cutoff_v, bms.max_charge_a,
                  bms.max_discharge_a);
    Serial.printf("  cell %.3f-%.3f V, %.1f-%.1f C\n", bms.cell_v_min, bms.cell_v_max,
                  bms.temp_cell_min_c, bms.temp_cell_max_c);
    Serial.printf("  status %s, fault 0x%02X, alarm 0x%04X, protection 0x%04X\n",
                  status_name(bms.status), bms.fault, bms.alarm, bms.protection);
    Serial.printf("  forbidden charge %d / discharge %d, force charge %d, balance %d, heartbeat %u\n",
                  bms.charge_forbidden, bms.discharge_forbidden, bms.force_charge_request,
                  bms.balance_charge_request, bms.heartbeat);
}

}  // namespace

void setup() {
    hil_banner("BMS over CAN",
               "Check: the six frame types arrive and stay recent; 'requests' stays at 1;\n"
               "the current sign matches charging/discharging; values look right.\n"
               "Key 'r' sends a 0x4200 request.");
    SPI.begin(pins::SPI_SCK, pins::SPI_MISO, pins::SPI_MOSI);
    Serial.printf("MCP2515: %s\n", can_init(millis()) ? "ready" : "NOT ANSWERING (check wiring, CS 15)");
}

void loop() {
    const uint32_t now = millis();
    can_poll(now, bms);
    if (hil_key() == 'r') {
        can_request(now);
        Serial.println("0x4200 request sent");
    }
    if (now - last_print_ms >= 2000) {
        last_print_ms = now;
        print_state(now);
    }
}
