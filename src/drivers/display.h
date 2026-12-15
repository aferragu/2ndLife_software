#pragma once

// ST7735 1.8" display on its own SPI bus (HSPI, pins 32 and 13). Only draws:
// the content of each line comes from app/display_pages.

#include "app/display_pages.h"

// Starts the bus and the panel, and shows a start screen.
void display_init();

// Draws at most one line of `page` that differs from what is on the screen,
// the first one from the top (a few ms). Called once per loop pass, a new page
// is complete after DISPLAY_LINES passes. Returns true if it drew a line.
bool display_draw_step(const DisplayPage& page);

// Bench test (test/hil/display): red, green and blue bars with their names
// and a one-pixel frame on the edge of the screen. If a bar's colour does not
// match its name, or the frame is cut, the panel variant (INITR_*) is wrong.
void display_test_pattern();
