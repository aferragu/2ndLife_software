#pragma once

// Events for ThingsBoard (telemetria.md, sys_event): short texts published
// as telemetry when something happens, so the dashboard shows what the
// serial log would. Pure code, tested on the host.
//
// The queue keeps the events until they are published; with no connection
// it keeps the last EVENT_QUEUE_LEN and counts the ones dropped. Each event
// keeps the millis() of when it happened: one published late says how long
// ago it happened.

#include <stddef.h>
#include <stdint.h>

#include "logic/machines.h"
#include "logic/protections.h"

constexpr size_t EVENT_QUEUE_LEN = 16;
constexpr size_t EVENT_TEXT_LEN = 128;

// An event published this long after it happened carries "(hace ...)". The
// boot event waits for the WiFi and the connection (about 10 s), so the
// limit is above that.
constexpr uint32_t EVENT_LATE_MS = 30000;

struct Event {
    char text[EVENT_TEXT_LEN] = {};
    uint32_t ms = 0;  // millis() when it happened
};

struct EventQueue {
    Event items[EVENT_QUEUE_LEN];
    size_t head = 0;   // oldest
    size_t count = 0;
    uint32_t lost = 0; // dropped with the queue full, not yet reported
};

// Adds an event; with the queue full, drops the oldest one.
void event_queue_push(EventQueue& q, const char* text, uint32_t now_ms);
// The oldest event, or nullptr if the queue is empty.
const Event* event_queue_front(const EventQueue& q);
void event_queue_pop(EventQueue& q);

// The text to publish: the event, plus " (hace N s)", " (hace N min)" or
// " (hace N h)" if it happened more than EVENT_LATE_MS ago.
void event_format(const Event& e, uint32_t now_ms, char* out, size_t n);

// What is compared between control cycles to find events.
struct EventSnapshot {
    Protections protections;
    bool inv_up = false;       // the inverter answers on Modbus
    bool inv_running = false;  // register 32: valid only while inv_up
    bool inv_fault = false;
    bool inv_alarm = false;
    GridState grid = GridState::Unknown;
    bool fans_on = false;
    bool inverter_on = false;  // command written: 650 (on) or 651 (off)
};

typedef void (*EventSink)(const char* text);

// Calls `emit` once per change between `prev` and `now`. The inverter
// status bits are compared only while the inverter answers in both.
void events_detect(const EventSnapshot& prev, const EventSnapshot& now, EventSink emit);
