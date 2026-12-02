// Bench test: display (docs/banco.md, 1).
// Draws the test pattern; nothing else is connected or needed.

#include <SPI.h>

#include "../common.h"
#include "drivers/display.h"
#include "pins.h"

void setup() {
    hil_banner("display",
               "Check: three bars RED, GREEN, BLUE, each in the colour of its name,\n"
               "and a white frame visible on all four edges.\n"
               "Pins: CS 5, DC 21, RST 32, SCK 18, MOSI 23.");
    SPI.begin(pins::SPI_SCK, pins::SPI_MISO, pins::SPI_MOSI);
    display_init();
    delay(1500);  // start screen first: shows that init works
    display_test_pattern();
    Serial.println("Pattern drawn.");
}

void loop() {}
