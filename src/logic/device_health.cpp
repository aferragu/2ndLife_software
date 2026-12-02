#include "logic/device_health.h"

void health_record(DeviceHealth& h, bool ok, uint8_t fail_limit) {
    if (ok) {
        h.ok_total++;
        h.fail_count = 0;
        h.down = false;
        return;
    }
    h.fail_total++;
    if (h.fail_count < 255) h.fail_count++;
    if (h.fail_count >= fail_limit) h.down = true;
}
