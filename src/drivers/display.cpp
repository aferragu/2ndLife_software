#include "drivers/display.h"

#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <SPI.h>
#include <string.h>

#include "pins.h"

namespace {

// Own bus, not shared with the MCP2515 (VSPI). Started here with our pins
// before the library starts it: SPIClass::begin() does nothing the second
// time, so the library keeps these pins. No MISO is wired (the panel is
// write-only); the core may attach its default HSPI MISO, GPIO 12, as an
// input, which is harmless after boot: nothing is connected there.
SPIClass tft_spi(HSPI);

// RESET is tied to 3.3 V (-1): the library resets the panel by command.
Adafruit_ST7735 tft(&tft_spi, pins::TFT_CS, pins::TFT_DC, -1);

constexpr int16_t LINE_HEIGHT = 12;   // 8 px font plus spacing
constexpr int16_t TOP = 4;
constexpr uint16_t GREY = 0x8410;

DisplayPage shown;            // what is on the screen
bool shown_valid[DISPLAY_LINES] = {};

void colours(LineColor c, uint16_t* fg, uint16_t* bg) {
    *bg = ST77XX_BLACK;
    switch (c) {
        case LineColor::Normal: *fg = ST77XX_WHITE; break;
        case LineColor::Dim: *fg = GREY; break;
        case LineColor::Good: *fg = ST77XX_GREEN; break;
        case LineColor::Warn: *fg = ST77XX_YELLOW; break;
        case LineColor::Alarm: *fg = ST77XX_RED; break;
        case LineColor::Title: *fg = ST77XX_WHITE; *bg = ST77XX_BLUE; break;
        case LineColor::AlertTitle: *fg = ST77XX_WHITE; *bg = ST77XX_RED; break;
    }
}

void draw_line(uint8_t i, const DisplayLine& l) {
    uint16_t fg, bg;
    colours(l.color, &fg, &bg);
    // The text (padded to the full width) is drawn with its background, and
    // only the margins around it are filled: no pixel is painted twice, so
    // the line does not flicker, and a title is a full-width strip.
    const int16_t y = TOP + i * LINE_HEIGHT;
    const int16_t w = tft.width();
    const int16_t text_w = DISPLAY_COLS * 6;
    tft.fillRect(0, y - 2, w, 2, bg);                        // above
    tft.fillRect(0, y + 8, w, LINE_HEIGHT - 10, bg);         // below
    tft.fillRect(0, y, 2, 8, bg);                            // left
    tft.fillRect(2 + text_w, y, w - 2 - text_w, 8, bg);      // right
    tft.setTextColor(fg, bg);
    tft.setCursor(2, y);
    tft.print(l.text);
}

}  // namespace

void display_init() {
    tft_spi.begin(pins::TFT_SCK, -1, pins::TFT_MOSI, -1);
    // Panel variant (tab colour) to be confirmed with the display: try
    // INITR_GREENTAB or INITR_REDTAB if colours or margins look wrong.
    tft.initR(INITR_BLACKTAB);
    tft.setRotation(1);
    tft.setTextWrap(false);
    tft.fillScreen(ST77XX_BLACK);
    tft.setTextColor(ST77XX_WHITE);
    tft.setTextSize(2);
    tft.setCursor(8, 8);
    tft.print("2ndLife");
    tft.setTextSize(1);
    tft.setCursor(8, 32);
    tft.print("firmware v2");
    for (uint8_t i = 0; i < DISPLAY_LINES; i++) shown_valid[i] = false;
}

bool display_draw_step(const DisplayPage& page) {
    for (uint8_t i = 0; i < DISPLAY_LINES; i++) {
        const DisplayLine& l = page.lines[i];
        if (shown_valid[i] && l.color == shown.lines[i].color &&
            strcmp(l.text, shown.lines[i].text) == 0) {
            continue;
        }
        draw_line(i, l);
        shown.lines[i] = l;
        shown_valid[i] = true;
        return true;
    }
    return false;
}

void display_test_pattern() {
    const int16_t w = tft.width();
    const int16_t h = tft.height();
    tft.fillScreen(ST77XX_BLACK);
    tft.drawRect(0, 0, w, h, ST77XX_WHITE);

    const char* names[] = {"RED", "GREEN", "BLUE"};
    const uint16_t colours_rgb[] = {ST77XX_RED, ST77XX_GREEN, ST77XX_BLUE};
    const int16_t bar_h = (h - 24) / 3;
    tft.setTextSize(1);
    for (int i = 0; i < 3; i++) {
        const int16_t y = 4 + i * (bar_h + 4);
        tft.fillRect(4, y, w - 8, bar_h, colours_rgb[i]);
        tft.setTextColor(ST77XX_WHITE);
        tft.setCursor(10, y + bar_h / 2 - 4);
        tft.print(names[i]);
    }
    tft.setTextColor(ST77XX_WHITE);
    tft.setCursor(6, h - 12);
    tft.print("INITR_BLACKTAB");
    for (uint8_t i = 0; i < DISPLAY_LINES; i++) shown_valid[i] = false;
}
