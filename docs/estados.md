# Modelo de estados del ESP32

Cómo decide el ESP32 qué escribir en el inversor y en los relés. Complementa la sección 5 de [arquitectura.md](arquitectura.md); las protecciones están definidas en su sección 4 y los atributos en [telemetria.md](telemetria.md).

Estado: implementado en el firmware v2 desde la etapa 4 (`src/logic/machines`, `protections`, `resolver` y `src/app/control`), con pruebas de escenarios en `test/native/test_control`.

## 1. Enfoque

Las condiciones del sistema se superponen: puede estar en isla, sin conexión con ThingsBoard y con el dato del BMS inválido al mismo tiempo. Una única máquina de estados necesitaría un estado por cada combinación.

En su lugar hay **cuatro máquinas independientes de control**, **una máquina de observación** y un **resolvedor**:

- Cada máquina sigue una sola dimensión del sistema y cambia de estado por su cuenta.
- El resolvedor corre en cada ciclo de control (1 s), mira el estado de las cuatro máquinas de control (A a D) y calcula cada salida en un único lugar, con un orden de prioridad fijo.
- La máquina de observación (E, estado de la batería) solo se reporta a ThingsBoard; el resolvedor no la usa.

Ninguna otra parte del firmware escribe registros del inversor ni relés.

## 2. Máquinas

### 2.1 A — Conectividad con ThingsBoard

```mermaid
stateDiagram-v2
    [*] --> ARRANQUE
    ARRANQUE --> CONECTADO: atributos compartidos recibidos (con grid_import_kw)
    CONECTADO --> SIN_NUBE: MQTT caído más de cloud_timeout_ms
    SIN_NUBE --> CONECTADO: reconecta y relee atributos
```

| Estado | Comportamiento |
| --- | --- |
| ARRANQUE | Modo seguro: usa los valores guardados en flash y `safe_ongrid_kw` |
| CONECTADO | Aplica lo que manda ThingsBoard, saturado por las protecciones |
| SIN_NUBE | Modo seguro: `safe_ongrid_kw` y el último `charge_current_a` recibido |

ARRANQUE y SIN_NUBE se reportan con `sys_safe_mode = true`. Para salir de ARRANQUE no alcanza con conectar: tienen que llegar los atributos compartidos con al menos `grid_import_kw`, en la respuesta al pedido que se hace al conectar o en una actualización posterior. Sirve de chequeo de que la plataforma está bien configurada; un dispositivo sin atributos cargados se queda en modo seguro.

### 2.2 B — Red

```mermaid
stateDiagram-v2
    [*] --> DESCONOCIDO
    DESCONOCIDO --> CON_RED: inversor responde, hay red
    DESCONOCIDO --> ISLA: inversor responde, no hay red
    CON_RED --> ISLA: sin red durante offgrid_confirm_ms
    ISLA --> CON_RED: con red durante offgrid_confirm_ms
    CON_RED --> DESCONOCIDO: inversor sin comunicación
    ISLA --> DESCONOCIDO: inversor sin comunicación
```

La presencia de red sale del registro 52, bit 13. El tiempo de confirmación `offgrid_confirm_ms` evita oscilar ante un microcorte (5 s propuesto, *a confirmar con Sebastián*). ISLA se reporta con `off_grid = true`; DESCONOCIDO, con `inv_comm_ok = false`.

### 2.3 C — Protecciones

Cada protección de la sección 4 de arquitectura.md se activa y se libera por su cuenta, con su propio disparo y rearme. El resolvedor solo mira cuáles están activas, agrupadas por efecto:

| Efecto | Protecciones |
| --- | --- |
| Apagado | Temperatura crítica (latch, rearme manual), gas (latch, rearme manual), SOC bajo en isla (se libera al volver la red) |
| Limitación | BMS inválido, SOC mínimo |
| Solo aviso | Temperatura alta, DHT caído, sensor de gas sin respuesta |

Cada protección se reporta con su atributo `prot_*` o `*_ok`.

### 2.4 D — Térmica

```mermaid
stateDiagram-v2
    [*] --> MONITOR
    MONITOR --> COOLING: T > cool_on_c
    COOLING --> MONITOR: T < cool_off_c
```

T es el máximo entre la temperatura ambiente y la temperatura máxima de celda del BMS; con el DHT caído, solo la de celda (sección 4.3 de arquitectura.md). Sin heating por ahora. Controla los ventiladores y se reporta con `sys_thermal_state`. Los umbrales de temperatura alta y crítica son protecciones (máquina C), no estados de esta máquina.

### 2.5 E — Estado de la batería (observación)

```mermaid
stateDiagram-v2
    [*] --> OFFLINE
    OFFLINE --> STANDBY: dato del BMS válido
    STANDBY --> CARGANDO: corriente de carga > bat_idle_current_a
    STANDBY --> DESCARGANDO: corriente de descarga > bat_idle_current_a
    CARGANDO --> STANDBY: corriente < bat_idle_current_a
    DESCARGANDO --> STANDBY: corriente < bat_idle_current_a
```

Desde cualquier estado se pasa a OFFLINE si el dato del BMS es inválido (no llegan sus tramas).

| Estado | Condición |
| --- | --- |
| OFFLINE | BMS inválido |
| CARGANDO | Corriente de carga por encima de `bat_idle_current_a` |
| DESCARGANDO | Corriente de descarga por encima de `bat_idle_current_a` |
| STANDBY | Ni una ni otra |

El estado del BMS (sleep, carga, descarga, idle) no se usa: este BMS informa *sleep* siempre que está quieto, con los contactores cerrados, y nunca *idle*. STANDBY cubre la batería sin corriente: isla sin consumo, batería llena o vacía, el cargador tomando todo de la red, o el inversor apagado.

Se reporta con `bat_state`. No interviene en el control: si la batería carga o descarga lo determinan `grid_import_kw` y el consumo del cargador, no el ESP32. El umbral `bat_idle_current_a` evita que el estado oscile alrededor de 0 A (2 A). Convención de signo: corriente positiva es carga (verificado en el banco cargando desde la red; telemetria.md, sección 1).

## 3. Resolvedor

En cada ciclo de control calcula estas salidas, cada una con sus reglas evaluadas en orden (la primera que aplica gana):

| Salida | Reglas |
| --- | --- |
| Encendido del inversor (650 / 651) | 1. Protección de apagado activa → apagar (651). 2. Si no → encender (650) |
| Setpoint de red (353) | 1. ISLA → 0. 2. ARRANQUE o SIN_NUBE → −`safe_ongrid_kw`. 3. CONECTADO → −`grid_import_kw` |
| Corriente de carga (764) | 1. BMS inválido → 0. 2. Si no → mín(`charge_current_a`, `bms_max_charge_a`) |
| Corriente de descarga (763) | 1. BMS inválido o SOC mínimo → 0. 2. ISLA → mín(`inv_max_discharge_a`, `bms_max_discharge_a`, `safe_offgrid_kw` / `bms_voltage_v`). 3. Si no → mín(`inv_max_discharge_a`, `bms_max_discharge_a`) |
| Pasamanos BMS → inversor (6000s) | 1. BMS válido → escribir los valores del BMS. 2. BMS inválido → escribir los últimos SOC y tensión válidos, con corrientes en 0 (ver 4.1). En ambos casos, 6007 y 6008 (límites de potencia) se escriben siempre con `bat_max_charge_kw` y `bat_max_discharge_kw`: son valores fijos de referencia del pack que solo actúan como respaldo, porque el control se hace por corriente. Se refrescan como el resto del bloque, para que no quede un valor remanente en el inversor |
| Ventiladores | 1. Gas o temperatura crítica → ON. 2. DHT caído → ON. 3. Si no → lo que diga la máquina térmica |
| Placas calefactoras | Siempre OFF (sin heating por ahora) |

Con el inversor en DESCONOCIDO no se escribe nada: el resolvedor sigue calculando, pero las escrituras fallan y se reintentan en el ciclo siguiente.

Las corrientes de carga y descarga resultantes se publican como telemetría (`inv_charge_limit_a`, `inv_discharge_limit_a`; telemetria.md, 3.5). ThingsBoard usa la de descarga para calcular cuánto puede consumir el cargador (thingsboard.md, R3): como ya incluye el BMS, el SOC mínimo y el recorte en isla, ThingsBoard no repite esas reglas.

## 4. Decisiones

### 4.1 BMS inválido: pasamanos

**Decisión:** se siguen escribiendo los registros 6000, con los límites de corriente en 0 y los últimos SOC y tensión válidos.

Se descartó dejar de escribirlos para que el inversor dispare su propia protección por timeout de BMS (registro 324): agrega una barrera independiente del firmware, pero puede dejar al inversor en falla y requerir un rearme. El timeout del registro 324 sigue configurado como respaldo para el caso en que el ESP32 deje de escribir por completo (4.3).

### 4.2 Corriente de carga sin conexión

Sin ThingsBoard se mantiene el último `charge_current_a` recibido, saturado por `bms_max_charge_a`. El BMS reduce su máximo a medida que la batería se acerca a la carga completa, lo que acota el riesgo de que la rampa quede congelada.

### 4.3 Inversor sin comunicación o ESP32 colgado

Para el inversor los dos casos son iguales: deja de recibir escrituras del EMS. Se cubren con tres capas:

1. **El inversor se protege solo.** Al arrancar, el ESP32 configura el timeout de EMS (registros 331 y 339) y el timeout de BMS (registro 324). Como el ESP32 escribe cada segundo, en operación normal no se disparan; si se corta el RS485 o se cuelga el ESP32, el inversor se apaga solo. Valores en `inv_cfg_ems_timeout_ms`, `inv_cfg_ems_timeout_action` e `inv_cfg_bms_timeout_s` (ver telemetria.md).
2. **El ESP32 no se queda colgado.** Watchdog de hardware habilitado: si el ciclo de control se traba, el ESP32 se reinicia y arranca en ARRANQUE (modo seguro).
3. **ThingsBoard se entera.** Si el inversor no responde y el ESP32 sí, se publica `inv_comm_ok = false`. Si el ESP32 se cuelga, ThingsBoard lo detecta por inactividad, igual que una pérdida de conexión.

**Consecuencia aceptada:** el cargador no tiene bypass, así que si el inversor pasa a standby o se apaga, se corta la carga del vehículo. Se acepta: sin control sobre el inversor, es preferible cortar.

**Acción al vencer el timeout de EMS: apagado (339 = 1).** El standby ("potencia 0" según la tabla) no es una opción clara: el inversor no controla la potencia de salida, que la determina la carga, así que llevarla a 0 implica abrir un relé, y si en cambio el 0 se refiere al intercambio con la red, el cargador quedaría alimentado por la batería en lazo abierto. El apagado tiene un comportamiento conocido y se recupera con el comando de encendido (650), que el resolvedor envía en cuanto vuelve la comunicación.

**A verificar en el equipo:** que el inversor acepte el encendido (650) desde el ESP32 después de un apagado por timeout de EMS, sin un rearme previo. El manual no lista el timeout entre las fallas, lo que sugiere un apagado comandado, pero no está confirmado. Prueba: configurar 331 en unos 10 s y 339 en 1, cortar las escrituras hasta que el inversor se apague, retomarlas con 650 y verificar el bit 2 del registro 32. Si no se recupera, las alternativas son 339 = 0 (si el standby se recupera solo) o dejar deshabilitado el timeout de EMS y depender solo del timeout de BMS (registro 324).
