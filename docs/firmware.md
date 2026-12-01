# Firmware del ESP32

Cómo se organiza el firmware y en qué orden se programa. Implementa lo definido en [arquitectura.md](arquitectura.md), [estados.md](estados.md) y [telemetria.md](telemetria.md).

Estado: **propuesta**. Reemplaza la estructura actual (un `loop()` único con lecturas bloqueantes).

## 1. Principios

1. **El control nunca espera.** El cálculo de protecciones y salidas corre cada 1 s pase lo que pase con la red, el inversor o el BMS. Ninguna operación que pueda demorar (Modbus, MQTT, WiFi) corre en la misma tarea que el control.
2. **Un dueño por recurso.** Cada periférico (CAN, RS485 del inversor, RS485 del gas, WiFi/MQTT, relés) lo maneja una sola tarea. Nadie más lo toca.
3. **La lógica es código puro.** Parsers, máquinas de estados, protecciones y resolvedor son funciones sin acceso a hardware: reciben datos y devuelven resultados. Se prueban en la PC, sin el equipo.
4. **Todo dato lleva su hora.** Cada lectura se guarda con el instante en que llegó; la validez se decide comparando contra los timeouts (arquitectura.md, principio 2).
5. **Una sola tabla de parámetros.** Los atributos compartidos (nombre, default, rango, persistencia) se definen una vez y de ahí salen la validación, el guardado en flash y el pedido a ThingsBoard.

## 2. Tareas

El ESP32 con Arduino corre sobre FreeRTOS; se usan tareas en lugar de un único `loop()`. Las operaciones bloqueantes quedan encerradas en su tarea y no frenan a las demás.

| Tarea | Período | Prioridad | Núcleo | Dueña de | Puede bloquear |
| --- | --- | --- | --- | --- | --- |
| `control` | 1 s | Alta | 1 | Máquinas A–E, protecciones, resolvedor, relés | No |
| `inverter` | 1 s (+ mediciones cada `telemetry_period_ms`) | Media | 1 | RS485 del inversor (`Serial2`) | Sí, acotado por el timeout de Modbus |
| `bms` | Por interrupción | Media | 1 | CAN (MCP2515) | No |
| `sensors` | 3 s | Baja | 1 | DHT y RS485 de la alarma de gas (`Serial1`) | Sí, acotado |
| `net` | Continuo | Baja | 0 | WiFi, MQTT, NVS de parámetros | Sí |

`net` va en el núcleo 0, junto con la pila WiFi del ESP32; las tareas de campo y el control, en el núcleo 1.

**Flujo de un ciclo:**

```mermaid
flowchart LR
    BMS[bms] -- datos BMS --> ST[(Estado compartido)]
    INV[inverter] -- estado y mediciones --> ST
    SEN[sensors] -- DHT y gas --> ST
    NET[net] -- parámetros y conectividad --> ST
    ST -- copia --> CTL[control]
    CTL -- salidas --> ST
    ST -- salidas --> INV
    CTL --> REL[Relés]
    ST -- copia --> NET
    NET -- MQTT --> TB[ThingsBoard]
```

**Salidas con vencimiento.** `control` deja en el estado compartido las salidas calculadas con su hora. `inverter` solo las escribe si son recientes (menos de 3 s). Si `control` se traba, `inverter` deja de escribir y el inversor dispara su propio timeout de EMS (estados.md, 4.3). Lo mismo si se traba `inverter`: el resultado es el mismo que un corte del RS485.

## 3. Estado compartido

Un único módulo (`state`) guarda todo lo que las tareas comparten, protegido por un mutex. Las tareas no leen campos sueltos: piden una **copia completa** (`state_snapshot()`), trabajan sobre ella y publican sus resultados con una función por sección (`state_set_bms()`, `state_set_outputs()`, …). El mutex se toma solo para copiar, nunca durante una operación de E/S.

| Sección | Escribe | Contenido |
| --- | --- | --- |
| `bms` | `bms` | Último dato de cada frame CAN, con hora de recepción |
| `inverter` | `inverter` | Registros 32 y 52, mediciones AC/DC/red, fallas de comunicación, con hora |
| `env` | `sensors` | DHT y alarma de gas, con hora y contador de fallas |
| `cloud` | `net` | Conectado o no, hora de la última conexión, atributos recibidos |
| `params` | `net` | Parámetros vigentes (ya validados) |
| `machines` | `control` | Estado de las máquinas A–E y de cada protección |
| `outputs` | `control` | Salidas del resolvedor, con hora |

## 4. Estructura de directorios

```
src/
  main.cpp              Inicialización y arranque de tareas, nada más
  app/
    state.*             Estado compartido (sección 3)
    params.*            Tabla de parámetros, validación, flash (sección 5)
  logic/                Código puro, probado en la PC
    bms_parser.*        Frames CAN → datos del BMS
    inverter_parser.*   Registros → datos del inversor
    gas_parser.*        Registros → alarma de gas
    machines.*          Máquinas A–E (estados.md)
    protections.*       Protecciones (arquitectura.md, 4.2)
    resolver.*          Salidas a partir de máquinas y protecciones
    telemetry_map.*     Estado → keys de telemetría y atributos (telemetria.md)
  drivers/              Solo hardware, sin decisiones
    can_mcp2515.*
    modbus_rtu.*        Envoltura de Modbus con timeout corto
    inverter_io.*       Lecturas y escrituras de registros del inversor
    gas_io.*
    dht_io.*
    relays.*
  net/
    mqtt_client.*       Conexión, reconexión con espera creciente
    attributes.*        Atributos compartidos entrantes, atributos de cliente salientes
    rpc.*               reset_protection
  tasks/                Una por tarea de la sección 2; solo coordinan
include/
  pins.h                Pines (sección 8)
  credentials.example.h Plantilla; credentials.h queda fuera del repositorio
test/
  native/               Pruebas en la PC (Unity)
  hil/                  Pruebas con hardware
lib/
  ModbusMaster/         Copia local con timeout configurable (sección 6)
```

La regla de dependencias: `logic/` no incluye nada de `drivers/`, `net/` ni Arduino; `drivers/` no toma decisiones; `tasks/` solo une piezas.

## 5. Parámetros

Una tabla en `app/params.cpp` define cada atributo compartido de telemetria.md, sección 5:

| Campo | Ejemplo |
| --- | --- |
| Key | `safe_limit_power` |
| Tipo | float |
| Default | 35 |
| Mínimo / máximo | 0 / 60 |
| Se guarda en flash | sí |

Además, una lista de reglas de coherencia (por ejemplo `cool_off_c < cool_on_c`, `soc_min_pct < soc_min_offgrid_pct`, `bms_timeout_ms < inv_cfg_bms_timeout_s`).

**Al arrancar:** se cargan los valores de flash (NVS, con la librería `Preferences`); si una key no está o está fuera de rango, se usa el default.

**Al recibir un atributo:** se valida tipo, rango y coherencia. Si pasa, se aplica y se guarda en flash solo si cambió. Si no pasa, se descarta y se publica `sys_config_rejected`. Del mismo listado sale la lista de keys que se piden a ThingsBoard al conectar.

## 6. Drivers

**CAN (BMS).**
- Tras la interrupción del MCP2515 se leen frames hasta vaciar los dos buffers de recepción (corrige la pérdida de frames actual).
- Se aplica la máscara de dirección a los IDs (`0x4210 + dirección`).
- Se corrigen los errores de parseo conocidos (`balance_charge_request`, `discharge_forbidden`).
- El pedido `0x4200` se reenvía periódicamente si el BMS lo necesita (*a verificar*).

**Modbus del inversor.**
- ModbusMaster tiene el timeout fijo en 2 s. Se usa una copia local de la librería con el timeout configurable, en unos 300 ms. A 115200 baudios la respuesta normal es de decenas de milisegundos.
- Si el inversor no responde, la tarea deja de leer mediciones y solo intenta el registro 32 cada ciclo, para no acumular esperas.

**Modbus de la alarma de gas.** Mismo criterio, en su propio puerto. Tres fallas seguidas marcan el sensor como caído y se sigue (arquitectura.md, 4.2).

**DHT.** Lectura cada 3 s. Una lectura NaN cuenta como falla.

**Relés.** Solo `control` los maneja. El relé de placas calefactoras no se configura (sección 8).

## 7. Red

- **Conexión:** WiFi y MQTT con reconexión con espera creciente (5 s, 10 s, … hasta 60 s). Solo la tarea `net` espera; el resto sigue funcionando.
- **Al conectar:** suscripción a atributos compartidos y RPC, pedido de todos los atributos, publicación de todos los atributos de cliente.
- **Telemetría:** cada `telemetry_period_ms`, tres mensajes (BMS, inversor y red, gabinete), armados por `telemetry_map` con las keys de telemetria.md. Los opcionales se habilitan con una opción de compilación.
- **Atributos de cliente:** `net` compara contra lo último publicado y solo envía los que cambiaron.
- **RPC:** `reset_protection` se pasa a `control`, que decide si rearma, y la respuesta vuelve por MQTT.

## 8. Pines

| Función | Pin | Observación |
| --- | --- | --- |
| RS485 inversor TX / RX / DE-RE | 17 / 16 / 4 | |
| RS485 gas TX / RX / DE-RE | 27 / 26 / 25 | |
| CAN CS / INT | 15 / 22 | GPIO 15 es pin de *strapping*; *verificar* que el módulo no afecte el arranque |
| DHT | 33 | |
| Relé ventiladores | 14 | GPIO 14 emite pulsos en el arranque: el ventilador puede dar un pulso. Aceptable |
| Relé placas | 12 | Pin de *strapping*: si queda en alto al arrancar, el ESP32 no bootea. Sin heating por ahora: **desconectar el relé** o moverlo a otro pin si se reincorpora |
| LED | 2 | Comparte pin con la pantalla TFT |
| Pantalla TFT | 23, 18, 5, 2, 4 | Choca con el LED (2) y con el DE-RE del inversor (4). **Se quita del firmware** salvo que se decida usarla |

## 9. Arranque y watchdog

1. Cargar parámetros de flash.
2. Inicializar drivers.
3. Arrancar las tareas. La máquina A empieza en ARRANQUE (modo seguro), así que el ESP32 nunca opera con valores sin validar.
4. Cuando el inversor responde por primera vez, `inverter` escribe la configuración (`inv_cfg_*`, incluidos los timeouts de EMS y BMS).
5. Cuando llegan los atributos de ThingsBoard, la máquina A pasa a CONECTADO.

**Watchdog de tareas** (`esp_task_wdt`) en `control`, `inverter`, `bms` y `sensors`, con 10 s. Si alguna no reporta, el ESP32 se reinicia. Un reinicio tarda bastante menos que el timeout de EMS del inversor (30 s), así que no lo apaga.

**Modo de prueba (`DRY_RUN`).** Opción de compilación en la que el resolvedor calcula todo y lo publica (por serie y como atributo de cliente), pero `inverter` no escribe nada. Permite verificar en el equipo real que el firmware decidiría lo correcto antes de dejarlo actuar.

## 10. Pruebas

| Nivel | Qué cubre | Cómo |
| --- | --- | --- |
| Unitarias (`test/native`) | Parsers, parámetros, máquinas, protecciones, resolvedor, mapa de telemetría | Entorno `native` de PlatformIO con Unity, en la PC. Escenarios tabulados: sin nube, isla, BMS inválido, temperatura crítica, gas, SOC bajo en isla, DHT caído, y sus combinaciones |
| Con hardware (`test/hil`) | Cada driver contra el equipo real | Un entorno por periférico: CAN, inversor, gas, DHT, relés, MQTT. Reemplazan a los 17 tests actuales |
| Integración | Firmware completo en `DRY_RUN` y luego actuando | En el banco, con la lista de verificaciones de la sección 12 |

Entornos de PlatformIO resultantes: `esp32` (firmware), `native` (pruebas en la PC) y los `hil_*`. Integración continua en GitHub Actions: compilar `esp32` y correr `native` en cada PR.

## 11. Qué se reutiliza

| Código actual | Destino |
| --- | --- |
| `bms_parser`, `inverter_parser`, `gas_parser` | `logic/`, con las correcciones de la sección 6 y pruebas unitarias |
| Mapa de registros (`inverter.h`, `inverter_scales.h`) | `drivers/inverter_io` |
| `bms_can.cpp` | Base de `drivers/can_mcp2515`, con el drenado de buffers |
| `gas_alarm.cpp`, `dht_sensor.cpp` | Base de `drivers/gas_io` y `drivers/dht_io` |
| `cooling_control.cpp` | Referencia para la máquina D; se reescribe como código puro |
| `thermal_control.cpp`, `telemetria.cpp`, `main.cpp` | Se reemplazan |
| `test/test_leer_registros` | Se conserva como herramienta de diagnóstico |

## 12. Plan de trabajo

Cada etapa es un PR que se puede probar por sí mismo.

| Etapa | Contenido | Listo cuando |
| --- | --- | --- |
| **0. Orden** | Sacar `credentials.h` del repositorio (y rotar las credenciales), plantilla `credentials.example.h`, compilación en GitHub Actions | El repositorio no tiene secretos y cada PR compila |
| **1. Esqueleto** | Directorios, `state`, `params` con flash y validación, entorno `native`, parsers movidos y corregidos con pruebas | Las pruebas de parsers y parámetros pasan en la PC |
| **2. Lectura** | Drivers y tareas `bms`, `inverter` (solo lectura), `sensors`; Modbus con timeout corto; watchdog | En el banco, el estado compartido se llena con datos frescos y válidos, y desconectar un periférico no traba nada |
| **3. Red** | Tarea `net`, telemetría con las keys nuevas, atributos de cliente por cambio, atributos compartidos validados, RPC | En ThingsBoard llegan las keys del contrato, dentro del presupuesto, y un valor fuera de rango se rechaza |
| **4. Control en seco** | Máquinas A–E, protecciones y resolvedor con pruebas unitarias; tarea `control` en `DRY_RUN` | Las pruebas de escenarios pasan, y en el banco las salidas calculadas coinciden con lo esperado |
| **5. Control activo** | Escritura de salidas y de la configuración del inversor; relés | Las verificaciones de equipo (lista abajo) están hechas |
| **6. ThingsBoard** | Reglas R1–R7 y dashboards de thingsboard.md | En paralelo con las etapas 3 a 5 |

**Verificaciones de equipo (etapa 5)**, tomadas de los puntos *a verificar* de los demás documentos:

- [ ] El inversor respeta el límite de carga del registro 764.
- [ ] El inversor acepta los valores escritos en 6005 y 6006.
- [ ] Sentido del bit 13 del registro 52 (cortando la red).
- [ ] El inversor vuelve a encender con 650 tras un apagado por timeout de EMS.
- [ ] Comportamiento del cargador e inversor al pasar a isla y ante una demanda mayor que la que permite la batería.
- [ ] El BMS necesita o no el pedido `0x4200` periódico, y con qué dirección responde.
- [ ] Convención de signo de `bms_current_a`.
- [ ] El pin de CS del CAN (GPIO 15) no afecta el arranque.
- [ ] Gas: riesgo de chispa de ventiladores y relés.

## 13. Decisiones a confirmar

- Tareas de FreeRTOS en lugar de un `loop()` cooperativo. La alternativa es mantener un único lazo y reemplazar ModbusMaster por una librería no bloqueante; es más simple en concurrencia pero exige reescribir más drivers.
- Copia local de ModbusMaster con timeout configurable, en lugar de cambiar de librería.
- Quitar la pantalla TFT del firmware.
