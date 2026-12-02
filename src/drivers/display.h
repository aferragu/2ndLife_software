#pragma once

// ST7735 1.8" display on the shared SPI bus.
// Stage 2 only checks the wiring with a start screen; the content is stage 6.

void display_init();

// Bench test (test/hil/display): red, green and blue bars with their names
// and a one-pixel frame on the edge of the screen. If a bar's colour does not
// match its name, or the frame is cut, the panel variant (INITR_*) is wrong.
void display_test_pattern();
