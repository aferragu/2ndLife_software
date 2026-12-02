#pragma once

// DHT22 temperature and humidity sensor.

struct DhtReading {
    bool ok = false;  // false if the sensor did not answer (NaN)
    float temp_c = 0;
    float humidity_pct = 0;
};

void dht_init();

// Takes a few milliseconds. The sensor needs at least 2 s between readings.
DhtReading dht_read();
