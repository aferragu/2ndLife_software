// Bench test: looks for the gas detector on its RS485 bus (docs/banco.md, 5).
//
// Use it when hil_gas only gets "response timed out": the address (1), the
// speed (9600 8N1) and the registers come from the v1 code and were never
// checked against the detector. For every speed, framing and address it sends
// one Modbus read (function 0x03, register 7000, one register) and prints
// whatever comes back:
//   - a valid answer or a Modbus exception: the detector is there, with that
//     speed, framing and address (an exception only means the register or the
//     function is not the right one);
//   - bytes with a bad CRC: something answers, but the speed or framing is
//     probably wrong;
//   - nothing in the whole scan: wiring, power, or a protocol that is not
//     Modbus RTU.
// It does not use ModbusMaster, whose 2 s timeout would make the scan take
// many minutes: the frame is built here and each attempt waits 150 ms plus the
// transmission time. Same pins as the firmware (pins.h).

#include "../common.h"
#include "pins.h"

namespace {

const uint32_t BAUDS[] = {9600, 4800, 19200, 2400, 38400, 115200};
struct Framing {
    uint32_t config;
    const char* name;
};
const Framing FRAMINGS[] = {{SERIAL_8N1, "8N1"}, {SERIAL_8E1, "8E1"},
                            {SERIAL_8O1, "8O1"}, {SERIAL_8N2, "8N2"}};
const uint8_t FIRST_ID = 1;
const uint8_t LAST_ID = 10;
const uint16_t REGISTER = 7000;
const uint32_t ANSWER_WAIT_MS = 150;

uint16_t crc16(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
    }
    return crc;
}

// Sends one read and returns the number of bytes received in answer.
size_t probe(uint8_t id, uint32_t baud, uint8_t* rx, size_t rx_max) {
    uint8_t tx[8] = {id, 0x03, uint8_t(REGISTER >> 8), uint8_t(REGISTER & 0xFF), 0x00, 0x01};
    const uint16_t crc = crc16(tx, 6);
    tx[6] = crc & 0xFF;
    tx[7] = crc >> 8;

    while (Serial1.available()) Serial1.read();
    digitalWrite(pins::GAS_DE_RE, HIGH);
    Serial1.write(tx, sizeof(tx));
    Serial1.flush();  // wait until the last bit left
    digitalWrite(pins::GAS_DE_RE, LOW);

    // 11 bits per byte, up to 9 answer bytes, plus the detector's own delay.
    const uint32_t wait = ANSWER_WAIT_MS + (11UL * 9 * 1000) / baud + 1;
    const uint32_t start = millis();
    size_t n = 0;
    while (millis() - start < wait && n < rx_max) {
        if (Serial1.available()) rx[n++] = Serial1.read();
    }
    return n;
}

void report(uint8_t id, uint32_t baud, const char* framing, const uint8_t* rx, size_t n) {
    Serial.printf("  %6lu %s id %2u: %u bytes:", (unsigned long)baud, framing, id, (unsigned)n);
    for (size_t i = 0; i < n; i++) Serial.printf(" %02X", rx[i]);
    const bool crc_ok = n >= 5 && crc16(rx, n - 2) == uint16_t(rx[n - 2] | (rx[n - 1] << 8));
    if (!crc_ok) {
        Serial.print("  -> bad CRC: something answers, speed or framing probably wrong\n");
    } else if (rx[1] & 0x80) {
        Serial.printf("  -> Modbus exception %u: DETECTOR FOUND (register or function not valid)\n",
                      rx[2]);
    } else {
        Serial.print("  -> valid answer: DETECTOR FOUND\n");
    }
}

}  // namespace

void setup() {
    hil_banner("gas detector scan",
               "Tries every speed, framing and address 1-10 with one Modbus read of\n"
               "register 7000. Any answer is printed. A full scan takes about a minute;\n"
               "it repeats after 10 s.");
    pinMode(pins::GAS_DE_RE, OUTPUT);
    digitalWrite(pins::GAS_DE_RE, LOW);
}

void loop() {
    uint32_t answers = 0;
    const uint32_t start = millis();
    for (const uint32_t baud : BAUDS) {
        for (const Framing& f : FRAMINGS) {
            Serial1.end();
            Serial1.begin(baud, f.config, pins::GAS_RX, pins::GAS_TX);
            delay(20);
            Serial.printf("%6lu %s ...\n", (unsigned long)baud, f.name);
            for (uint8_t id = FIRST_ID; id <= LAST_ID; id++) {
                uint8_t rx[64];
                const size_t n = probe(id, baud, rx, sizeof(rx));
                if (n > 0) {
                    report(id, baud, f.name, rx, n);
                    answers++;
                }
            }
        }
    }
    Serial.printf("\nScan done in %lu s: %lu answers.%s\n\n",
                  (unsigned long)((millis() - start) / 1000), (unsigned long)answers,
                  answers ? "" : " Nothing answered: wiring, power or protocol.");
    delay(10000);
}
