# Pruebas de banco

Una prueba por periférico, para verificar el cableado y el equipo de a uno antes de probar el firmware completo. Cada prueba es un programa chico en `test/hil/` que usa **los mismos drivers y parsers del firmware**: lo que funciona acá es el código que después corre. Ninguna escribe en el inversor.

Cableado y pines: [hardware_connection.md](hardware_connection.md).

## Cómo se corre

```
pio run -e hil_can -t upload -t monitor
```

Cambiando `hil_can` por la prueba que corresponda. El monitor serie va a 115200. Las pruebas que aceptan teclas las leen del monitor: en VS Code, hacer clic dentro de la terminal del monitor y escribir la letra. Cada tecla tiene que mostrar una respuesta en el monitor (por ejemplo `fan relay ON`); si no aparece, la tecla no llegó.

Al terminar, volver a cargar el firmware (`pio run -e esp32 -t upload`).

## Orden sugerido

Primero lo que no necesita otros equipos, después lo que sí:

| # | Prueba | Necesita |
| --- | --- | --- |
| 1 | `hil_display` | Solo la pantalla |
| 2 | `hil_dht_relay` | DHT22 y relé de ventiladores |
| 3 | `hil_mqtt` | WiFi y un dispositivo de prueba en ThingsBoard; ningún equipo. Se puede hacer en el escritorio |
| 4 | `hil_can` | BMS conectado por CAN |
| 5 | `hil_gas` | Alarma de gas conectada por RS485 |
| 6 | `hil_inverter` | Inversor conectado por RS485 |
| 7 | Firmware completo | Todo lo anterior |

---

## 1. Pantalla (`hil_display`)

**Qué hace.** Muestra la pantalla de inicio del firmware y, un segundo y medio después, tres barras (roja, verde y azul) con su nombre escrito, y un marco blanco en el borde.

**Qué mirar:**

- [ ] La pantalla enciende y muestra "2ndLife" al principio: los pines DC (21), RST (32) y CS (5) están bien.
- [ ] Cada barra es del color que dice su nombre. Si el rojo y el azul están cambiados, la variante del panel no es `INITR_BLACKTAB`.
- [ ] El marco blanco se ve completo en los cuatro bordes. Si falta un borde o aparece una franja con basura, también es la variante.

Si hay que cambiar la variante, probar `INITR_GREENTAB` o `INITR_REDTAB` en `src/drivers/display.cpp`.

## 2. DHT22 y relé de ventiladores (`hil_dht_relay`)

**Qué hace.** Lee el DHT cada 3 s. El relé arranca **apagado**; la tecla `f` lo prende y lo apaga.

**Qué mirar:**

- [ ] Temperatura y humedad razonables para el gabinete.
- [ ] Al calentar el sensor con la mano, la temperatura sube.
- [ ] Casi ninguna lectura fallida.
- [ ] Con `f` los ventiladores arrancan y paran.

## 3. ThingsBoard (`hil_mqtt`)

**Qué hace.** Se conecta a ThingsBoard y publica datos inventados que varían despacio, como si estuvieran todos los equipos. No hace falta ningún equipo conectado, solo WiFi.

**Antes de correrla:**

- Crear en ThingsBoard un **dispositivo de prueba**, aparte del real, y poner su token como `TB_TEST_ACCESS_TOKEN` en `include/credentials.h` (ver `credentials.example.h`). Así los datos inventados no quedan en el dispositivo real.
- Los parámetros que reciba se guardan en un espacio de la flash aparte: no cambian la configuración que usa el firmware.

**Qué mirar** (en el monitor y en el dispositivo de prueba):

- [ ] El monitor muestra `MQTT connected`.
- [ ] En *Latest telemetry* aparecen las keys `bms_*`, `inv_*`, `grid_*` y `env_*` de [telemetria.md](telemetria.md), cada 20 s.
- [ ] En *Client attributes* aparecen `sys_fw_version` (`bench-test`), `inv_fw_version` y los `*_ok` en `true`. La tabla muestra 10 por página: algunos quedan en la segunda.
- [ ] Al agregar el atributo compartido `telemetry_period_ms` = 30000, el monitor muestra `parameter telemetry_period_ms: 20000 -> 30000` y la telemetría pasa a cada 30 s.
- [ ] El token de prueba es el correcto: si el monitor muestra `connection failed (state 5)`, ThingsBoard lo rechaza.
- [ ] Al poner `safe_limit_power` = 99, aparece `sys_config_rejected` = `safe_limit_power=99 (out of range)` y el monitor no muestra el cambio. Al mandar después un valor válido, `sys_config_rejected` queda vacío.
- [ ] El RPC `reset_protection` (desde un widget o la API) recibe `{"ok": false, "error": "protections not implemented yet"}`.
- [ ] Cortando internet en el router, con el WiFi andando: el monitor sigue mostrando una línea cada 5 s (el lazo no se traba), `longest pass` no pasa de unos 4000 ms y no hay reinicios. Al volver internet, reconecta solo (reintentos a los 5, 10, 20 y cada 30 s).

## 4. BMS por CAN (`hil_can`)

**Qué hace.** Solo el BMS. Cada 2 s muestra qué frames llegaron y hace cuánto, la dirección del BMS, los contadores y todos los valores decodificados. La tecla `r` manda un pedido `0x4200` a mano.

**Qué mirar:**

- [ ] Al arrancar dice `MCP2515: ready`.
- [ ] Llegan los seis tipos de frame (4210 a 4280) y su edad se mantiene por debajo de 1 s: `all six frames recent: YES`.
- [ ] `requests` queda en 1: un solo pedido alcanza para que el BMS siga mandando. Si sube, el BMS dejó de mandar en algún momento y el ESP32 volvió a pedir.
- [ ] `overflows` en 0 o casi.
- [ ] Anotar la `address` del BMS.
- [ ] **Signo de la corriente:** cargando la batería, la corriente es positiva; descargando, negativa.
- [ ] Tensión, SOC, temperaturas de celda y límites razonables, comparados con lo que muestra el software del BMS.

## 5. Alarma de gas (`hil_gas`)

**Qué hace.** Lee el bloque 7000–7015 cada 3 s y muestra los registros crudos y lo decodificado, con el tiempo de cada lectura.

Es la única comunicación que **nunca se probó con el equipo**: la dirección (1), la velocidad (9600) y los registros salen del código de v1.

**Qué mirar:**

- [ ] Las lecturas no fallan.
- [ ] Puntos de alarma, rango, unidad y tipo de gas coinciden con la configuración de la alarma.
- [ ] La concentración es cercana a 0 en aire limpio.
- [ ] Si la alarma tiene botón de prueba o hay gas de prueba, el estado pasa a `ALARM LEVEL 1` o `2`.

Si da `response timed out`, la alarma no contestó nada: es cableado o configuración, no el registro. Revisar en este orden: DE **y** RE puenteados al GPIO 25 (si DE queda suelto, el módulo nunca transmite), A y B invertidos, la dirección, la velocidad y la paridad configuradas en la alarma (el firmware usa 1, 9600, 8N1).

## 6. Inversor (`hil_inverter`)

**Qué hace.** Solo lecturas. Lee la versión una vez, los registros 32 y 52 cada 2 s, y los bloques AC, DC y red cada 10 s. Muestra cuánto tarda cada transacción.

**Qué mirar:**

- [ ] Todas las lecturas responden. Anotar la versión.
- [ ] Tiempos por transacción: decenas de milisegundos. Anotar mínimo, promedio y máximo.
- [ ] **Registro 52, bit 13:** con la red conectada debe dar `grid present 1`. Si se puede cortar la red de forma segura, debe pasar a 0. Si da al revés, la versión en chino de la tabla está mal y hay que invertir `inverter_grid_present()`.
- [ ] Potencias, tensiones y frecuencia razonables, comparadas con la pantalla del inversor.
- [ ] La llave R-EMS RTU del inversor en ON.

## 7. Firmware completo

Con todo verificado, el firmware (`pio run -e esp32 -t upload -t monitor`) muestra cada 10 s un resumen de todo. Lo que queda por ver es lo que depende de que todo corra junto:

- [ ] Desconectando inversor, alarma de gas y DHT a la vez, el `max` de las vueltas queda por debajo de 3 s y los demás siguen actualizándose.
- [ ] El GPIO 15 (CS del CAN) no impide arrancar: probar varios reinicios con el MCP2515 conectado.

---

## Registro de resultados

| Fecha | Prueba | Resultado | Notas (valores anotados, problemas) |
| --- | --- | --- | --- |
| 2026-12-02 | `hil_dht_relay` | OK | DHT: 28 lecturas seguidas sin fallas, ~20,7 °C y 43 %. Relé: se prende y apaga con `f`; activo en alto (`HIGH` = encendido), como supone el firmware. La temperatura sube al calentar el sensor con la mano |
| 2026-12-02 | `hil_mqtt` | OK, con pendientes | Conecta y publica la telemetría y los atributos de cliente. Atributos compartidos: `telemetry_period_ms` = 30000 se aplica; `safe_limit_power` = 99 se rechaza y queda en `sys_config_rejected`; con 30 se aplica y `sys_config_rejected` se vacía. Pendientes: el corte de internet con el WiFi andando, y el RPC (se prueba en la etapa 4, cuando haga algo) |
| 2026-12-02 | `hil_gas` | Falla | `response timed out` en todas las lecturas (la alarma no contesta). Causa: DE y RE mal conectados en el MAX485 del gas (lo mismo que en el del inversor); queda pendiente corregirlo y repetir la prueba |
| 2026-12-02 | `hil_can` | OK, con pendientes | `MCP2515: ready`. Llegan los seis frames, unas 9 por segundo, con edad menor a 1 s; `requests` queda en 1 (un solo pedido alcanza); `overflows` 0. Hay otras ~9 tramas por segundo de IDs que el firmware no usa (`ignored`). El BMS responde con **dirección 0** (IDs 0x4210 a 0x4280 sin sumar nada). Valores en reposo: 346,5 V, SOC 99 %, SOH 100 %, celdas 3,829–3,857 V, 15–17 °C, estado *sleep*, pedido de balanceo activo, sin fallas, alarmas ni protecciones. Límites del BMS: corte de carga 373 V y de descarga 265 V; corriente máxima de carga 50 A y de descarga 81 A. `heartbeat` siempre en 0. Pendientes: el signo de la corriente cargando y descargando; comparar los valores con el software del BMS; 0 A se muestra como corriente positiva (+0,00004 A: el ESP32 fusiona la multiplicación por 0,1 y la resta del offset en coma flotante), a corregir aplicando el offset en enteros |
| 2026-12-02 | `hil_inverter` | Falla, pendiente | Primero `response timed out` en todas las lecturas. Faltaba conectar un pin del MAX485: con eso algunas lecturas responden. DE y RE siguen sin puentear; se repite la prueba cuando estén puenteados. La configuración (pines 17/16/4, 115200 bps, dirección 1) es la misma de v1 |
| | | | |
