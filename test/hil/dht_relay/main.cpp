// Bench test: DHT22 and fan relay (docs/banco.md, 2).
// Reads the DHT every 3 s. Key 'f' toggles the fan relay (starts OFF).

#include "../common.h"
#include "drivers/dht_io.h"
#include "pins.h"

namespace {

uint32_t last_read_ms = 0;
uint32_t ok_count = 0;
uint32_t fail_count = 0;
bool fans_on = false;

void set_fans(bool on) {
    fans_on = on;
    digitalWrite(pins::FAN_RELAY, on ? HIGH : LOW);
    Serial.printf("  fan relay %s\n", on ? "ON" : "OFF");
}

}  // namespace

void setup() {
    hil_banner("DHT22 and fan relay",
               "Check: temperature and humidity are plausible and change when the sensor is\n"
               "warmed with a hand; key 'f' switches the fans on and off.");
    pinMode(pins::FAN_RELAY, OUTPUT);
    set_fans(false);
    dht_init();
}

void loop() {
    if (hil_key() == 'f') set_fans(!fans_on);

    const uint32_t now = millis();
    if (now - last_read_ms < 3000) return;
    last_read_ms = now;
    const DhtReading d = dht_read();
    if (d.ok) {
        ok_count++;
        Serial.printf("  %.1f C, %.0f %%  (ok %lu, failed %lu)\n", d.temp_c, d.humidity_pct,
                      (unsigned long)ok_count, (unsigned long)fail_count);
    } else {
        fail_count++;
        Serial.printf("  no reading  (ok %lu, failed %lu)\n", (unsigned long)ok_count,
                      (unsigned long)fail_count);
    }
}
