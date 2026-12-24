#include "app/event_log.h"

#include <Arduino.h>
#include <esp_system.h>
#include <stdarg.h>
#include <stdio.h>

namespace {
EventQueue* queue = nullptr;
}

void event_log_init(EventQueue* q) { queue = q; }

void event_log_text(const char* text) {
    Serial.printf("[event] %s\n", text);
    if (queue != nullptr) event_queue_push(*queue, text, millis());
}

void event_log(const char* fmt, ...) {
    char text[EVENT_TEXT_LEN];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    event_log_text(text);
}

const char* reset_reason_text() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "power_on";
        case ESP_RST_EXT: return "external";
        case ESP_RST_SW: return "software";
        case ESP_RST_PANIC: return "panic";
        case ESP_RST_INT_WDT: return "int_watchdog";
        case ESP_RST_TASK_WDT: return "task_watchdog";
        case ESP_RST_WDT: return "other_watchdog";
        case ESP_RST_DEEPSLEEP: return "deep_sleep";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_SDIO: return "sdio";
        default: return "unknown";
    }
}
