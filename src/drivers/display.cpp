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

void display_test_pattern() {
    const int16_t w = tft.width();
    const int16_t h = tft.height();
    tft.fillScreen(ST77XX_BLACK);
    tft.drawRect(0, 0, w, h, ST77XX_WHITE);

    const char* names[] = {"RED", "GREEN", "BLUE"};
    const uint16_t colours[] = {ST77XX_RED, ST77XX_GREEN, ST77XX_BLUE};
    const int16_t bar_h = (h - 24) / 3;
    tft.setTextSize(1);
    for (int i = 0; i < 3; i++) {
        const int16_t y = 4 + i * (bar_h + 4);
        tft.fillRect(4, y, w - 8, bar_h, colours[i]);
        tft.setTextColor(ST77XX_WHITE);
        tft.setCursor(10, y + bar_h / 2 - 4);
        tft.print(names[i]);
    }
    tft.setTextColor(ST77XX_WHITE);
    tft.setCursor(6, h - 12);
    tft.print("INITR_BLACKTAB");
}
