# Conexiones de hardware

Qué se conecta a cada pin del ESP32 y cómo se cablea cada módulo. Reúne lo que figura en el firmware v1 (`config.h`) y lo que se fue encontrando en las pruebas de banco. Los pines los usa el firmware desde `include/pins.h`; si se cambia el cableado, se cambian los dos.

Estado: los pines marcados *propuesto* y los puntos *a verificar* se confirman en el banco.

## 1. Vista general

```mermaid
flowchart LR
    ESP[ESP32]
    ESP -- "UART2 + MAX485<br>115200 bps" --> INV[Inversor SP60<br>borne RTU A-B, EMS]
    ESP -- "UART1 + MAX485<br>9600 bps" --> GAS[Alarma de gas]
    ESP -- "SPI" --> MCP[MCP2515 + TJA1050]
    MCP -- "CAN 500 kbps" --> BMS[BMS<br>protocolo Pylontech HV]
    ESP -- "SPI" --> TFT[Pantalla ST7735 1,8 in]
    DHT[DHT22] -- "1 hilo" --> ESP
    ESP -- "GPIO" --> REL[Relé ventiladores]
```

El ESP32 hace de EMS: habla con el inversor por el borne **RTU (A-B) "Communicate with EMS"** y le pasa los datos del BMS escribiendo los registros 6000. Los bornes de batería del inversor (BAT_RTU, BAT_CAN) no se usan.

## 2. Placa

El dibujo corresponde a una ESP32 DevKit V1 de 30 pines, vista desde arriba con la antena arriba. Si la placa montada es otra, el orden físico cambia pero los números de GPIO son los mismos: **lo que manda es el número de GPIO** de la serigrafía.

```
                           ┌───────────────────────┐
                           │    ESP32 DevKit V1    │
                           │        (antena)       │
                           │ EN                D23 ├── SPI MOSI: pantalla SDA, MCP2515 SI
                           │ VP 36             D22 ├── MCP2515 INT
                           │ VN 39             TX0 │   (USB serie, no usar)
                           │ D34               RX0 │   (USB serie, no usar)
                           │ D35               D21 ├── Pantalla DC (propuesto)
Pantalla RST (propuesto) ──┤ D32               D19 ├── SPI MISO: MCP2515 SO
              DHT22 DATA ──┤ D33               D18 ├── SPI SCK: pantalla SCL, MCP2515 SCK
         RS485 gas DE+RE ──┤ D25                D5 ├── Pantalla CS
            RS485 gas RO ──┤ D26            TX2 17 ├── RS485 inversor DI
            RS485 gas DI ──┤ D27            RX2 16 ├── RS485 inversor RO
       Relé ventiladores ──┤ D14                D4 ├── RS485 inversor DE+RE
  (placas: sin conectar)   │ D12                D2 ├── LED de la placa
                           │ D13               D15 ├── MCP2515 CS
                     GND ──┤ GND               GND ├── GND
                     5 V ──┤ VIN               3V3 ├── 3,3 V
                           │         [USB]         │
                           └───────────────────────┘
```

## 3. Tabla de pines

| GPIO | Función | Módulo | Notas |
| --- | --- | --- | --- |
| 2 | LED | Placa | LED integrado |
| 4 | DE + RE | MAX485 del inversor | DE y RE **juntos** al mismo pin (sección 4.1) |
| 5 | CS | Pantalla | |
| 12 | — | | Antes relé de placas calefactoras. **Desconectado**: es pin de *strapping*; si queda en alto al arrancar, el ESP32 no bootea |
| 14 | Relé ventiladores | Módulo de relé | Activo en alto: `HIGH` enciende |
| 15 | CS | MCP2515 | Pin de *strapping*; *a verificar* que el módulo no afecte el arranque |
| 16 | RX2 ← RO | MAX485 del inversor | |
| 17 | TX2 → DI | MAX485 del inversor | |
| 18 | SPI SCK | Pantalla y MCP2515 | Compartido |
| 19 | SPI MISO | MCP2515 | La pantalla no lo usa |
| 21 | DC | Pantalla | *Propuesto*. Antes en GPIO 2, compartido con el LED |
| 22 | INT | MCP2515 | Avisa que llegó una trama |
| 23 | SPI MOSI | Pantalla y MCP2515 | Compartido |
| 25 | DE + RE | MAX485 del gas | DE y RE juntos |
| 26 | RX1 ← RO | MAX485 del gas | |
| 27 | TX1 → DI | MAX485 del gas | |
| 32 | RST | Pantalla | *Propuesto*. Antes en GPIO 4, compartido con el DE+RE del inversor: cada transacción Modbus reseteaba la pantalla. Alternativa: RST a 3,3 V |
| 33 | DATA | DHT22 | |

**Libres:** 13, 34, 35, 36 (VP) y 39 (VN). Los cuatro últimos son solo entrada y no tienen pull-up interno.

**No usar:** 1 y 3 (serie del USB, el monitor), 6 a 11 (flash interna).

## 4. Módulos

### 4.1 RS485 del inversor

| MAX485 | ESP32 / equipo |
| --- | --- |
| DI | GPIO 17 (TX2) |
| RO | GPIO 16 (RX2) |
| DE y RE, puenteados | GPIO 4 |
| A, B | Borne RTU A y B del inversor ("Communicate with EMS") |
| GND | GND del ESP32 |

- **115200 bps, 8N1.** Dirección Modbus 1, que se fija con el DIP **ADDR** del inversor (0001).
- **DE y RE tienen que ir juntos al GPIO.** Con RE a GND el MAX485 queda escuchando mientras transmite: en el banco esto daba lecturas que fallaban o llegaban tarde, aunque las escrituras parecían andar. Se resolvió puenteando RE con DE.
- **Terminación:** el inversor trae la resistencia de terminación del bus EMS en el DIP **R-EMS RTU**. *A verificar* que esté en ON y si hace falta otra del lado del ESP32.
- En una captura con el sniffer, el inversor respondió en unos 60 ms por transacción.

### 4.2 RS485 de la alarma de gas

| MAX485 | ESP32 / equipo |
| --- | --- |
| DI | GPIO 27 (TX1) |
| RO | GPIO 26 (RX1) |
| DE y RE, puenteados | GPIO 25 |
| A, B | A y B de la alarma de gas |
| GND | GND del ESP32 |

- **9600 bps, 8N1.** Dirección Modbus 1. Va en un bus aparte porque la velocidad no coincide con la del inversor.

### 4.3 CAN del BMS (MCP2515 + TJA1050)

| Módulo | ESP32 / equipo |
| --- | --- |
| SCK | GPIO 18 |
| SI | GPIO 23 |
| SO | GPIO 19 |
| CS | GPIO 15 |
| INT | GPIO 22 |
| VCC | 5 V |
| GND | GND |
| CANH, CANL | CANH y CANL del BMS |

- **Cristal de 8 MHz** (el componente dice `8.000` / `80000H208`). El firmware lo configura así; un módulo con cristal de 16 MHz no funciona sin cambiar el código.
- **500 kbps**, tramas extendidas de 29 bits. El BMS tiene que estar configurado en protocolo **Pylontech HV**: soporta varios, y es el que está documentado.
- **Alimentación a 5 V**, que necesita el transceptor TJA1050. *A verificar:* con el módulo a 5 V, la salida SO llega al GPIO 19 con 5 V, por encima de lo que admite el ESP32. Medir; si es así, poner un divisor resistivo en SO.
- **Terminación de 120 Ω:** *a verificar*. Muchos módulos la traen con un jumper; el bus necesita una en cada extremo.
- Comparte SCK, MOSI y MISO con la pantalla; cada uno tiene su CS. Como los maneja el mismo lazo, nunca se usan a la vez.

### 4.4 Pantalla ST7735 de 1,8 in

| Pantalla | ESP32 |
| --- | --- |
| SCL / SCK | GPIO 18 |
| SDA / MOSI | GPIO 23 |
| CS | GPIO 5 |
| DC / A0 | GPIO 21 (*propuesto*) |
| RST | GPIO 32 (*propuesto*) o 3,3 V |
| VCC | 3,3 V |
| LED / BL | 3,3 V |
| GND | GND |

### 4.5 DHT22

| DHT22 | ESP32 |
| --- | --- |
| VCC | 3,3 V |
| DATA | GPIO 33 |
| GND | GND |

Necesita un pull-up de 10 kΩ entre DATA y VCC; los módulos de tres pines ya lo traen.

### 4.6 Relé de ventiladores

| Módulo | ESP32 |
| --- | --- |
| IN | GPIO 14 |
| VCC, GND | Según el módulo |

Un solo relé maneja los cuatro ventiladores. `HIGH` enciende. Al arrancar, el GPIO 14 puede dar un pulso corto: los ventiladores pueden arrancar un instante, lo que es aceptable.

El relé de las placas calefactoras no se conecta por ahora (ver GPIO 12 en la sección 3).

## 5. Verificaciones en el banco

- [ ] Modelo de la placa y orden físico de los pines.
- [ ] Pantalla con DC en 21 y RST en 32 (o a 3,3 V).
- [ ] El GPIO 15 (CS del CAN) no afecta el arranque.
- [ ] Tensión de la salida SO del MCP2515.
- [ ] Terminaciones del CAN y del RS485 del inversor.
- [ ] Alimentación de cada módulo (completar la tabla de la sección 4 donde dice "según el módulo").
