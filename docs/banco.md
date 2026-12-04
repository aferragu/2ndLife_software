# Pruebas de banco

Dos partes:

- **[Parte 1](#parte-1--un-periférico-por-vez):** una prueba por periférico, para verificar el cableado y el equipo de a uno.
- **[Parte 2](#parte-2--firmware-de-la-etapa-4-control-en-seco):** el firmware de la etapa 4 completo, con el control calculando sus salidas sin escribirlas en el inversor.

Ninguna de las dos escribe en el inversor. Cableado y pines: [hardware_connection.md](hardware_connection.md).

---

# Parte 1 — Un periférico por vez

Cada prueba es un programa chico en `test/hil/` que usa **los mismos drivers y parsers del firmware**: lo que funciona acá es el código que después corre.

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

## Registro de la parte 1

| Fecha | Prueba | Resultado | Notas (valores anotados, problemas) |
| --- | --- | --- | --- |
| 2026-12-02 | `hil_dht_relay` | OK | DHT: 28 lecturas seguidas sin fallas, ~20,7 °C y 43 %. Relé: se prende y apaga con `f`; activo en alto (`HIGH` = encendido), como supone el firmware. La temperatura sube al calentar el sensor con la mano |
| 2026-12-02 | `hil_mqtt` | OK, con pendientes | Conecta y publica la telemetría y los atributos de cliente. Atributos compartidos: `telemetry_period_ms` = 30000 se aplica; `safe_limit_power` = 99 se rechaza y queda en `sys_config_rejected`; con 30 se aplica y `sys_config_rejected` se vacía. Pendientes: el corte de internet con el WiFi andando, y el RPC (se prueba en la etapa 4, cuando haga algo) |
| 2026-12-02 | `hil_gas` | Falla | `response timed out` en todas las lecturas (la alarma no contesta). Causa: DE y RE mal conectados en el MAX485 del gas (lo mismo que en el del inversor); queda pendiente corregirlo y repetir la prueba |
| 2026-12-02 | `hil_can` | OK, con pendientes | `MCP2515: ready`. Llegan los seis frames, unas 9 por segundo, con edad menor a 1 s; `requests` queda en 1 (un solo pedido alcanza); `overflows` 0. Hay otras ~9 tramas por segundo de IDs que el firmware no usa (`ignored`). El BMS responde con **dirección 0** (IDs 0x4210 a 0x4280 sin sumar nada). Valores en reposo: 346,5 V, SOC 99 %, SOH 100 %, celdas 3,829–3,857 V, 15–17 °C, estado *sleep*, pedido de balanceo activo, sin fallas, alarmas ni protecciones. Límites del BMS: corte de carga 373 V y de descarga 265 V; corriente máxima de carga 50 A y de descarga 81 A. `heartbeat` siempre en 0. Pendientes: el signo de la corriente cargando y descargando; comparar los valores con el software del BMS; 0 A se muestra como corriente positiva (+0,00004 A: el ESP32 fusiona la multiplicación por 0,1 y la resta del offset en coma flotante), a corregir aplicando el offset en enteros |
| 2026-12-02 | `hil_inverter` | Falla, pendiente | Primero `response timed out` en todas las lecturas. Faltaba conectar un pin del MAX485: con eso algunas lecturas responden. DE y RE siguen sin puentear; se repite la prueba cuando estén puenteados. La configuración (pines 17/16/4, 115200 bps, dirección 1) es la misma de v1 |
| | | | |

---

# Parte 2 — Firmware de la etapa 4 (control en seco)

El firmware completo corre las máquinas de estados, las protecciones y el resolvedor cada 1 s ([estados.md](estados.md)). Las salidas del inversor **se calculan y se muestran, pero no se escriben**: el modo seguro, un apagado por protección o un cambio de corriente quedan en el ESP32 y en ThingsBoard, el inversor no se entera. Lo único que actúa de verdad son los **ventiladores**.

El objetivo es confirmar que las lecturas reales llegan bien a la lógica, que ya está probada en la PC (`test/native/test_control`).

## Antes de empezar

- **Firmware:** la rama de la etapa 4.
  ```
  git fetch
  git checkout firmware/etapa-4
  pio run -e esp32 -t upload -t monitor
  ```
- **Dispositivo de ThingsBoard:** el firmware completo usa `TB_ACCESS_TOKEN`. Para el banco conviene que sea el **dispositivo de prueba**: poner su token también en `TB_ACCESS_TOKEN` mientras dure la prueba.
- **Atributos compartidos:** en el dispositivo, **borrar** `limit_power` si existe (se agrega en el paso 2).
- **Equipos:** BMS por CAN, DHT y relé de ventiladores. El inversor y la alarma de gas, si ya tienen DE y RE puenteados.
- **Inversor:** no puede haber otro EMS en el mismo bus RS485 (un solo maestro Modbus). Si el inversor está encendido y tenía configurado el timeout de EMS, se va a apagar a los 30 s porque nadie le escribe: es esperable.
- **RPC:** para mandar `reset_protection` hace falta un dashboard con el widget *RPC debug terminal* (en *Control widgets*) apuntando al dispositivo. Ahí se escribe `reset_protection {"target":"thermal"}` y se ve la respuesta.

## Cómo leer el resumen

Cada 10 s el monitor muestra un bloque. Las líneas del control son estas:

```
  control: cloud CONNECTED (safe mode 0), grid ON_GRID, thermal MONITOR, battery OFFLINE
  protections: temp high 0, temp critical 0, gas 0, soc min 0, soc min island 0, bms invalid 0, dht down 0, gas sensor down 0
  outputs (dry run): inverter ON (650), 353 = -40.0 kW, 764 charge 25.0 A, 763 discharge 81.0 A, 6000s BMS values, fans OFF
```

- `control`: estado de las máquinas A (ThingsBoard), B (red), D (térmica) y E (batería).
- `protections`: 1 = activa.
- `outputs (dry run)`: lo que el firmware escribiría en el inversor, y los ventiladores (esos sí se aplican).

## E1. Arranque y lecturas

- [ ] `[can] MCP2515 ready`.
- [ ] `bms: frames 0x3F`: llegan los seis tipos de frame.
- [ ] `dht: up` con una temperatura razonable.
- [ ] `cloud: connected`.
- [ ] `battery OFFLINE` si el BMS está en *sleep* (como en la parte 1); `STANDBY` si está despierto y sin corriente.

## E2. Modo seguro al arrancar

Sin `limit_power` en el dispositivo:

- [ ] `cloud STARTUP (safe mode 1)` aunque MQTT esté conectado.
- [ ] `353 = -35.0 kW` (`safe_limit_power`).
- [ ] En ThingsBoard, `sys_safe_mode = true`.

Agregar el atributo compartido `limit_power` = 40 (Integer o Double). En el ciclo siguiente:

- [ ] `cloud CONNECTED (safe mode 0)`.
- [ ] `353 = -40.0 kW`.
- [ ] `sys_safe_mode = false`.

## E3. Salidas calculadas

Con el BMS válido (`bms invalid 0`):

- [ ] `764 charge` = el menor entre `charge_current_a` (25) y la corriente máxima de carga del BMS (50 en la parte 1): **25 A**.
- [ ] `763 discharge` = el menor entre `inv_max_discharge_a` (90) y la máxima de descarga del BMS (81): **81 A**.
- [ ] Cambiar `charge_current_a` a 10: `764 charge 10.0 A`.
- [ ] Cambiar `limit_power` a 30: `353 = -30.0 kW`. Volverlo a 40.

## E4. Pérdida de ThingsBoard

Apagar el WiFi (o el router) con el ESP32 andando:

- [ ] Durante los primeros 30 s (`cloud_timeout_ms`) sigue `CONNECTED`.
- [ ] Pasados los 30 s: `cloud NO_CLOUD (safe mode 1)` y `353 = -35.0 kW`.
- [ ] Las demás líneas se siguen actualizando: el lazo no se traba.

Volver a prender el WiFi:

- [ ] Reconecta solo (`cloud: connected` en el resumen) y, al llegar los atributos, `cloud CONNECTED` y `353 = -40.0 kW`.
- [ ] En ThingsBoard, `sys_safe_mode` pasó a `true` y volvió a `false`.

## E5. Ventiladores

Para no tener que calentar mucho el sensor, bajar los umbrales cerca de la temperatura del ambiente: por ejemplo `cool_off_c` = 22 y `cool_on_c` = 25 si el ambiente está a unos 21 °C. Cambiarlos **en ese orden**: siempre tiene que cumplirse `cool_off_c < cool_on_c < cool_pot_c < cool_critical_c`, y un cambio que la rompa se rechaza (aparece en `sys_config_rejected`).

- [ ] Calentar el DHT por encima de `cool_on_c` (con la mano o un secador): `thermal COOLING`, `fans ON` y el relé se prende.
- [ ] Dejarlo enfriar por debajo de `cool_off_c`: `thermal MONITOR`, `fans OFF` y el relé se apaga.
- [ ] Entre los dos umbrales no cambia (histéresis).

## E6. Temperatura alta y crítica

Bajar los umbrales al mínimo permitido, en este orden: `cool_pot_c` = 35 y después `cool_critical_c` = 40 (con `cool_off_c` 22 y `cool_on_c` 25 del paso anterior). Calentar el DHT con un secador, con cuidado:

- [ ] Por encima de 35 °C: `temp high 1` y `prot_temp_high = true`. El inversor sigue `ON`: es solo aviso.
- [ ] Por encima de 40 °C: `temp critical 1`, `inverter OFF (651)`, `fans ON`; en ThingsBoard `prot_temp_critical = true` e `inv_shutdown = true`.
- [ ] Dejar enfriar por debajo de 35 °C: sigue `temp critical 1` y `inverter OFF` (latch).
- [ ] Con la temperatura todavía por encima de 35 °C, `reset_protection {"target":"thermal"}` responde `condition still present`.
- [ ] Por debajo de 35 °C, responde `reset` y el inversor vuelve a `ON (650)` en ese mismo momento.
- [ ] Un segundo `reset_protection` responde `protection not active`.

Al terminar, **volver los cuatro umbrales a sus valores por defecto, en este orden**: `cool_critical_c` = 60, `cool_pot_c` = 50, `cool_on_c` = 35 y `cool_off_c` = 30. En otro orden alguno se rechaza por romper la relación entre ellos.

## E7. Sensores caídos

- [ ] Desconectar el DHT: a los ~9 s (3 lecturas fallidas) `dht down 1`, `fans ON` y `env_sensor_ok = false`. Reconectar: vuelve solo.
- [ ] Desconectar el CAN (CANH/CANL): a los 5 s (`bms_timeout_ms`) `bms invalid 1`, `764 charge 0.0 A`, `763 discharge 0.0 A`, `6000s currents 0`, `battery OFFLINE` y `bms_data_ok = false`. El inversor sigue `ON`: es una limitación, no un apagado. Reconectar: vuelve solo.

## E8. Gas (si la alarma ya responde)

- [ ] Con el botón de prueba del detector o gas de prueba, al llegar a nivel 1: `gas 1`, `inverter OFF (651)`, `fans ON`, `prot_gas = true`.
- [ ] Con la alarma todavía activa, `reset_protection {"target":"gas"}` responde `condition still present`.
- [ ] Con la alarma de vuelta en normal, sigue `gas 1` (latch) hasta el rearme, que responde `reset`.

## E9. Red e isla (si el inversor ya responde y se puede cortar la red de forma segura)

- [ ] Con red: `grid ON_GRID`.
- [ ] Cortando la red: a los 5 s (`offgrid_confirm_ms`) `grid ISLAND`, `353 = 0.0 kW`, `763 discharge` limitado a 25 kW / tensión del pack (unos 72 A a 346 V) y `off_grid = true`. Esto también verifica el bit 13 del registro 52.
- [ ] Un corte de menos de 5 s no cambia el estado.
- [ ] Al volver la red, a los 5 s `grid ON_GRID`.

**No se prueban en el banco:** el SOC mínimo y el SOC bajo en isla (haría falta descargar la batería) y el signo de la corriente (haría falta cargarla o descargarla). Están cubiertos por las pruebas de la PC y quedan para la etapa 5.

## Registro de la parte 2

| Fecha | Paso | Resultado | Notas |
| --- | --- | --- | --- |
| | | | |
