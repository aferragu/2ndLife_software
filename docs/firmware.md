# Firmware del ESP32

Cómo se organiza el firmware y en qué orden se programa. Implementa lo definido en [arquitectura.md](arquitectura.md), [estados.md](estados.md) y [telemetria.md](telemetria.md).

Estado: **propuesta**. Mantiene el modelo de un único `loop()` de Arduino y las librerías actuales; cambia cómo se reparte el trabajo dentro del lazo.

## 1. Principios

1. **Ninguna vuelta del lazo espera más de lo necesario.** El problema del código actual no es el `loop()` único sino que en una misma vuelta se encadenan varias esperas (lecturas Modbus a un equipo que no responde, espera de frames CAN). Se acota lo que puede demorar cada vuelta.
2. **Un dueño por recurso.** Cada periférico (CAN, RS485 del inversor, RS485 del gas, MQTT, relés, pantalla) se maneja desde un solo módulo.
3. **La lógica es código puro.** Parsers, máquinas de estados, protecciones y resolvedor son funciones sin acceso a hardware: reciben datos y devuelven resultados. Se prueban en la PC, sin el equipo.
4. **Todo dato lleva su hora.** Cada lectura se guarda con el instante en que llegó; la validez se decide comparando contra los timeouts (arquitectura.md, principio 2).
5. **Una sola tabla de parámetros.** Los atributos compartidos (nombre, default, rango, persistencia) se definen una vez y de ahí salen la validación, el guardado en flash y el pedido a ThingsBoard.
6. **Solo herramientas conocidas.** Arduino, un único `loop()`, y las librerías que ya se usan (ModbusMaster, autowp-mcp2515, PubSubClient, ArduinoJson, Adafruit ST7735), sin modificarlas.

## 2. El lazo principal

Cada vuelta del `loop()` hace, en este orden:

| Paso | Qué hace | Puede demorar |
| --- | --- | --- |
| 1. CAN | Lee los frames que haya en el MCP2515 hasta vaciarlo y actualiza el estado del BMS | No |
| 2. Control | Si pasó 1 s desde la última vez: máquinas A–E, protecciones y resolvedor; actualiza relés | No |
| 3. Modbus | **Una sola** transacción con el inversor o con la alarma de gas, la siguiente de la agenda (sección 3) | Sí: hasta el timeout de ModbusMaster (2 s) si el equipo no responde |
| 4. DHT | Si pasaron 3 s: lectura | Poco (decenas de ms) |
| 5. Red | `mqtt.loop()`; si toca, publicar telemetría o atributos cambiados; si no hay conexión y toca, un intento de reconexión | Acotado: ver abajo |
| 6. Pantalla | Cada 1 s arma la página; en cada vuelta dibuja como mucho una línea que cambió | Poco (unos ms por línea) |

**Una sola espera por vuelta.** En una vuelta en la que se intenta reconectar MQTT no se hace la transacción Modbus (paso 3), y viceversa. Así las dos esperas posibles nunca se suman.

**Peor caso de una vuelta: 3 s.** Es el requisito que se fija:

- Transacción Modbus sin respuesta: 2 s (timeout de ModbusMaster).
- Intento de reconexión MQTT: hasta 4 s (2 s para abrir la conexión TCP y 2 s de `setSocketTimeout`). El nombre del servidor se resuelve antes, sin esperar (sección 8). *A medir en el banco.*

En operación normal una vuelta dura decenas de milisegundos y el control corre cada 1 s. En el peor caso corre cada 3 s, con margen frente a `bms_timeout_ms` (5 s) y a los demás tiempos de las protecciones.

**Costo aceptado: frames CAN perdidos.** El MCP2515 guarda solo dos frames. Durante una vuelta larga, los que llegan de más se pierden. Como el BMS transmite continuamente, en las vueltas siguientes se recuperan todos los tipos de frame. Por eso el peor caso de una vuelta tiene que quedar bien por debajo de `bms_timeout_ms`: si no, el dato del BMS se daría por inválido sin estarlo.

```mermaid
flowchart LR
    CAN[1. CAN] --> CTL[2. Control]
    CTL --> MB[3. Una transacción Modbus]
    MB --> DHT[4. DHT]
    DHT --> NET[5. Red]
    NET --> TFT[6. Pantalla]
    TFT --> CAN
```

## 3. Agenda de Modbus

Las transacciones con el inversor y con la alarma de gas no se hacen todas juntas: van a una agenda y se ejecuta una por vuelta. Así, un equipo que no responde demora una vuelta, no todas las lecturas pendientes.

**Inversor**, en este orden de prioridad (`app/readings`, `run_modbus_pass`):

1. Escrituras **que cambiaron**, en el orden de la tabla.
2. Lectura de los registros 32 y 52, y la alarma de gas.
3. Refresco de las escrituras que no cambiaron, cada una con su período.
4. Cada `telemetry_period_ms`: lecturas de mediciones (bloques AC, DC, red) y, una vez, la versión.

Lecturas a pedido, entre el paso 2 y las mediciones: los registros 50–55 (bits de falla y de estado de la red) cuando el sistema pasa a isla o se activa la marca de falla del registro 32, publicados como evento (telemetria.md, sección 3.6). Y una vez después de arrancar, con la versión, la configuración de conexión a la red: 786, 790–791 y 890–893 (atributos `inv_grid_*`, `inv_island_detection`, `inv_fvrt`, `inv_reconnect_*`). Un registro que el inversor rechace se abandona después de 3 intentos, como la versión.

Las escrituras están en una tabla (`app/inverter_writes`, `logic/write_table`), en dos grupos:

| Grupo | Registros | Cuándo se escriben |
| --- | --- | --- |
| Configuración | 341, 652, 795, 656, 873; 329 = 1, 334 = 1, 351 = 2; 758, 655 = 0, 324, 331, 339 | Al arrancar, cuando cambia un valor, y toda de nuevo cuando el inversor vuelve a responder después de estar caído (pudo haberse reiniciado). No se refresca: el inversor la guarda |
| Control (resolvedor) | Bloque de batería (6000 a 6010), 763, 764, 353, encendido (650 o 651) | Al cambiar, y al menos cada 5 s: los timeouts propios del inversor (BMS 10 s, EMS 30 s) necesitan escrituras periódicas aunque los valores no cambien |

El EMS original reescribe la configuración en cada ciclo y 329, 334 y 351 cada 10 s; acá se escribe una vez, que es más prolijo (diferencia anotada en ems_original.md, sección 8). De la configuración, el EMS original no escribe 758, 655 ni los timeouts; se agregan acá.

El orden de la tabla es también la secuencia de arranque, como en el EMS original: configuración, modo, bloque de batería, límites, setpoint y **el encendido al final**, para que el inversor no arranque sin conocer sus límites. El bloque de batería se escribe desde el primer dato válido del BMS.

`655 = 0` deja activo el pase automático a isla del inversor: cuando no ve red, pasa a isla solo. v1 lo desactivaba (655 = 1) y mandaba el pase con 653 y 654 después de que ThingsBoard confirmara que había bajado la potencia del cargador; se descartó, porque el inversor no puede seguir conectado a una red que no está. Como el inversor guarda el valor, el firmware lo escribe siempre.

**Escrituras que fallan.** Un registro cuya escritura falla espera antes del próximo intento (1 s por cada falla seguida, hasta 10 s), sin frenar a los que vienen después en la tabla: un registro que el inversor rechace no puede dejar sin escribir el encendido ni los límites. Una excepción Modbus (el inversor responde que rechaza el registro o el valor) no cuenta para dar al inversor por caído, porque respondió; se registra en el log.

El inversor solo acepta escrituras de a un registro (función 0x06), así que no se pueden agrupar. En régimen son entre 3 y 6 escrituras por segundo (los datos de la batería que cambian, como la tensión y la corriente, y el refresco del grupo de control) y 2 lecturas; a unos 60 ms por transacción, entran en el ciclo de 1 s (*a medir en el banco*). El refresco cada 5 s mantiene el bloque de batería dentro del timeout de BMS del inversor (10 s).

**Alarma de gas** (cada 3 s): una lectura.

**Equipo que no responde.** Después de 3 fallas seguidas, el equipo pasa a "caído" y se le agenda menos, para no repetir esperas de 2 s:

- **Alarma de gas caída:** un intento cada 30 s.
- **Inversor caído:** un intento cada 10 s, la lectura del registro 32, y se suspenden las escrituras y las mediciones. En cuanto responde, las escrituras se retoman de inmediato y se reescribe toda la configuración. Cada intento sin respuesta bloquea el lazo 2 s: intentando en cada ciclo de 1 s, el lazo pasaría casi todo el tiempo esperando, sin atender el CAN (el BMS figuraría inválido sin estarlo) ni el MQTT. La contra: si la falla del bus es corta, puede vencer el timeout de BMS del inversor (10 s) antes de que se retomen las escrituras; el inversor se recupera cuando vuelven.

Esto evita los bloqueos repetidos sin cambiar el timeout de la librería.

**Salidas con vencimiento.** Las escrituras del resolvedor solo se envían si se calcularon hace menos de 3 s. Si el control dejara de correr, el inversor no recibe escrituras y dispara su propio timeout de EMS (estados.md, 4.3).

## 4. Estado del sistema

Una estructura global (`SystemState`) reúne todo lo que los módulos comparten. Como hay un solo lazo, no hace falta protegerla contra accesos simultáneos. Cada módulo escribe solo su sección:

| Sección | La escribe | Contenido |
| --- | --- | --- |
| `bms` | CAN | Último dato de cada frame, con hora de recepción |
| `inverter` | Modbus | Registros 32 y 52, mediciones, contador de fallas, con hora |
| `env` | DHT y Modbus | DHT y alarma de gas, con hora y contador de fallas |
| `cloud` | Red | Conectado o no, hora de la última conexión |
| `params` | Red | Parámetros vigentes, ya validados |
| `machines` | Control | Estado de las máquinas A–E y de cada protección |
| `outputs` | Control | Salidas del resolvedor, con hora |

## 5. Estructura de directorios

```
src/
  main.cpp              setup() y loop() de la sección 2, nada más
  app/
    state.*             SystemState (sección 4)
    params.*            Tabla de parámetros, validación, flash (sección 6)
    modbus_agenda.*     Agenda de Modbus (sección 3)
    readings.*          Ejecuta cada lectura y la vuelca al estado
    client_attributes.* Estado → atributos de cliente
    shared_attributes.* Validación de los atributos compartidos recibidos
    control.*           Ciclo de control: estado → entradas, máquinas, resolvedor; RPC de rearme
    events.*            Eventos para ThingsBoard: cola y detección de cambios (puro)
    event_log.*         Imprime y encola los eventos; causa del último reset
    display_pages.*     Estado → páginas de la pantalla (texto y color de cada línea)
  logic/                Código puro, probado en la PC
    bms_parser.*        Frames CAN → datos del BMS
    inverter_parser.*   Registros → datos del inversor
    gas_parser.*        Registros → alarma de gas
    device_health.*     Fallas seguidas y equipo caído (sección 3)
    control_types.*     Entradas y configuración del control
    machines.*          Máquinas A, B, D y E (estados.md)
    protections.*       Máquina C: protecciones (arquitectura.md, 4.2)
    resolver.*          Salidas a partir de máquinas y protecciones
    telemetry_map.*     Estado → keys de telemetría (telemetria.md)
    attribute_table.*   Atributos de cliente: valor actual y último publicado
    dns_lookup.*        Estado de una resolución DNS en curso (net/dns_async)
  drivers/              Solo hardware, sin decisiones
    can_mcp2515.*
    modbus_io.*         Lecturas y escrituras con ModbusMaster, un bus por equipo
    dht_io.*
    relays.*
    display.*           Pantalla TFT: dibuja las líneas que cambiaron
  net/
    mqtt_client.*       WiFi, MQTT, publicación, mensajes entrantes y RPC
    dns_async.*         Resolución del nombre del servidor sin trabar el lazo
include/
  pins.h                Pines (sección 9)
  credentials.example.h Plantilla; credentials.h queda fuera del repositorio
test/
  native/               Pruebas en la PC (Unity)
  hil/                  Pruebas con hardware
```

Regla de dependencias: `logic/` no incluye nada de `drivers/`, `net/` ni Arduino; `drivers/` no toma decisiones; `main.cpp` solo ordena las llamadas.

## 6. Parámetros

Una tabla en `app/params.cpp` define cada atributo compartido de telemetria.md, sección 5:

| Campo | Ejemplo |
| --- | --- |
| Key | `safe_ongrid_kw` |
| Tipo | float |
| Default | 35 |
| Mínimo / máximo | 0 / 60 |
| Se guarda en flash | sí |

Además, una lista de reglas de coherencia (por ejemplo `cool_off_c < cool_on_c`, `soc_min_pct < soc_min_offgrid_pct`, `bms_timeout_ms < inv_cfg_bms_timeout_s`).

**Al arrancar:** se cargan los valores de flash (NVS, con la librería `Preferences` de Arduino); si una key no está o está fuera de rango, se usa el default.

**Al recibir un atributo:** se valida tipo, rango y coherencia. Si pasa, se aplica y se guarda en flash solo si cambió. Si no pasa, se descarta y se publica `sys_config_rejected`. Del mismo listado sale la lista de keys que se piden a ThingsBoard al conectar.

## 7. Drivers

**CAN (BMS).**
- Se leen frames hasta vaciar los dos buffers de recepción del MCP2515 en cada vuelta, sin esperar a que lleguen (reemplaza la espera de 1,5 s de hoy y corrige la pérdida de frames).
- Se aplica la máscara de dirección a los IDs (`0x4210 + dirección`).
- Se corrigen los errores de parseo conocidos (`balance_charge_request`, `discharge_forbidden`).
- El pedido `0x4200` se manda al arrancar: en el banco, con el firmware v1, un solo pedido alcanzó para que el BMS empezara a mandar sus frames periódicamente. Se repite solo si pasan 3 s sin recibir nada (por ejemplo, si el BMS se reinició).
- Si pasan 10 s sin tramas, se vuelve a configurar el MCP2515, como máximo una vez cada 10 s. Una caída de la alimentación de 5 V puede resetear el MCP2515 sin resetear el ESP32, y después del reset queda en modo configuración, sin recibir nada. Los 10 s son más que `bms_timeout_ms` (5 s): primero se maneja la pérdida del BMS como siempre. También reintenta si el MCP2515 no contestó al arrancar. Cada reconfiguración suma uno en `sys_can_reinits`.

**Modbus (inversor y gas).** ModbusMaster sin cambios, cada equipo en su puerto. El manejo de equipos caídos está en la agenda (sección 3).

**DHT.** Lectura cada 3 s. Una lectura NaN cuenta como falla.

**Relés.** Solo los maneja el control. El relé de placas calefactoras no se configura (sección 9).

**Pantalla.** Páginas de 10 líneas de 26 caracteres, una por subsistema, que rotan cada 5 s:

| Página | Contenido |
| --- | --- |
| 1. Resumen | Red (en red, isla), SOC y estado de la batería, potencias de red, inversor y cargador (estimada: `grid_p_kw + inv_p_kw`), WiFi, nube, modo seguro, uptime y una línea de estado con las protecciones o avisos activos |
| 2. Batería | SOC y SOH, tensión, corriente y estado, celdas (tensión y temperatura, mínima y máxima), límites de carga y descarga del BMS, bloqueos y códigos de falla, alarma y protección |
| 3. Inversor | Estado (en marcha, standby, falla, alarma), isla o red, potencia AC, lado DC, y lo que se le pide: objetivo de red (353), límites de carga (764) y descarga (763), encendido (650/651) |
| 4. Red y cargador | Límite vigente y de dónde sale (normal: `grid_import_kw`; modo seguro: `safe_ongrid_kw`; isla: `safe_offgrid_kw`), importación real, cargador estimado, tensión y corriente por fase, frecuencia |
| 5. Térmica y gas | Gabinete (DHT), celda más caliente, temperatura de control, estado térmico, ventiladores, umbrales, y el detector de gas |

Con una protección que apaga el inversor activa (temperatura crítica, gas, SOC mínimo en isla), la rotación se detiene en una página de alerta en rojo: qué protección es y cómo se libera. Las que limitan o avisan se muestran en la línea de estado del resumen, sin cortar la rotación.

`app/display_pages` arma el texto y el color de cada línea a partir del estado (código puro, con pruebas en la PC); `drivers/display` solo dibuja. Cada 1 s se arma la página que toca, y en cada vuelta del lazo se dibuja como mucho una línea que haya cambiado (unos ms): un cambio de página se completa en 10 vueltas, sin trabar el lazo. Cada línea se escribe con su color de fondo y completa con espacios, así no parpadea ni deja restos.

La pantalla tiene su propio bus SPI (HSPI, pines 32 y 13), separado del MCP2515 (VSPI): hardware_connection.md, sección 4.4.

## 8. Red

- **Conexión:** WiFi con reconexión automática; MQTT con reconexión con espera creciente. Un intento espera como máximo 2 s para abrir la conexión TCP y 2 s la respuesta del servidor. Cada intento resuelve de nuevo el nombre del servidor y se conecta a esa dirección: ThingsBoard Cloud está detrás de un balanceador y la dirección puede cambiar. La resolución no traba el lazo (`net/dns_async`): la función estándar de Arduino espera hasta 15 s si el DNS no responde, lo que pasa en cualquier corte de internet. Se le pasa el pedido a la librería de red y se revisa la respuesta en las vueltas siguientes, con un tope de 5 s. La librería guarda cada respuesta solo el tiempo que indica el DNS. Reintentos a los 5, 10, 20 y después cada 30 s.
- **Al conectar:** suscripción a atributos compartidos y RPC, pedido de todos los atributos, publicación de todos los atributos de cliente.
- **Telemetría:** cada `telemetry_period_ms`, tres mensajes (BMS, inversor y red, gabinete), armados por `telemetry_map` con las keys de telemetria.md. Cada grupo se publica solo con datos válidos y recientes. Los opcionales se habilitan compilando con `-D TELEMETRY_OPTIONAL`.
- **Atributos de cliente:** cada 1 s se compara contra lo último publicado y se envían, en un solo mensaje, los que cambiaron.
- **Atributos compartidos:** se validan contra la tabla de parámetros, se guardan en flash los que cambiaron, y los rechazados se informan en `sys_config_rejected` como `key=valor (motivo)`. En el monitor serie, cada parámetro que cambia deja una línea `[params] cool_on_c: 25 -> 26`, y cada rechazo una línea `[mqtt] rejected: ...`; los valores que llegan sin cambios (al conectar llegan todos) no se muestran. Las keys desconocidas (por ejemplo, las de v1 que sigan en ThingsBoard) se ignoran.
- **Versión:** `sys_fw_version` sale de git al compilar (`scripts/version.py`): el tag, o el commit si no hay tag, con `-dirty` si había cambios sin commitear.
- **RPC:** `reset_protection` lo resuelve el control, que decide si rearma; la respuesta vuelve por MQTT. `reboot` responde y reinicia el ESP32 1 s después.
- **Eventos:** `app/events` compara, después de cada ciclo de control, las protecciones, el estado del inversor, la red, los ventiladores y la orden de encendido con las del ciclo anterior, y cada cambio es un evento. Otros salen de donde pasan: el arranque, la reconfiguración del CAN, los parámetros, los RPC y la conexión. `app/event_log` los imprime en el monitor serie como `[event] ...` y los encola; `net/mqtt_client` publica hasta 4 por vuelta como `sys_event` (telemetria.md, sección 3.6).

## 9. Pines

El cableado completo, con el dibujo de la placa, está en [hardware_connection.md](hardware_connection.md).

| Función | Pin actual | Propuesta | Motivo |
| --- | --- | --- | --- |
| RS485 inversor TX / RX / DE-RE | 17 / 16 / 4 | Sin cambios | |
| RS485 gas TX / RX / DE-RE | 27 / 26 / 25 | Sin cambios | |
| CAN CS / INT | 15 / 22 | Sin cambios | GPIO 15 es pin de *strapping*; *verificar* que el módulo no afecte el arranque |
| SPI del CAN (VSPI) SCK / MISO / MOSI | 18 / 19 / 23 | Sin cambios | Antes compartido con la pantalla |
| DHT | 33 | Sin cambios | |
| Relé ventiladores | 14 | Sin cambios | Puede dar un pulso al arrancar; aceptable |
| Relé placas | 12 | Desconectar | Pin de *strapping*: si queda en alto al arrancar, el ESP32 no bootea. Sin heating por ahora |
| LED | 2 | Sin cambios | Es el LED de la placa |
| Pantalla CS | 5 | Sin cambios | |
| Pantalla DC | 2 | **21** | Chocaba con el LED |
| Pantalla RST | 4 | **3,3 V** | Chocaba con el DE-RE del inversor: cada respuesta Modbus reseteaba la pantalla. El firmware la resetea por comando |
| Pantalla SCK / MOSI | 18 / 23 | **32 / 13**, bus SPI propio (HSPI) | No compartir el cableado del CAN |

Los pines propuestos (13, 21 y 32) están libres hoy; *a confirmar con el cableado*.

## 10. Arranque y watchdog

1. Cargar parámetros de flash.
2. Inicializar drivers y pantalla.
3. Entrar al lazo. La máquina A empieza en ARRANQUE (modo seguro), así que el ESP32 nunca opera con valores sin validar.
4. Cuando el inversor responde por primera vez, la agenda escribe la configuración (`inv_cfg_*`, incluidos los timeouts de EMS y BMS).
5. Cuando llegan los atributos de ThingsBoard, la máquina A pasa a CONECTADO.

**Watchdog.** `enableLoopWDT()` de Arduino en `setup()`: si una vuelta del `loop()` tarda más que el timeout del watchdog, el ESP32 se reinicia. El timeout es de 10 s: las vueltas duran como máximo unos 4 s (sección 2). Watchdog más reinicio quedan por debajo del timeout de EMS del inversor (30 s), así que un reinicio no lo apaga.

**Firmware de solo lectura (`esp32_readonly`).** Entorno de compilación (`-D INVERTER_READ_ONLY`) en el que el resolvedor calcula todo y lo muestra, pero no se escribe nada en el inversor. Los ventiladores sí se manejan. Permite verificar en el equipo real que el firmware decidiría lo correcto antes de dejarlo actuar. Es lo que hacía la etapa 4.

## 11. Pruebas

| Nivel | Qué cubre | Cómo |
| --- | --- | --- |
| Unitarias (`test/native`) | Parsers, parámetros, máquinas, protecciones, resolvedor, mapa de telemetría | Entorno `native` de PlatformIO con Unity, en la PC. Escenarios tabulados: sin nube, isla, BMS inválido, temperatura crítica, gas, SOC bajo en isla, DHT caído, y sus combinaciones |
| Con hardware (`test/hil`) | Cada driver contra el equipo real | Un entorno por periférico: `hil_display`, `hil_dht_relay`, `hil_mqtt`, `hil_can`, `hil_gas`, `hil_inverter`. Qué mirar en cada una: [banco.md](banco.md) |
| Integración | Firmware completo en `esp32_readonly` y luego actuando | En el banco, con la lista de verificaciones de la sección 13 |

Entornos de PlatformIO resultantes: `esp32` (firmware), `native` (pruebas en la PC) y los `hil_*`. Integración continua en GitHub Actions: compilar `esp32` y los `hil_*`, y correr `native`, en cada PR.

## 12. Qué se reutiliza

| Código actual | Destino |
| --- | --- |
| `bms_parser`, `inverter_parser`, `gas_parser` | `logic/`, con las correcciones de la sección 7 y pruebas unitarias |
| Mapa de registros (`inverter.h`, `inverter_scales.h`) | `logic/inverter_registers.h` |
| `bms_can.cpp` | Base de `drivers/can_mcp2515`, con el drenado de buffers |
| `inverter.cpp`, `gas_alarm.cpp`, `dht_sensor.cpp` | Base de `drivers/modbus_io` y `drivers/dht_io` |
| `cooling_control.cpp` | Referencia para la máquina D; se reescribe como código puro |
| `thermal_control.cpp`, `telemetria.cpp`, `main.cpp` | Se reemplazan |
| `test/test_leer_registros` | Se conserva como herramienta de diagnóstico |

## 13. Plan de trabajo

Cada etapa es un PR que se puede probar por sí mismo.

| Etapa | Contenido | Listo cuando |
| --- | --- | --- |
| **0. Orden** | Sacar `credentials.h` del repositorio (y rotar las credenciales), plantilla `credentials.example.h`, compilación en GitHub Actions | El repositorio no tiene secretos y cada PR compila |
| **1. Esqueleto** | Directorios, `SystemState`, `params` con flash y validación, entorno `native`, parsers movidos y corregidos con pruebas | Las pruebas de parsers y parámetros pasan en la PC |
| **2. Lectura** | Lazo de la sección 2 con CAN, agenda de Modbus (solo lecturas), DHT, gas y watchdog; pines de la pantalla corregidos; medición de la duración de cada vuelta | En el banco, el estado se llena con datos frescos y válidos, y desconectar un periférico no hace que una vuelta supere 3 s |
| **3. Red** | Telemetría con las keys nuevas, atributos de cliente por cambio, atributos compartidos validados, RPC | En ThingsBoard llegan las keys del contrato, dentro del presupuesto, y un valor fuera de rango se rechaza |
| **4. Control en seco** | Máquinas A–E, protecciones y resolvedor con pruebas unitarias; el control calcula y muestra las salidas del inversor sin escribirlas; los ventiladores ya siguen al resolvedor | Las pruebas de escenarios pasan, y en el banco las salidas calculadas coinciden con lo esperado |
| **5. Control activo** | Escrituras al inversor (tabla de escrituras, configuración), entorno `esp32_readonly`; reglas, alarmas y dashboards de ThingsBoard (thingsboard.md) | Las verificaciones de equipo (lista abajo) están hechas, y las reglas y alarmas responden a los atributos del ESP32 |
| **6. OTA** | Actualización del firmware desde ThingsBoard (paquete OTA del perfil, descarga por MQTT, checksum, la otra partición y reinicio), con rollback si la versión nueva no llega a conectarse | Se actualiza un ESP32 en el sitio sin tocarlo, y una versión que no conecta vuelve sola a la anterior |
| **Pantalla (opcional)** | Páginas de la pantalla (sección 7), en su propio bus SPI. Está en esta rama (`firmware/pantalla`), fuera del firmware de campo | Muestra el estado sin afectar el lazo |

**Verificaciones de equipo (etapa 5)**, tomadas de los puntos *a verificar* de los demás documentos:

- [ ] El inversor respeta el límite de carga del registro 764.
- [ ] Con 655 = 0, el inversor pasa a isla solo al cortar la red, y vuelve solo.
- [ ] En isla, si el cargador no baja la potencia a tiempo: cuánto cae la tensión (prueba de campo).
- [ ] Las escrituras de cada segundo (entre 3 y 6) más las lecturas entran en el ciclo, y la secuencia de arranque (28 escrituras) se completa en pocos segundos.
- [ ] Ningún registro de la tabla es rechazado (líneas `rejected` en el monitor).
- [ ] El inversor conserva la configuración sin reescribirla. Si la pierde, volver a reescribirla periódicamente como el EMS original.
- [ ] El inversor acepta el bloque de batería completo (6000 a 6010). Si se comporta raro, volver a escribir solo 6003, 6005 y 6006, como el EMS original. En particular, el signo de 6001 (se manda positivo = carga).
- [ ] El inversor acepta los valores escritos en 6005 y 6006.
- [ ] Sentido del bit 13 del registro 52 (cortando la red).
- [ ] El inversor vuelve a encender con 650 tras un apagado por timeout de EMS.
- [ ] Comportamiento del cargador e inversor al pasar a isla y ante una demanda mayor que la que permite la batería.
- [ ] El BMS sigue mandando sus frames sin repetir el pedido `0x4200`, y con qué dirección responde.
- [x] Convención de signo de `bms_current_a`: positivo = carga (banco, 9 de diciembre).
- [ ] El pin de CS del CAN (GPIO 15) no afecta el arranque.
- [ ] Peor caso de una vuelta del lazo por debajo de 3 s: inversor desconectado, alarma de gas desconectada y sin internet, a la vez.
- [ ] Tiempo de respuesta del inversor por transacción, para confirmar cuántas escrituras entran en un ciclo de 1 s.
- [ ] Gas: riesgo de chispa de ventiladores y relés.

## 14. Mejoras futuras

- **Tareas de FreeRTOS.** Separar el control de las operaciones que pueden demorar en tareas independientes garantizaría el ciclo de 1 s exacto. Se descartó por ahora para no sumar una herramienta que el equipo no conoce; la separación entre `logic/` y `drivers/` deja el código listo para ese cambio si hiciera falta.
- **Timeout de Modbus más corto.** ModbusMaster fija el timeout en 2 s. Bajarlo (copiando la librería o cambiándola) reduciría el peor caso de una vuelta; hoy lo cubre la agenda con equipos caídos.
