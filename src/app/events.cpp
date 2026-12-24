#include "app/events.h"

#include <stdio.h>
#include <string.h>

void event_queue_push(EventQueue& q, const char* text, uint32_t now_ms) {
    if (q.count == EVENT_QUEUE_LEN) {
        q.head = (q.head + 1) % EVENT_QUEUE_LEN;
        q.count--;
        q.lost++;
    }
    Event& e = q.items[(q.head + q.count) % EVENT_QUEUE_LEN];
    strncpy(e.text, text, EVENT_TEXT_LEN - 1);
    e.text[EVENT_TEXT_LEN - 1] = '\0';
    e.ms = now_ms;
    q.count++;
}

const Event* event_queue_front(const EventQueue& q) {
    return q.count == 0 ? nullptr : &q.items[q.head];
}

void event_queue_pop(EventQueue& q) {
    if (q.count == 0) return;
    q.head = (q.head + 1) % EVENT_QUEUE_LEN;
    q.count--;
}

void event_format(const Event& e, uint32_t now_ms, char* out, size_t n) {
    const uint32_t age_ms = now_ms - e.ms;
    if (age_ms <= EVENT_LATE_MS) {
        snprintf(out, n, "%s", e.text);
        return;
    }
    const unsigned long s = age_ms / 1000;
    if (s < 120) {
        snprintf(out, n, "%s (hace %lu s)", e.text, s);
    } else if (s < 2 * 3600) {
        snprintf(out, n, "%s (hace %lu min)", e.text, s / 60);
    } else {
        snprintf(out, n, "%s (hace %lu h)", e.text, s / 3600);
    }
}

namespace {

void on_off(EventSink emit, bool before, bool after, const char* name) {
    if (before == after) return;
    char text[EVENT_TEXT_LEN];
    snprintf(text, sizeof(text), "%s %s", name, after ? "on" : "off");
    emit(text);
}

const char* grid_name(GridState g) {
    switch (g) {
        case GridState::OnGrid: return "on-grid";
        case GridState::Island: return "island";
        default: return "unknown";
    }
}

}  // namespace

void events_detect(const EventSnapshot& prev, const EventSnapshot& now, EventSink emit) {
    // Protections, with their attribute names (telemetria.md, section 4).
    const Protections& a = prev.protections;
    const Protections& b = now.protections;
    on_off(emit, a.temp_high, b.temp_high, "prot_temp_high");
    on_off(emit, a.temp_critical, b.temp_critical, "prot_temp_critical");
    on_off(emit, a.gas, b.gas, "prot_gas");
    on_off(emit, a.soc_min, b.soc_min, "prot_soc_min");
    on_off(emit, a.soc_min_offgrid, b.soc_min_offgrid, "prot_soc_min_offgrid");
    on_off(emit, a.bms_invalid, b.bms_invalid, "bms data invalid");
    on_off(emit, a.dht_down, b.dht_down, "dht not answering");
    on_off(emit, a.gas_sensor_down, b.gas_sensor_down, "gas sensor not answering");

    if (prev.inv_up != now.inv_up) {
        emit(now.inv_up ? "inverter answering" : "inverter not answering");
    }
    if (prev.inv_up && now.inv_up) {
        if (prev.inv_running != now.inv_running) {
            emit(now.inv_running ? "inverter running" : "inverter stopped");
        }
        on_off(emit, prev.inv_fault, now.inv_fault, "inverter fault flag");
        on_off(emit, prev.inv_alarm, now.inv_alarm, "inverter alarm flag");
    }

    if (prev.grid != now.grid) {
        char text[EVENT_TEXT_LEN];
        snprintf(text, sizeof(text), "grid: %s", grid_name(now.grid));
        emit(text);
    }
    on_off(emit, prev.fans_on, now.fans_on, "fans");
    if (prev.inverter_on != now.inverter_on) {
        emit(now.inverter_on ? "inverter command: on (650)" : "inverter command: off (651)");
    }
}
