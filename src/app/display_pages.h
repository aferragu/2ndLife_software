#pragma once

// Pages of the display (docs/firmware.md, section 7): the text and colour of
// each line, built from the system state. Pure code, tested on the host; the
// driver (drivers/display) only draws the lines.

#include <stdint.h>

struct SystemState;

constexpr uint8_t DISPLAY_LINES = 10;
constexpr uint8_t DISPLAY_COLS = 26;  // 160 px / 6 px per character
constexpr uint32_t DISPLAY_PAGE_MS = 5000;

enum class LineColor : uint8_t {
    Normal,      // white
    Dim,         // grey: no data
    Good,        // green
    Warn,        // yellow
    Alarm,       // red
    Title,       // white on blue
    AlertTitle,  // white on red
};

struct DisplayLine {
    char text[DISPLAY_COLS + 1];  // always DISPLAY_COLS characters, padded with spaces
    LineColor color;
};

struct DisplayPage {
    DisplayLine lines[DISPLAY_LINES];
};

enum class PageId : uint8_t { Summary, Battery, Inverter, Grid, Thermal, Alert };
constexpr uint8_t ROTATING_PAGES = 5;  // Summary to Thermal

// What the display needs from outside the system state.
struct DisplayNet {
    bool wifi_up = false;
    int rssi_dbm = 0;
};

struct DisplayRotation {
    PageId page = PageId::Summary;
    uint32_t since_ms = 0;
    bool started = false;
};

// The page to show now: the alert page while a protection keeps the inverter
// off (Protections::shutdown()); otherwise the next one every page_ms. After
// an alert, the rotation starts again from the summary.
PageId display_select(DisplayRotation& r, const SystemState& s, uint32_t now_ms,
                      uint32_t page_ms = DISPLAY_PAGE_MS);

void display_build(PageId page, const SystemState& s, const DisplayNet& net, uint32_t now_ms,
                   DisplayPage& out);
