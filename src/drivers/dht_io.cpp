#include "drivers/dht_io.h"

#include <DHT.h>

#include "pins.h"

namespace {
DHT dht(pins::DHT, DHT22);
}

void dht_init() { dht.begin(); }

DhtReading dht_read() {
    DhtReading r;
    const float t = dht.readTemperature();
    const float h = dht.readHumidity();
    if (isnan(t) || isnan(h)) return r;
    r.ok = true;
    r.temp_c = t;
    r.humidity_pct = h;
    return r;
}
