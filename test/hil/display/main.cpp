// Bench test: display (docs/banco.md, 1).
// Draws the test pattern; nothing else is connected or needed.

#include "../common.h"
#include "drivers/display.h"
#include "pins.h"

void setup() {
    hil_banner("display",
               "Check: three bars RED, GREEN, BLUE, each in the colour of its name,\n"
               "and a white frame visible on all four edges.\n"
               "Pins (own SPI bus, HSPI): SCK 32, SDA/MOSI 13, CS 5, DC 21;\n"
               "RESET to 3.3 V.");
    display_init();
    delay(1500);  // start screen first: shows that init works
    display_test_pattern();
    Serial.println("Pattern drawn.");
}

void loop() {}
