# Modelo de estados del ESP32

Cómo decide el ESP32 qué escribir en el inversor y en los relés. Complementa la sección 5 de [arquitectura.md](arquitectura.md); las protecciones están definidas en su sección 4 y los atributos en [telemetria.md](telemetria.md).

Estado: **propuesta**. El firmware todavía no lo implementa.

## 1. Enfoque

Las condiciones del sistema se superponen: puede estar en isla, sin conexión con ThingsBoard y con el dato del BMS inválido al mismo tiempo. Una única máquina de estados necesitaría un estado por cada combinación.

En su lugar hay **cuatro máquinas independientes** y un **resolvedor**:

- Cada máquina sigue una sola dimensión del sistema y cambia de estado por su cuenta.
- El resolvedor corre en cada ciclo de control (1 s), mira el estado de las cuatro y calcula cada salida en un único lugar, con un orden de prioridad fijo.

Ninguna otra parte del firmware escribe registros del inversor ni relés.

## 2. Máquinas

### 2.1 A — Conectividad con ThingsBoard

```mermaid
stateDiagram-v2
    [*] --> ARRANQUE
    ARRANQUE --> CONECTADO: atributos compartidos recibidos
    CONECTADO --> SIN_NUBE: MQTT caído más de cloud_timeout_ms
    SIN_NUBE --> CONECTADO: reconecta y relee atributos
```

| Estado | Comportamiento |
| --- | --- |
| ARRANQUE | Modo seguro: usa los valores guardados en flash y `safe_limit_power` |
| CONECTADO | Aplica lo que manda ThingsBoard, saturado por las protecciones |
| SIN_NUBE | Modo seguro: `safe_limit_power` y el último `charge_current_a` recibido |

ARRANQUE y SIN_NUBE se reportan con `sys_safe_mode = true`.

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

La presencia de red sale del registro 52, bit 13. El tiempo de confirmación `offgrid_confirm_ms` evita oscilar ante un microcorte (*valor a definir con Sebastián*). ISLA se reporta con `off_grid = true`; DESCONOCIDO, con `inv_comm_ok = false`.

### 2.3 C — Protecciones

Cada protección de la sección 4 de arquitectura.md se activa y se libera por su cuenta, con su propio disparo y rearme. El resolvedor solo mira cuáles están activas, agrupadas por efecto:

| Efecto | Protecciones |
| --- | --- |
| Apagado (con latch) | Temperatura crítica, gas (*a definir*) |
| Limitación | BMS inválido, SOC mínimo |
| Solo aviso | Temperatura alta, DHT caído, sensor de gas sin respuesta |

Cada protección se reporta con su atributo `prot_*` o `*_ok`.

### 2.4 D — Térmica

MONITOR, HEATING y COOLING, según la estrategia térmica que se defina (sección 4.3 de arquitectura.md). Controla ventiladores y placas; se reporta con `sys_thermal_state`.

## 3. Resolvedor

En cada ciclo de control calcula estas salidas, cada una con sus reglas evaluadas en orden (la primera que aplica gana):

| Salida | Reglas |
| --- | --- |
| Encendido del inversor (650 / 651) | 1. Protección de apagado activa → apagar (651). 2. Si no → encender (650) |
| Setpoint de red (353) | 1. ISLA → 0. 2. ARRANQUE o SIN_NUBE → −`safe_limit_power`. 3. CONECTADO → −`limit_power` |
| Corriente de carga (764) | 1. BMS inválido → 0. 2. Si no → mín(`charge_current_a`, `bms_max_charge_a`) |
| Corriente de descarga (763) | 1. BMS inválido o SOC mínimo → 0. 2. ISLA → mín(`inv_max_discharge_a`, `bms_max_discharge_a`, `safe_limit_power_offgrid` / `bms_voltage_v`). 3. Si no → mín(`inv_max_discharge_a`, `bms_max_discharge_a`) |
| Pasamanos BMS → inversor (6000s) | 1. BMS válido → escribir. 2. BMS inválido → *a discutir* (ver 4.1) |
| Ventiladores | 1. Protección de apagado activa → ON. 2. Si no → lo que diga la máquina térmica |
| Placas calefactoras | 1. BMS inválido → OFF. 2. Si no → lo que diga la máquina térmica |

Con el inversor en DESCONOCIDO no se escribe nada: el resolvedor sigue calculando, pero las escrituras fallan y se reintentan en el ciclo siguiente.

## 4. Decisiones

### 4.1 BMS inválido: pasamanos

*A discutir.* Dos opciones:

- **(a)** Seguir escribiendo los registros 6000 con los límites de corriente en 0.
- **(b)** Dejar de escribirlos, para que el inversor dispare su propia protección por timeout de BMS (registro 324).

La (b) agrega una barrera que no depende del firmware, pero puede dejar al inversor en falla y requerir un rearme. Probablemente se elija la (b); hay que verificar en el equipo cómo se recupera el inversor.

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
