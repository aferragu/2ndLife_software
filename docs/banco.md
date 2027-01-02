# Pruebas de banco

Tres partes:

- **[Parte 1](#parte-1--un-periférico-por-vez):** una prueba por periférico, para verificar el cableado y el equipo de a uno.
- **[Parte 2](#parte-2--firmware-de-la-etapa-4-control-en-seco):** el firmware de la etapa 4 completo, con el control calculando sus salidas sin escribirlas en el inversor.
- **[Parte 3](#parte-3--firmware-de-la-etapa-5-escrituras-al-inversor):** el firmware de la etapa 5, que **escribe en el inversor**.

Las partes 1 y 2 no escriben en el inversor. Cableado y pines: [hardware_connection.md](hardware_connection.md).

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
- [ ] En *Latest telemetry* aparecen las keys `bms_*`, `inv_*`, `grid_*` y `env_*` de [telemetria.md](telemetria.md), cada 15 s.
- [ ] En *Client attributes* aparecen `sys_fw_version` (`bench-test`), `inv_fw_version` y los `*_ok` en `true`. La tabla muestra 10 por página: algunos quedan en la segunda.
- [ ] Al agregar el atributo compartido `telemetry_period_ms` = 30000, el monitor muestra `parameter telemetry_period_ms: 15000 -> 30000` y la telemetría pasa a cada 30 s.
- [ ] El token de prueba es el correcto: si el monitor muestra `connection failed (state 5)`, ThingsBoard lo rechaza.
- [ ] Al poner `safe_ongrid_kw` = 99, aparece `sys_config_rejected` = `safe_ongrid_kw=99 (out of range)` y el monitor no muestra el cambio. Al mandar después un valor válido, `sys_config_rejected` queda vacío.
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
- [ ] La llave R-EMS RTU del inversor: ver "RS485: problemas abiertos" (con el EMS original va en OFF; con nuestro módulo, a determinar).

## 7. Firmware completo

Con todo verificado, el firmware (`pio run -e esp32 -t upload -t monitor`) muestra cada 10 s un resumen de todo. Lo que queda por ver es lo que depende de que todo corra junto:

- [ ] Desconectando inversor, alarma de gas y DHT a la vez, el `max` de las vueltas queda por debajo de 3 s y los demás siguen actualizándose.
- [ ] El GPIO 15 (CS del CAN) no impide arrancar: probar varios reinicios con el MCP2515 conectado.

---

## Registro de la parte 1

| Fecha | Prueba | Resultado | Notas (valores anotados, problemas) |
| --- | --- | --- | --- |
| 2026-12-02 | `hil_dht_relay` | OK | DHT: 28 lecturas seguidas sin fallas, ~20,7 °C y 43 %. Relé: se prende y apaga con `f`; activo en alto (`HIGH` = encendido), como supone el firmware. La temperatura sube al calentar el sensor con la mano |
| 2026-12-02 | `hil_mqtt` | OK, con pendientes | Conecta y publica la telemetría y los atributos de cliente. Atributos compartidos: `telemetry_period_ms` = 30000 se aplica; `safe_limit_power` (hoy `safe_ongrid_kw`) = 99 se rechaza y queda en `sys_config_rejected`; con 30 se aplica y `sys_config_rejected` se vacía. Pendientes: el corte de internet con el WiFi andando, y el RPC (se prueba en la etapa 4, cuando haga algo) |
| 2026-12-02 | `hil_gas` | Falla | `response timed out` en todas las lecturas (la alarma no contesta). Causa: DE y RE mal conectados en el MAX485 del gas (lo mismo que en el del inversor); queda pendiente corregirlo y repetir la prueba |
| 2026-12-02 | `hil_can` | OK, con pendientes | `MCP2515: ready`. Llegan los seis frames, unas 9 por segundo, con edad menor a 1 s; `requests` queda en 1 (un solo pedido alcanza); `overflows` 0. Hay otras ~9 tramas por segundo de IDs que el firmware no usa (`ignored`). El BMS responde con **dirección 0** (IDs 0x4210 a 0x4280 sin sumar nada). Valores en reposo: 346,5 V, SOC 99 %, SOH 100 %, celdas 3,829–3,857 V, 15–17 °C, estado *sleep*, pedido de balanceo activo, sin fallas, alarmas ni protecciones. Límites del BMS: corte de carga 373 V y de descarga 265 V; corriente máxima de carga 50 A y de descarga 81 A. `heartbeat` siempre en 0. Pendientes: el signo de la corriente cargando y descargando; comparar los valores con el software del BMS; 0 A se muestra como corriente positiva (+0,00004 A: el ESP32 fusiona la multiplicación por 0,1 y la resta del offset en coma flotante), a corregir aplicando el offset en enteros |
| 2026-12-02 | `hil_inverter` | Falla, pendiente | Primero `response timed out` en todas las lecturas. Faltaba conectar un pin del MAX485: con eso algunas lecturas responden. DE y RE siguen sin puentear; se repite la prueba cuando estén puenteados. La configuración (pines 17/16/4, 115200 bps, dirección 1) es la misma de v1 |
| | | | |

---

## RS485: problemas abiertos (8 de diciembre)

Ninguno de los dos buses RS485 lee con nuestros módulos. Hasta resolverlo no se puede probar el firmware completo con el inversor ni con la alarma de gas. El CAN no está afectado: el BMS lee bien con el módulo a 5 V (confirmado el 8 de diciembre).

### Lo que se sabe

| Bus | Hechos |
| --- | --- |
| **Inversor** | Le contesta al **EMS original** (sniffer el 8 de diciembre), así que el inversor, su puerto `RTU EMS` y su configuración (dirección 1, 115200) están bien. Con nuestro módulo el pedido **sale completo e idéntico** al del EMS (por ejemplo, registro 32, cantidad 1) y el inversor **no contesta**: `response timed out` (unos 2009 ms, el timeout completo de la biblioteca: no vuelve ni un byte). Se probó con el módulo a 5 V y a 3,3 V, con A y B verificados, alimentando el ESP32 de la misma fuente que el EMS y también desde la PC (otra masa). El sniffer estaba **en los bornes del inversor**, en otra PC: el pedido **llega** bien hasta el inversor |
| **Gas** | **Nunca leyó**, ni con la v1 ni ahora. `response timed out` con los dos módulos MAX485 (también con el del inversor) y a 5 V y 3,3 V. La dirección (1), la velocidad (9600 8N1) y los registros (7000–7015) salen del código de la v1 y nunca se confirmaron con el equipo |
| **Código** | La parte Modbus de la v1 (la de Nicolás) y la actual son iguales: mismos pines (inversor TX 17, RX 16, DE/RE 4; gas TX 27, RX 26, DE/RE 25), velocidades, direcciones, manejo del DE/RE y biblioteca (ModbusMaster 2.0.1). La diferencia está en el hardware o en el armado |
| **Cableado del ESP32** | DI al GPIO 27, RO al 26, DE y RE juntos al 25 (gas); ídem 17, 16 y 4 (inversor), en las patas marcadas P27, etc., de la placa de expansión |

**Tensión entre A y B en reposo** (tester, bus con poco tráfico): **decenas de mV con el EMS original, unos 3 mV con nuestro módulo.** La norma pide al menos 200 mV en reposo para que los receptores distingan el reposo del ruido.

**Registro del 2 de diciembre:** dice que con el inversor "algunas lecturas responden". No es seguro que haya leído: en ese momento RE estaba a GND y DE sin puentear.

### Hipótesis principal: falta polarización

Entre tramas nadie transmite, y lo que mantiene la línea en reposo (A por encima de B) son resistencias de polarización. Con unos 3 mV, el receptor del inversor ve ruido, se desincroniza y no reconoce el comienzo del pedido, aunque el pedido salga perfecto. Explica a la vez:

- que con el EMS ande y con nuestro módulo no, con la trama idéntica: el EMS trae algo de polarización; nuestro módulo trae una resistencia de 120 Ω que tira el reposo a casi cero y, como mucho, una polarización débil;
- que la llave R-EMS en ON haya dejado mudo al inversor también con el EMS (4 de diciembre): sumó 120 Ω y bajó todavía más el reposo;
- que el gas no conteste nunca: mismo tipo de módulo;
- que `hil_inverter` "oscilara" antes.

No explica todo con certeza: el EMS también da menos de 200 mV y anda. Por eso hay que probarlo.

**Por qué el sniffer entiende la trama y el inversor no:** los adaptadores USB-RS485 modernos suelen traer receptores *fail-safe*, que con la línea en 0 V interpretan reposo y decodifican bien. Un receptor más viejo, como el que puede tener el inversor, con 0 V queda en zona indefinida.

**Otra posibilidad:** espacios de tiempo entre bytes dentro de la trama, que el sniffer tolera (espera hasta 1,85 ms) y el inversor no. Solo se ve con osciloscopio.

**A confirmar:** si el EMS estaba físicamente desconectado del bus durante las pruebas con nuestro módulo, o solo apagado (un transceptor apagado pero conectado puede cargar la línea). Y si alguna vez el inversor le contestó a nuestros módulos: puede que nunca haya andado.

### La llave R-EMS RTU del inversor

Conecta una resistencia de 120 Ω entre A y B en el inversor.

- **Con el EMS original: OFF** (confirmado el 4 de diciembre: en ON el inversor dejó de responder).
- **Con nuestro módulo: a determinar.** Con la hipótesis de la polarización, en ON empeora (agrega carga sin agregar polarización); la propuesta es OFF y polarización en nuestro módulo. Se decide con la prueba del paso 4 del plan.

### Plan

Cada paso descarta algo antes de pasar al siguiente.

1. **Nicolás:** si le anduvo el inversor (y el gas) y cómo: qué módulo, alimentación (5 o 3,3 V), si le sacaron la resistencia de 120 Ω o agregaron otras, a qué bornes del inversor, con o sin el EMS, posición de la llave R-EMS, cable, masa. Fotos si tiene.
2. **Patas de la placa de expansión:** con el tester en continuidad, de P27 al pin GPIO27 del módulo ESP32; ídem P26, P25, P17, P16 y P4.
3. **Cada módulo:** chip (MAX485 va a 5 V), alimentación, DE y RE juntos al pin correcto, GND común con el equipo, A y B en los bornes correctos (fila `RTU EMS` del inversor; bornera del detector). Anotar las resistencias que trae soldadas cerca de A y B (una de 120 Ω marcada "121" y otras dos hacia VCC y GND).
4. **Adaptador USB-RS485 como maestro, antes de modificar nada:** solo el adaptador en A y B del inversor (sin nuestro módulo ni el EMS), desde una PC con QModMaster o Modbus Poll (115200 8N1, dirección 1, función 03, registro 32, cantidad 1). Si contesta, medir A–B en reposo con el adaptador solo: más de 200 mV confirma la polarización. Si no contesta, no es nuestro hardware: es el bus o el inversor sin el EMS.
5. **Polarización:** agregar a nuestro módulo una resistencia de 1 kΩ de A a 5 V y otra de 1 kΩ de B a GND (en bornes o protoboard, sin soldar). Medir A–B en reposo: tiene que pasar los 200 mV (unos 280 mV con los 120 Ω del módulo). Probar `hil_inverter` con la llave R-EMS en OFF.
   Alternativas a las resistencias en el aire: sacar del módulo la resistencia de 120 Ω (marcada "121"), poner las resistencias en las borneras de tornillo con un dupont al pin VCC o GND, o cambiar a un módulo con polarización o receptor *fail-safe*.
6. **Si con polarización sigue sin contestar:** osciloscopio en DI (17) y DE (4), y en A–B, para ver espacios entre bytes o el momento en que baja el DE.
7. **Gas:** con el bus del inversor resuelto, aplicar lo mismo al módulo del gas. Conseguir marca y modelo del detector y su manual: si habla Modbus RTU, dirección, velocidad, paridad y registros.

### Qué se puede probar mientras tanto

El firmware de la etapa 4 no escribe en el inversor. De la parte 2, **E1 a E7 no dependen del RS485**. Quedan bloqueados **E8** (gas) y **E9** (red e isla).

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
- **Atributos compartidos:** en el dispositivo, **borrar** `grid_import_kw` si existe (se agrega en el paso 2).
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

Sin `grid_import_kw` en el dispositivo:

- [ ] `cloud STARTUP (safe mode 1)` aunque MQTT esté conectado.
- [ ] `353 = -36.0 kW` (`safe_ongrid_kw`).
- [ ] En ThingsBoard, `sys_safe_mode = true`.

Agregar el atributo compartido `grid_import_kw` = 40 (Integer o Double). En el ciclo siguiente:

- [ ] `cloud CONNECTED (safe mode 0)`.
- [ ] `353 = -40.0 kW`.
- [ ] `sys_safe_mode = false`.

## E3. Salidas calculadas

Con el BMS válido (`bms invalid 0`):

- [ ] `764 charge` = el menor entre `charge_current_a` (25) y la corriente máxima de carga del BMS (50 en la parte 1): **25 A**.
- [ ] `763 discharge` = el menor entre `inv_max_discharge_a` (90) y la máxima de descarga del BMS (81): **81 A**.
- [ ] Cambiar `charge_current_a` a 10: `764 charge 10.0 A`.
- [ ] Cambiar `grid_import_kw` a 30: `353 = -30.0 kW`. Volverlo a 40.

## E4. Pérdida de ThingsBoard

Apagar el WiFi (o el router) con el ESP32 andando:

- [ ] Durante los primeros 30 s (`cloud_timeout_ms`) sigue `CONNECTED`.
- [ ] Pasados los 30 s: `cloud NO_CLOUD (safe mode 1)` y `353 = -36.0 kW`.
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

---

# Parte 3 — Firmware de la etapa 5 (escrituras al inversor)

El firmware de la etapa 5 hace lo mismo que el de la etapa 4 y además **escribe las salidas en el inversor**: la configuración, el bloque de batería (6000 a 6010), los límites de corriente (763, 764), el setpoint de red (353) y el encendido o apagado (650 o 651). Qué escribe y cuándo: [firmware.md](firmware.md), sección 3. En qué se diferencia del EMS original: [ems_original.md](ems_original.md), sección 8.

La prueba va de menos a más: primero sin escribir (F1), después escribiendo sin carga (F2 a F10), y la isla al final (F11).

## Antes de empezar

- **Parte 2 hecha:** las salidas calculadas ya se verificaron con la etapa 4.
- **Firmware:** la rama de la etapa 5.
  ```
  git fetch
  git checkout firmware/etapa-5
  ```
- **Un solo maestro en el RS485:** el ESP32 es el único que le habla al inversor. Nada del EMS original ni de v1 conectado.
- **DE y RE puenteados** en el MAX485 del inversor, y `hil_inverter` respondiendo (parte 1, prueba 6).
- **Sin vehículo ni cargador** conectados, salvo donde se indica.
- **Alguien junto al inversor** con acceso a su seccionador, por si hay que cortarlo a mano.
- **Dispositivo de prueba** de ThingsBoard en `TB_ACCESS_TOKEN`, con `grid_import_kw` = 40 y los demás atributos compartidos en sus valores por defecto (los umbrales de temperatura, sobre todo).

## Cómo leer el resumen

Además de las líneas de la parte 2, el resumen cada 10 s trae:

```
  inverter writes: ok 152, failed 0
  outputs: inverter ON (650), 353 = -40.0 kW, 764 charge 25.0 A, 763 discharge 81.0 A, 6000s BMS values, fans OFF
```

- `inverter writes`: escrituras hechas y fallidas desde el arranque. En régimen suben entre 30 y 60 cada 10 s.
- `outputs`: ahora sin "(read-only build, not written)": lo que se muestra es lo que se escribe.
- Entre resúmenes pueden aparecer líneas del log:
  - `[inverter] write 6009 rejected: illegal data address`: el inversor respondió que no acepta ese registro o ese valor. **Anotar cuál.**
  - `[inverter] write 353 failed: response timed out`: no respondió (cableado, o el inversor apagado).

## F1. Solo lectura

```
pio run -e esp32_readonly -t upload -t monitor
```

- [ ] Al arrancar dice `(read-only: no writes to the inverter)`.
- [ ] La línea `outputs` dice `(read-only build, not written)` y `inverter writes: ok 0, failed 0`.
- [ ] Las salidas coinciden con las de la parte 2 (E2 y E3) con los mismos atributos.
- [ ] El inversor responde (`inverter: up`) y no cambia de estado: nadie le escribe.
- [ ] En la telemetría del dispositivo aparecen `inv_charge_limit_a` e `inv_discharge_limit_a` con los mismos valores que `764 charge` y `763 discharge` de la línea `outputs` (en solo lectura se publican igual).
- [ ] Si ya están cargados los campos calculados (thingsboard.md, 2.3), `evse_limit_kw` aparece en los atributos de servidor. Con `evse_mode` = `NORMAL`, 40 kW de red y la batería en 81 A a unos 350 V: 40 + 81 × 350 / 1000 × 0,95 = 66,9, limitado a **60 kW**, si la batería está entregando (`inv_p_kw` > 1 kW); si no, 40 + 4 = **44 kW**, menos lo que esté cargando la batería (arranque escalonado, thingsboard.md R3).

## F2. Secuencia de arranque

Con el inversor encendido y conectado:

```
pio run -e esp32 -t upload -t monitor
```

- [ ] En los primeros segundos, `inverter writes` llega a unas 28 escrituras con `failed 0`: la configuración, el bloque de batería, los límites, el setpoint y el encendido al final. Si el BMS todavía no dio un dato válido, son 17 y el bloque de batería sale después.
- [ ] Ninguna línea `rejected`. Si aparece, anotar el registro: si es uno del bloque de batería que el EMS original no escribe (6000, 6001, 6002, 6004, 6007 a 6010), se vuelve a escribir solo 6003, 6005 y 6006.
- [ ] En la línea `inverter:` del resumen, `run 1`: el inversor arrancó con el 650.
- [ ] `inverter writes` sigue subiendo, entre 30 y 60 cada 10 s, y `failed` queda en 0.

## F3. Carga de la batería desde la red

El 353 es un **objetivo** de potencia de red (ya probado): sin consumo en el sitio, el inversor importa los 40 kW y todo va a la batería, hasta el límite de carga (764). Es la forma normal de cargar la batería.

- [ ] La batería empieza a cargar: `battery CARGANDO`, y la corriente del BMS es **positiva**. Esto verifica el **signo de la corriente** (pendiente de la parte 1).
- [ ] La corriente de carga queda cerca de **25 A** (`charge_current_a`). Anotar el valor real.
- [ ] Cambiar `charge_current_a` a 10: la corriente baja a unos 10 A en unos segundos.
- [ ] Cambiar `charge_current_a` a 0: la batería deja de cargar (`battery STANDBY`).
- [ ] Volver `charge_current_a` a 25.

Si la batería está llena (SOC 99 %), el BMS puede no aceptar carga: anotarlo y seguir.

## F4. Descarga (si hay alguna carga en el sitio)

- [ ] Con una carga de unos pocos kW y `grid_import_kw` = 0 (setpoint 0: no tomar nada de la red), la batería entrega lo que consume la carga: `battery DESCARGANDO`, corriente **negativa**, y la potencia de red (`grid` en la línea de mediciones) cerca de 0.
- [ ] Volver `grid_import_kw` a 40.

## F5. Modo seguro

- [ ] Apagar el WiFi más de 30 s: `cloud NO_CLOUD`, y el setpoint pasa a **−36 kW** (`safe_ongrid_kw`). El inversor sigue funcionando.
- [ ] Volver a prender el WiFi: al llegar los atributos, el setpoint vuelve a −40 kW.

## F6. Apagado por protección y rearme

Con los umbrales bajos de la parte 2 (E5 y E6: `cool_off_c` 22, `cool_on_c` 25, `cool_pot_c` 35, `cool_critical_c` 40, en ese orden):

- [ ] Calentar el DHT por encima de 40 °C: `inverter OFF (651)`, y **el inversor se apaga de verdad** (`run 0` en el resumen).
- [ ] Al enfriarse, sigue apagado (latch).
- [ ] Por debajo de 35 °C, `reset_protection {"target":"thermal"}` responde `reset` y **el inversor vuelve a arrancar** (`run 1`).
- [ ] Volver los umbrales a 60, 50, 35 y 30, en ese orden.

## F7. Pérdida del BMS

- [ ] Desconectar el CAN: a los 5 s, `bms invalid 1`. Si la batería estaba cargando (F3), deja de cargar: el firmware escribe 0 en 763, 764 y en las corrientes del bloque de batería. El inversor sigue funcionando con la red.
- [ ] Reconectar: vuelve a cargar solo.

## F8. ESP32 caído

Verifica los timeouts del inversor (331 = 30 s y 339 = 1, apagado):

- [ ] Apretar el botón de reset del ESP32: arranca de nuevo en unos segundos y el inversor **no** se apaga.
- [ ] Desenchufar el ESP32: a los 30 s **el inversor se apaga solo**. Anotar el tiempo real.
- [ ] Enchufarlo de nuevo: repite la secuencia de arranque (F2) y el inversor vuelve a arrancar.

## F9. Inversor caído

- [ ] Desconectar el RS485 del inversor: a las 3 fallas, `inverter: DOWN` y dejan de subir las escrituras.
- [ ] Reconectar: `[inverter] answering again`, y `inverter writes` sube de golpe unas 13: se reescribe toda la configuración, por si el inversor se reinició.

## F10. Carga del bus y configuración

- [ ] `loop: ... max` por debajo de unos 300 ms la mayor parte del tiempo, salvo en las vueltas que intentan conectar a ThingsBoard (hasta unos 4 s).
- [ ] Las lecturas de mediciones (`inverter measurements`) se siguen actualizando cada 15 s, y la alarma de gas (si responde) cada 3 s.
- [ ] Apagar y prender el inversor desde su seccionador, con el ESP32 andando. Al volver, la configuración tiene que seguir aplicada: el inversor arranca y carga como en F3 sin que el ESP32 la reescriba (no hay `answering again` si el corte fue corto). Si no carga, el inversor perdió la configuración: anotarlo, hay que volver al refresco periódico.

## F11. Isla (si se puede cortar la red de forma segura)

- [ ] Cortar la red: **el inversor pasa a isla solo** (655 = 0). A los 5 s, `grid ISLAND`, el setpoint pasa a 0 y la descarga se limita a unos 72 A.
- [ ] Con una carga chica conectada, el inversor la alimenta desde la batería.
- [ ] Volver la red: el inversor vuelve a conectarse solo, y a los 5 s `grid ON_GRID`.
- [ ] **Queda para el campo:** qué pasa con la tensión si el cargador del vehículo no baja la potencia a tiempo al pasar a isla.

## Registro de la parte 3

| Fecha | Paso | Resultado | Notas |
| --- | --- | --- | --- |
| 9 y 15/12 | F1 | Bien | Sin escrituras; se pasó enseguida a `esp32` |
| 9 y 15/12 | F2 | Bien | 33 escrituras en los primeros 10 s, ninguna rechazada, `run 1`. Con el reset de la placa vuelve a arrancar bien |
| 9 y 15/12 | F3 | Bien | Carga con corriente positiva en el BMS: ~23 A reales con 764 = 25. Al bajar `grid_import_kw` a varios valores, la carga se limita a lo que corresponde. `charge_current_a` no se cambió |
| 15/12 | F4 | Bien, con el vehículo | Sigue la consigna de `grid_import_kw` y completa con la batería, o la carga, según lo que pide el cargador. Tarda unos 30 s en estabilizar el reparto red–batería después de cambiar la consigna (esperable) |
| | F5 | No se repitió | Probada en etapa 4 (E4). Los valores finales, en la prueba de campo |
| 15/12 | F6 | En parte | El ventilador prende y apaga con los umbrales. Temperatura crítica sin probar: hacía frío y no se llegó al valor |
| | F7 | Sin probar | Probada en etapa 4 sin escrituras. Queda para el campo |
| 15/12 | F8 | En parte | El reset vuelve a arrancar limpio y el inversor no se apaga. Una vez, al conmutar el relé de los ventiladores, la placa se reinició (brownout o interferencia del relé) y se recuperó sola. Con el ESP32 desenchufado, a los 30 s el inversor deja de usar la batería y el consumo sigue llegando entero desde la red, por el bypass interno del inversor (STS): es lo esperado, el cargador sigue andando con el límite seguro |
| | F9 | Sin probar | Queda para el campo |
| | F10 | Sin probar | Apagar el inversor desde su seccionador no es fácil en el sitio |
| | F11 | En parte | En isla, 353 en 0 y descarga limitada a 72,9 A. El corte de red con el sistema andando queda para el campo: el seccionador está lejos |

## Pendientes para la prueba de campo

Con el firmware final y el cargador definitivo funcionando:

- **F5, modo seguro**, con los valores finales de `safe_ongrid_kw` y `safe_offgrid_kw` (revisar el valor guardado en la placa, que en el banco había quedado en 30).
- **F6, temperatura crítica:** apagado real, latch y rearme por RPC.
- **F7, pérdida del BMS** con la batería cargando: la carga tiene que cortarse.
- **F8, ESP32 desenchufado:** con "power off" (339 = 1) el inversor deja la batería, y la red sigue llegando al cargador por su bypass interno (STS; registros 655 y 767 de la tabla V2.0). Es el diseño buscado: el cargador sigue andando si falla la placa, a menor potencia. Verificar que en ese caso el límite le llegue al cargador: ThingsBoard ve el dispositivo inactivo, R1 pasa a SAFE, R3 calcula `safe_ongrid_kw` (36 kW) y R4 se lo manda a EveMove.
- **F9, inversor caído:** desconectar el RS485 con todo andando.
- **F10:** apagar y prender el inversor con el ESP32 andando, para ver que la configuración persiste.
- **F11, isla:** cortar la red con el sistema andando y volverla; tiempos de conmutación, y qué pasa con la tensión si el cargador no baja la potencia a tiempo.
- **Relé de los ventiladores:** alejarlo de la placa, o separar su alimentación, si vuelven los reinicios al conmutar.
- **Temperatura con el inversor sin control:** con un auto cargando a la mayor potencia posible, desconectar el cable Modbus del módulo del inversor (el ESP32 sigue andando). Ver que `inv_comm_ok` pase a `false` y que `evse_limit_kw` baje al valor seguro, `safe_ongrid_kw` (R3), y seguir la temperatura del gabinete por la telemetría durante 30 a 60 min, comparada con la operación normal. Para el peor caso (placa caída: solo los ventiladores del inversor), con los ventiladores del gabinete apagados, subiendo `cool_on_c`; volver los umbrales al terminar. Si no sube de forma relevante, el relé normal cerrado de los ventiladores (hardware_connection.md, 4.6) no hace falta.
- **Detector de gas** respondiendo, y los puntos de gas de la parte 2.
- **Pasos a isla con la red presente:** el 25/12 (22:47) y otra vez en 24 h, el inversor pasó a isla durante ~30 s con tensión y frecuencia de red normales en las muestras: la corriente de red cayó a ~1 A y la batería tomó el cargador sin corte. Probablemente un hueco de tensión de milisegundos más el tiempo de reconexión (reg. 786). Con este firmware, el evento `inverter 50=...` dice qué protección actuó, y los atributos `inv_grid_reconnect_s`, `inv_island_detection`, `inv_fvrt` e `inv_reconnect_*` muestran la configuración. Si la causa es un hueco corto y `inv_fvrt` está apagado, consultar con el proveedor si conviene habilitarlo.
- **Inversor apagado sin protección activa:** el 23/12, con el cargador tomando 40 kW de la red y la batería al 100 % sin aportar, el inversor quedó apagado (`inv_running` = false, `inv_fault` = 1, el display sin alarmas) aunque el firmware escribe 650 = 1 en cada ciclo (`inv_shutdown` = false). Sospecha: el modo de bajo consumo del registro 757 (*Grid-connected low power sleep enable*), que duerme al inversor cuando la potencia pedida es 0. Confirmar con Sebastián o el proveedor si está habilitado y cómo se despierta; si es eso, escribir 757 = 0 en la configuración que manda el firmware. Cuando `inv_fault` pasa a 1, el firmware lee los registros 50–55 y los publica como evento (`inverter 50=...`). Con el cargador a 60 kW no debería pasar mientras haya auto por encima de `grid_import_kw`, pero con el cargador en reposo y la potencia pedida en 0 sí: verificar que el inversor despierte cuando llega un auto. El 1/1 despertó, pero tardó: con la batería al 100 % y el inversor en reposo, llegó un auto a las 12:51:25 y la batería recién entró a las 12:53:10 (unos 90 s; la corriente del BMS aparece 15 s antes). Con el arranque escalonado la red quedó en unos 39 kW durante la espera, y el límite subió al completo en la muestra siguiente, pero el auto pasó más de 2 minutos a 39 kW. Si 757 = 0 lo mantiene despierto, esa espera debería desaparecer.
- **El inversor no carga después de una isla:** el 29/12 hubo un corte de red real de 14 min (15:20 a 15:34). En isla el inversor sostuvo los consumos sin problemas, y volvió a la red a los 26 s de volver la tensión. Desde ahí, con la batería al 99 %, el BMS permitiendo 50 A y el límite de carga en 15 A, no cargaba (`inv_dc_p_kw` = 0): la falla del inversor se encendía cada 15 s y duraba 3 s cada vez, sin pasar a *stopped*. El ritmo es del inversor: con `telemetry_period_ms` en 30000 siguió cada 15 s. Falló igual con 5 A y 3 A; con el límite en 0 quedó andando, sin falla. El corte de carga del BMS estaba en 373 V, con la batería en 363 V. El reinicio de la placa (RPC `reboot`) no lo resolvió; apagar y prender el inversor sí, y volvió a cargar normal. Con este firmware, si se repite, el evento `inverter 50=...` dice qué bit es. Fuera del registro 52 el evento no trae nombres; los candidatos son 51 bit 6 (`0040`, sobretensión de entrada DC), 51 bit 1 (`0002`, sobretensión del bus), 50 bit 6 (`0040`, falla de arranque suave), 51 bit 15 (`8000`, contactor DC), 53 bit 7 (`0080`, BMS con falla) y 53 bit 3 (`0008`, error de modo). Si es 53 bit 7 o bit 3, probar primero dejar de escribir la parte del bloque de batería que el EMS original no escribe (todo salvo 6003, 6005 y 6006). Si es del propio inversor, evaluar que el firmware lo apague y lo prenda (651/650) al detectar ese patrón: en red, con límite de carga mayor que 0 y la falla cada 15 s.
- **API de EveMove:** el 15/12 dio la alarma *EveMove API Write Fail*. Con el cargador nuevo (OCPP y perfiles de carga andando) y la API de EveMove levantada de nuevo, actualizar `evemove_api_url`, `evemove_charge_box_id` y `evemove_charge_box_token` (atributos de servidor del dispositivo) si cambiaron o vencieron, y verificar que R4 escriba `maxPowerKw` sin errores y que el cargador lo respete, también en el caso de la F8 (35 kW con la placa caída).
- **EveMove lee el proxy con un ID viejo:** el 24/12 el cargador acepta los POST de `maxPowerKw`, pero a los 4 min vuelve a 37 kW. EveMove consulta el proxy periódicamente, y como todavía tiene un ID de proxy viejo la consulta falla y vuelve a su valor por defecto. Pendiente de su lado. Su valor por defecto, 37 kW, es el valor seguro: la red banca 40 kW, y con el cargador limitado a 40 kW consume 41–42 kW, porque el límite es la potencia que se le ofrece al auto. Llevar el atributo compartido `safe_ongrid_kw` a 37 en ThingsBoard (el default del firmware ya es 37).
- **La protección de entrada se dispara con cargas que debería bancar.** El 26/12, con 40 kW sostenidos durante 1 h 10 min, se apagó todo. El 1/1 a las 13:44, con la red en 37 kW durante 17 min (55,3 / 55,3 / 54,7 A, fases parejas; 61 A durante 45 s al llegar el auto, 18 min antes), se apagó el sitio entero: la placa dejó de comunicar a las 13:44:11 y EveMove vio el cargador desconectado. La última muestra fue normal, con la carga estable. 55 A es el 69 % de 80 A: una térmica sana de ese valor no salta ahí, así que el problema está en la instalación, no en el control. A confirmar en el sitio: qué saltó (térmica o diferencial), el valor real de la protección, si hay otras cargas en ella que no medimos, y el estado de los bornes. Cuando salta con un auto cargando por encima de lo que da la batería, el inversor pasa a isla, se apaga por sobrecarga y el sitio queda sin luz, placa y router incluidos. Hasta que se revise, se puede bajar `grid_import_kw` y `safe_ongrid_kw` (por ejemplo a 30) para cargarla menos.
- **Detección de inactividad de ThingsBoard.** El 1/1 la alarma de inactividad, y con ella el paso a SAFE de R1, llegó hacia las 14:50: 66 min después de la última actividad (13:44:11), con `inactivityTimeout` de 60 s. Mientras tanto el dispositivo figuraba activo, y `evse_mode` se pasó a SAFE a mano. En la prueba con la placa desenchufada había andado en el tiempo esperado, así que fue una demora de la plataforma. Ese día no cambió nada, porque con el sitio apagado el límite no le llega al cargador; pero si se repite con la placa caída y el cargador conectado, queda aplicado el último límite. Si vuelve a pasar, evaluar un vigilante propio en la cadena: un *Generator* cada 60 s que mire la hora de la última telemetría y pase `evse_mode` a SAFE si tiene más de 90 s, y de vuelta a NORMAL cuando llega telemetría nueva.
- **Arranque escalonado en campo.** El 31/12 hubo tres llegadas de auto con la batería cargando, y el 1/1 dos con la batería al 100 % y el inversor en reposo. La regla funcionó: la red no pasó de unos 41–42 kW en los arranques (con el mismo auto y la batería cargando habría llegado a unos 50 sin restar la carga, y a unos 60 sin escalonado). Se midió que el lazo del inversor que regula la red es lento (30–45 s en empezar a corregir un error de unos 4 kW, unos 90 s si estaba en reposo) y casi no corrige errores de menos de 1 kW, y que lo que toma el cargador respecto de su límite varía con el auto (de 1 kW menos a 3 kW más). Un auto que tomaba de menos dejó la red en 37,5 kW y tardó 8 min en llegar al límite completo. Por eso el margen pasó a 4 kW, con `grid_import_kw` en 36 (thingsboard.md, R3). El protocolo Modbus no tiene un parámetro de tiempo de respuesta ni de banda muerta para ese lazo; solo las rampas 876 y 877, que dependen de la norma de red (800). Pendiente: poner `grid_import_kw` y `safe_ongrid_kw` en 36 en ThingsBoard (no llegó a aplicarse por el corte del 1/1); verificar en las próximas cargas que la red no pase de unos 43 kW en los arranques y que ningún auto se trabe; leer 800, 876 y 877 en el próximo firmware; preguntarle al proveedor si el lazo tiene filtro, banda muerta o ganancia configurables.
