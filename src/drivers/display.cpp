#include "drivers/display.h"

#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>

#include "pins.h"

namespace {
Adafruit_ST7735 tft(pins::TFT_CS, pins::TFT_DC, pins::TFT_RST);
}

void display_init() {
    // Panel variant (tab colour) to be confirmed with the display: try
    // INITR_GREENTAB or INITR_REDTAB if colours or margins look wrong.
    tft.initR(INITR_BLACKTAB);
    tft.setRotation(1);
    tft.fillScreen(ST77XX_BLACK);
    tft.setTextColor(ST77XX_WHITE);
    tft.setTextSize(2);
    tft.setCursor(8, 8);
    tft.print("2ndLife");
    tft.setTextSize(1);
    tft.setCursor(8, 32);
    tft.print("firmware v2");
}
