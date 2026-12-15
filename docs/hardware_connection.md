# Conexiones de hardware

Qué se conecta a cada pin del ESP32 y cómo se cablea cada módulo. Reúne lo que figura en el firmware v1 (`config.h`) y lo que se fue encontrando en las pruebas de banco. Los pines los usa el firmware desde `include/pins.h`; si se cambia el cableado, se cambian los dos.

Estado: los puntos marcados *a verificar* se confirman en el banco.

## 1. Vista general

```mermaid
flowchart LR
    ESP[ESP32]
    ESP -- "UART2 + MAX485<br>115200 bps" --> INV[Inversor SP60<br>borne RTU A-B, EMS]
    ESP -- "UART1 + MAX485<br>9600 bps" --> GAS[Alarma de gas]
    ESP -- "SPI (VSPI)" --> MCP[MCP2515 + TJA1050]
    MCP -- "CAN 500 kbps" --> BMS[BMS<br>protocolo Pylontech HV]
    ESP -- "SPI propio (HSPI)" --> TFT[Pantalla ST7735 1,8 in]
    DHT[DHT22] -- "1 hilo" --> ESP
    ESP -- "GPIO" --> REL[Relé ventiladores]
```

El ESP32 hace de EMS: habla con el inversor por el borne **RTU (A-B) "Communicate with EMS"** y le pasa los datos del BMS escribiendo los registros 6000. Los bornes de batería del inversor (BAT_RTU, BAT_CAN) no se usan.

## 2. Placa

El ESP32 es una placa ESP32-WROOM montada sobre una placa de expansión, que trae la entrada de la fuente. El dibujo muestra el pinout de una DevKit de 30 pines, vista desde arriba con la antena arriba. La placa de expansión puede ordenar los bornes de otra forma, pero los rotula con el mismo número de GPIO: **lo que manda es el número de GPIO**.

```
                         ┌───────────────────────┐
                         │   ESP32-WROOM DevKit  │
                         │        (antena)       │
                         │ EN                D23 ├── SPI MOSI: MCP2515 SI
                         │ VP 36             D22 ├── MCP2515 INT
                         │ VN 39             TX0 │   (USB serie, no usar)
                         │ D34               RX0 │   (USB serie, no usar)
                         │ D35               D21 ├── Pantalla DC
          Pantalla SCK ──┤ D32               D19 ├── SPI MISO: MCP2515 SO
            DHT22 DATA ──┤ D33               D18 ├── SPI SCK: MCP2515 SCK
       RS485 gas DE+RE ──┤ D25                D5 ├── Pantalla CS
          RS485 gas RO ──┤ D26            TX2 17 ├── RS485 inversor DI
          RS485 gas DI ──┤ D27            RX2 16 ├── RS485 inversor RO
     Relé ventiladores ──┤ D14                D4 ├── RS485 inversor DE+RE
(placas: sin conectar)   │ D12                D2 ├── LED de la placa
          Pantalla SDA ──┤ D13               D15 ├── MCP2515 CS
                   GND ──┤ GND               GND ├── GND
                   5 V ──┤ VIN               3V3 ├── 3,3 V
                         │         [USB]         │
                         └───────────────────────┘
```

**Alimentación.** La placa de expansión se alimenta de una fuente y alimenta al ESP32 y a los módulos (MAX485, MCP2515, pantalla, DHT22). El relé se alimenta de una fuente externa.

## 3. Tabla de pines

| GPIO | Función | Módulo | Notas |
| --- | --- | --- | --- |
| 2 | LED | Placa | LED integrado |
| 4 | DE + RE | MAX485 del inversor | DE y RE **juntos** al mismo pin (sección 4.1) |
| 5 | CS | Pantalla | |
| 12 | — | | Antes relé de placas calefactoras. **Desconectado**: es pin de *strapping*; si queda en alto al arrancar, el ESP32 no bootea |
| 13 | MOSI (HSPI) | Pantalla | Bus SPI propio de la pantalla |
| 14 | Relé ventiladores | Módulo de relé | Activo en alto: `HIGH` enciende |
| 15 | CS | MCP2515 | Pin de *strapping*; *a verificar* que el módulo no afecte el arranque |
| 16 | RX2 ← RO | MAX485 del inversor | |
| 17 | TX2 → DI | MAX485 del inversor | |
| 18 | SPI SCK | MCP2515 | |
| 19 | SPI MISO | MCP2515 | |
| 21 | DC | Pantalla | Antes en GPIO 2, compartido con el LED. *A verificar* que esté libre en la placa de expansión |
| 22 | INT | MCP2515 | Avisa que llegó una trama |
| 23 | SPI MOSI | MCP2515 | |
| 25 | DE + RE | MAX485 del gas | DE y RE juntos |
| 26 | RX1 ← RO | MAX485 del gas | |
| 27 | TX1 → DI | MAX485 del gas | |
| 32 | SCK (HSPI) | Pantalla | Bus SPI propio de la pantalla |
| 33 | DATA | DHT22 | |

**Libres:** 34, 35, 36 (VP) y 39 (VN). Son solo entrada y no tienen pull-up interno.

**No usar:** 1 y 3 (serie del USB, el monitor), 6 a 11 (flash interna).

## 4. Módulos

### 4.1 RS485 del inversor

| MAX485 | ESP32 / equipo |
| --- | --- |
| DI | GPIO 17 (TX2) |
| RO | GPIO 16 (RX2), **a través de un divisor de tensión** |
| DE y RE, puenteados | GPIO 4, directo |
| A, B | Borne RTU A y B del inversor ("Communicate with EMS") |
| VCC | 5 V |
| GND | GND del ESP32 |

- **115200 bps, 8N1.** Dirección Modbus 1, que se fija con el DIP **ADDR** del inversor (0001).
- **RO va al ESP32 con un divisor de tensión.** El MAX485 se alimenta a 5 V y su salida RO va de 0 a 5 V, pero las entradas del ESP32 no toleran más de 3,3 V. Un divisor de dos resistencias lo resuelve, por ejemplo 1 kΩ en serie y 2 kΩ a GND, con el GPIO en el punto medio (unos 3,3 V). DI, DE y RE van directo: los 3,3 V del ESP32 alcanzan para que el MAX485 los lea como alto. El divisor va **solo** en RO; puesto en DE/RE, el driver queda habilitado a medias y el inversor no responde.
- **DE y RE tienen que ir juntos al GPIO.** Con RE a GND el MAX485 queda escuchando mientras transmite: en el banco esto daba lecturas que fallaban o llegaban tarde, aunque las escrituras parecían andar. Se resolvió puenteando RE con DE.
- **Terminación: la llave DIP R-EMS RTU del inversor.** Conecta una resistencia de 120 Ω integrada en el inversor entre A y B. Con el EMS original va en OFF (confirmado); con nuestro módulo, a determinar: ver banco.md, "RS485: problemas abiertos" (8 de diciembre), que tiene el estado actual y la hipótesis de la polarización.
  - **Con el EMS original, confirmado en el banco (4 de diciembre):** con la llave en ON el inversor dejó de responderle a todos; con OFF volvió a andar. El EMS ya trae su propia terminación o polarización, y la resistencia del inversor sumada a esa deja la línea sin un estado de reposo válido.
  - **Con el ESP32 (*a verificar* con `hil_inverter`):** también OFF. El cable es de pocos metros, y a 115200 bps un bit dura unos 8,7 µs: los rebotes en un tramo así se apagan en decenas de nanosegundos, mucho antes de que el receptor lea el bit. La terminación importa en tramos de decenas de metros o más. Además, muchos módulos MAX485 traen 120 Ω soldados (marcados "121"): con eso hay una sola terminación, que alcanza.
  - **Si algún día hace falta terminar** (cable largo): exactamente dos resistencias, una en cada extremo del cable, y polarización en un solo punto. Que el cable no sea de 120 Ω (un UTP tiene unos 100 Ω) no es un problema a estas distancias.
  - **Para verificar cuántas terminaciones hay:** con todo apagado, medir la resistencia entre A y B. ~120 Ω es una; ~60 Ω, dos; 40 Ω o menos, sobra alguna.
- En una captura con el sniffer, el inversor respondió en unos 60 ms por transacción.

### 4.2 RS485 de la alarma de gas

| MAX485 | ESP32 / equipo |
| --- | --- |
| DI | GPIO 27 (TX1) |
| RO | GPIO 26 (RX1), **a través de un divisor de tensión** |
| DE y RE, puenteados | GPIO 25, directo |
| A, B | A y B de la alarma de gas |
| VCC | 5 V |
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
| VCC, GND | Placa de expansión |
| CANH, CANL | CANH y CANL del BMS |

- **Cristal de 8 MHz** (el componente dice `8.000` / `80000H208`). El firmware lo configura así; un módulo con cristal de 16 MHz no funciona sin cambiar el código.
- **500 kbps**, tramas extendidas de 29 bits. El BMS tiene que estar configurado en protocolo **Pylontech HV**: soporta varios, y es el que está documentado.
- El BMS responde con **dirección 0**: manda los IDs 0x4210 a 0x4280 tal cual, aunque el protocolo habla de direcciones 1 a 15. Con un solo pedido `0x4200` al arrancar sigue mandando sin pausa (verificado en el banco, `docs/banco.md`).
- Alimentado desde la placa de expansión. Los niveles del SPI y la terminación del CAN ya están resueltos en el módulo.
- Usa el bus SPI VSPI (18, 19 y 23) solo; la pantalla va en otro bus (sección 4.4).

### 4.4 Pantalla ST7735 de 1,8 in

Va en su propio bus SPI (HSPI del ESP32), separado del de MCP2515 (VSPI): el cableado del CAN no se toca y no se comparte nada.

| Pantalla | ESP32 |
| --- | --- |
| SCK (SCL) | GPIO 32 |
| SDA (MOSI) | GPIO 13 |
| CS | GPIO 5 |
| A0 (DC) | GPIO 21 |
| RESET (RST) | 3,3 V |
| VCC | 3,3 V |
| LED (BL) | 3,3 V |
| GND | GND |

- **RESET a 3,3 V.** Es activo en bajo: en alto, el controlador no se resetea por hardware. Al encenderse se resetea solo, y el firmware le manda el comando de reset (SWRESET) cada vez que la inicializa, así que un reinicio del ESP32 la deja como nueva.
- **LED a 3,3 V:** retroiluminación al máximo. El módulo trae su resistencia en serie.
- **Variante del panel:** el firmware usa `INITR_BLACKTAB`. Si en `hil_display` los colores no coinciden con los nombres de las barras, o queda una franja de basura en un borde, se prueba `INITR_GREENTAB` o `INITR_REDTAB` (`drivers/display.cpp`). El color de la pestaña del film protector no lo garantiza en las pantallas genéricas.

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
| VCC | Fuente externa |
| GND | Común con el ESP32, salvo que el módulo esté optoacoplado con alimentación separada |

Un solo relé maneja los cuatro ventiladores. `HIGH` enciende. Al arrancar, el GPIO 14 puede dar un pulso corto: los ventiladores pueden arrancar un instante, lo que es aceptable. Después el firmware los deja apagados hasta el primer ciclo de control, en la primera vuelta del lazo: el relé y los ventiladores comparten la fuente con la placa, y encenderlos mientras arranca el WiFi puede provocar reinicios por baja tensión (banco, 9 de diciembre).

**Pendiente: relé normal cerrado.** El control térmico no depende de la comunicación con el inversor: usa el DHT y las celdas del BMS (CAN), y maneja este relé. Si falla el Modbus, los ventiladores siguen andando, y el inversor se apaga solo a los 30 s (timeout de EMS, 339 = 1): queda solo el bypass a la red, sin electrónica de potencia que caliente. Lo que no está cubierto es la **falla total de la placa**: con el relé normal abierto, los ventiladores quedan apagados. Con un relé (o contacto) **normal cerrado**, los ventiladores andan siempre que la placa no los apague. Implica:
- Invertir la lógica en el firmware: `HIGH` apaga.
- En operación normal (ventiladores apagados) la bobina queda energizada todo el tiempo: consumo y calor del relé.
- Al arrancar, los ventiladores andan hasta el primer ciclo de control. Como comparten la fuente con la placa, vuelve el riesgo de reinicio por baja tensión con el arranque del WiFi: conviene alimentar los ventiladores aparte, o con más margen.

El relé de las placas calefactoras no se conecta por ahora (ver GPIO 12 en la sección 3).

## 5. Verificaciones en el banco

- [ ] GPIO 13, 21 y 32 libres en la placa de expansión; pantalla funcionando en su bus (SCK 32, SDA 13, DC 21, CS 5).
- [ ] El GPIO 15 (CS del CAN) no afecta el arranque.
- [ ] Llave R-EMS RTU del inversor: OFF con el EMS original; con nuestro módulo, a determinar (banco.md, "RS485: problemas abiertos").
