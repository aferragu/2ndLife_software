#pragma once

// Where events go (app/events.h): printed to serial as "[event] ..." and
// queued for ThingsBoard (sys_event), which net/mqtt_client publishes.

#include "app/events.h"

// The queue of the system state; until then events are only printed.
void event_log_init(EventQueue* queue);

void event_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// Same, with the text ready (an EventSink for events_detect()).
void event_log_text(const char* text);

// Why the ESP32 started (sys_reset_reason): "power_on", "brownout",
// "software" (ESP.restart(), RPC reboot), "task_watchdog", ...
const char* reset_reason_text();
