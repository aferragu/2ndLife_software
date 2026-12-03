# ThingsBoard

Qué tiene que hacer ThingsBoard: configuración del dispositivo, cadenas de reglas y dashboards. Complementa [arquitectura.md](arquitectura.md) (responsabilidades), [estados.md](estados.md) (lo que hace el ESP32) y [telemetria.md](telemetria.md) (las keys).

Estado: **propuesta**. Las reglas actuales de ThingsBoard no siguen todavía este documento, salvo el envío de potencia a EveMove, que ya existe.

## 1. Responsabilidades

ThingsBoard es dueño de la **estrategia**: decide cuánta potencia se toma de la red, con qué corriente se carga la batería y cuánto puede consumir el cargador. El ESP32 aplica esas decisiones, las satura contra los límites físicos y se protege solo cuando no hay conexión (arquitectura.md, sección 4).

Cualquier valor que ThingsBoard mande puede ser rechazado por el ESP32 si está fuera de rango; el rechazo llega en `sys_config_rejected` (regla R7).

## 2. Configuración del dispositivo

### 2.1 Atributos de servidor

Parámetros que solo usan las reglas; el ESP32 no los ve.

| Atributo | Default | Uso |
| --- | --- | --- |
| `inactivityTimeout` | 60000 (ms) | Tiempo sin actividad para marcar el dispositivo como inactivo (R1). El default de la plataforma es 600 s, demasiado para el modo seguro. Tiene que ser al menos 3 veces `telemetry_period_ms` (telemetria.md, 5.3) |
| `V1` | 4,00 V | Rampa de carga: tensión de celda donde empieza a bajar la corriente (R5). *A confirmar con Sebastián* |
| `V2` | 4,10 V | Rampa de carga: tensión de celda donde la corriente llega a `I_MIN` (R5), por debajo del corte de carga del BMS (4,15 V por celda). *A confirmar con Sebastián* |
| `I_MAX` | 25 A | Rampa de carga: corriente por debajo de `V1` (R5) |
| `I_MIN` | 1 A | Rampa de carga: corriente por encima de `V2` (R5) |
| `charge_current_deadband_a` | 1 A | Cambio mínimo de `charge_current_a` para reenviarlo al ESP32 (R5) |
| `temp_high_evse_limit_kw` | *a definir* | Potencia máxima del cargador con temperatura alta (R3) |
| `charge_box_id` | dado por EveMove | Identificador del cargador en la API de EveMove (R4). Fijo para la etapa de desarrollo |
| `setec_token` | dado por EveMove | Token de la API de EveMove (R4). Fijo para la etapa de desarrollo |

ThingsBoard mantiene además, automáticamente, `active`, `lastActivityTime` e `inactivityAlarmTime`.

### 2.2 Atributos compartidos

Los que lista [telemetria.md](telemetria.md), sección 5, con los valores acordados. Se editan desde el dashboard de configuración (sección 4.2). El widget de edición aplica los mismos rangos que el firmware, como primera barrera; la validación del ESP32 es la que manda.

### 2.3 Scripts de carga y limpieza

En la carpeta `thingsboard/` del repositorio. Usan la API REST de ThingsBoard con el JWT del usuario: se copia desde el perfil (*Copy JWT token*), y si no está en la variable `TB_JWT` el script lo pide sin mostrarlo. ThingsBoard lo copia con el prefijo `Bearer `; el script lo saca. Vence en unas horas, y si está vencido el script lo avisa con la hora. El ID de cada device se copia desde sus detalles (*Copy device Id*). La URL por defecto es `https://thingsboard.cloud`; se cambia con `TB_URL`. Necesitan `bash`, `curl` y `python3`.

- **`tb_init_device.sh DEVICE_ID [PROXY_ID]`** carga la configuración del device:
  - los atributos compartidos de telemetria.md §5, leídos de la tabla del firmware (`src/app/params.cpp`), así que las keys son siempre las que espera el ESP32; todos con su default, salvo `grid_import_kw`, que va en su valor de operación (40 kW);
  - los atributos de servidor de la sección 2.1, salvo `temp_high_evse_limit_kw`, que está sin definir;
  - las credenciales de EveMove, que pide sin mostrarlas para que no queden en el historial de la terminal; con Enter se saltean y quedan las que había;
  - si se da `PROXY_ID`, la relación `PowerLimitProxy` hacia el proxy de EveMove (R4).

  Pisa las keys que ya existen y deja las demás. Al final avisa si el device tiene atributos compartidos que el firmware no usa, como nombres viejos o errores de tipeo.
- **`tb_clear_device.sh [--all] DEVICE_ID`** deja el device vacío: borra los atributos de cliente, los compartidos y toda la telemetría, con su historial. Los atributos de cliente no se pueden borrar desde la interfaz, solo por la API. Los de servidor se conservan, porque tienen los parámetros de las reglas y las credenciales de EveMove; con `--all` se borran también. Los que mantiene ThingsBoard (`active`, `lastActivityTime`, …) no se tocan nunca. Antes de borrar muestra qué va a borrar y pide escribir el nombre del device.
- **`tb_set_alarms.sh [--dry-run] DEVICE_ID`** carga las reglas de alarma de R7 para el perfil del device, definidas en `alarms.py`. Son reglas del sistema de alarmas de ThingsBoard 4.3 (*Alarms → Alarm rules*), que se guardan con `POST /api/alarm/rule`. Si se corre otra vez, actualiza las que ya existen en vez de duplicarlas. Las reglas de alarma viejas del perfil (*Old* en la interfaz) no las toca. Con `--dry-run` deja en `thingsboard/.backup/`, que git ignora, lo que enviaría, sin enviarlo. Si el device está en el perfil por defecto, no hace nada.
- **`tb_set_calculated_fields.sh [--test-only] DEVICE_ID`** carga los campos calculados del perfil (hoy, R5), definidos en `calculated_fields.py`. Antes de guardar, corre los casos de prueba de cada script en el motor TBEL del propio ThingsBoard (`POST /api/calculatedField/testScript`) y, si alguno no da lo esperado, no guarda nada. Si se corre otra vez, actualiza los campos que ya existen. Con `--test-only` solo corre las pruebas.
- **`params_json.py`** imprime los atributos compartidos del firmware en JSON. Lo usa `tb_init_device.sh`; sirve también para mirar los defaults.

Para dejar un device como nuevo: `tb_clear_device.sh` y después `tb_init_device.sh`.

## 3. Cadenas de reglas

**Límite del plan:** la cuenta de ThingsBoard admite pocas cadenas de reglas (unas 3, *a confirmar*). Hoy hay tres: Root, que la usan los otros dispositivos y se queda; `EMS - Oferta de potencia`, la de EveMove; y `2ndLife EMS`, la nuestra. Por eso las reglas que necesitan la cadena son **ramas de una sola cadena**, `2ndLife EMS`, y no cadenas separadas. Lo que se puede resolver en el perfil del dispositivo va ahí, porque no cuenta como cadena: las alarmas (R7, reglas de alarma) y los cálculos (R5, campo calculado). Al armar R4, lo de `EMS - Oferta de potencia` se pasa a `2ndLife EMS` y esa cadena se borra, lo que libera un lugar.

| Regla | Disparo | Qué hace |
| --- | --- | --- |
| R1 | Inactividad / actividad del dispositivo | Modo seguro del cargador cuando se pierde el ESP32 |
| R2 | Cambio de cualquier entrada de R3 | Recalcula el límite del cargador |
| R3 | — | Cálculo del límite del cargador (nodo de script) |
| R4 | Cambio del límite calculado | Envía el límite a EveMove |
| R5 | Telemetría del BMS o cambio de parámetros | Rampa de corriente de carga (campo calculado del perfil) |
| R6 | Cambio de `grid_import_kw` | Estrategia de operación |
| R7 | Atributos de cliente y telemetría | Alarmas |

### R1 — Inactividad del ESP32

Usa la detección de actividad de la plataforma: si pasa `inactivityTimeout` desde el `lastActivityTime` del dispositivo, ThingsBoard genera un evento de inactividad; cuando el dispositivo vuelve a enviar datos, un evento de actividad.

- **Evento de inactividad:** marca el dispositivo como sin control (`evse_mode = SAFE`, atributo de servidor) y dispara R2. Crea la alarma `ESP32 inactivo` (crítica).
- **Evento de actividad:** vuelve a `evse_mode = NORMAL`, dispara R2 y limpia la alarma.

El ESP32 hace lo simétrico de su lado: sin ThingsBoard, toma de la red `safe_ongrid_kw` (estados.md, máquina A).

**Demora de detección:** hasta `inactivityTimeout` (60 s) más el intervalo de revisión de la plataforma (60 s), o sea hasta 2 minutos. Durante ese tiempo el cargador sigue con el último límite. El ESP32 entra en modo seguro antes, a los 30 s (`cloud_timeout_ms`), así que en ese intervalo la batería aporta la diferencia entre el límite del cargador y los 35 kW de red.

**A decidir:** si red e internet se cortan a la vez, el ESP32 probablemente no llegue a publicar `off_grid = true`, y R3 usaría el límite con red (35 kW) en vez del de isla (25 kW). Mientras tanto, el límite local de descarga del ESP32 en isla acota el daño (arquitectura.md, sección 4.2).

### R2 y R3 — Límite del cargador

Un único nodo calcula el límite de potencia del cargador, `evse_limit_kw`, como el **mínimo** de los límites que aplican. Se recalcula cada vez que cambia alguna entrada: `evse_mode`, `off_grid`, `prot_temp_high`, `inv_shutdown`, `bms_data_ok`, `prot_soc_min`, `grid_import_kw` o los atributos compartidos de potencia segura. Es el equivalente del resolvedor del ESP32: una sola regla decide, con un orden fijo.

| Condición | Límite del cargador |
| --- | --- |
| `inv_shutdown = true` | 0: el ESP32 apagó el inversor por una protección (gas, temperatura crítica o SOC bajo en isla) y el cargador tiene que cortar. Las protecciones de gas y temperatura crítica quedan con latch hasta un rearme manual (`reset_protection`), y además disparan su alarma en R7 |
| `off_grid = true` y (`bms_data_ok = false` o `prot_soc_min = true`) | 0: en isla sin batería el inversor no tiene de dónde sacar energía |
| `bms_data_ok = false` o `prot_soc_min = true` | `grid_import_kw`: la batería no aporta (el ESP32 pone la descarga en 0), así que el cargador solo puede tomar lo que da la red |
| `evse_mode = SAFE` y último `off_grid = true` | `safe_offgrid_kw` |
| `evse_mode = SAFE` | `safe_ongrid_kw` |
| `off_grid = true` | `safe_offgrid_kw` |
| `prot_temp_high = true` | `temp_high_evse_limit_kw` |
| Operación normal | *A definir:* `grid_import_kw` más la potencia que la batería puede aportar |

**Operación normal, a definir.** La batería apoya a la red, así que el cargador puede consumir más que `grid_import_kw`. Cuánto más depende de lo que la batería puede entregar en ese momento: entra `bms_max_discharge_a`, `bms_voltage_v`, `bms_soc_pct` y cuánto margen se quiere dejar. Mientras no se defina, el límite normal es `grid_import_kw` (el cargador consume solo de la red).

### R4 — Envío a EveMove

`evse_limit_kw` es cuánto puede consumir el cargador en cada momento. EveMove lo usa como `maxPowerKw`: es la potencia que el cargador ofrece al vehículo en la negociación OCPP, que no manejamos nosotros.

**Nombres.** Adentro del sistema el valor se llama `evse_limit_kw`, igual que en el ESP32 y en R3. Hacia EveMove se llama `maxPowerKw` (así, con `K` mayúscula y `w` minúscula), que es la clave que espera su API. Se usa ese nombre en los dos lugares que ve EveMove: el cuerpo del POST y el atributo del proxy. En el proxy ya se llama así. En el dispositivo propio el valor se llamaba `power_limit` y en la prueba `test_power_offer`; los dos pasan a `evse_limit_kw`.

El valor llega a EveMove por dos caminos, armados en noviembre en un dispositivo de prueba:

- **POST a la API de EveMove** cada vez que el valor cambia: nodo REST API Call con el cuerpo `{"chargeBoxId": …, "timestamp": …, "maxPowerKw": …}` (`timestamp` en ISO-8601) y el encabezado `Authorization: Bearer …`. El identificador del cargador y el token son atributos de servidor del dispositivo (`charge_box_id`, `setec_token`, sección 2.1), no van escritos en la regla. EveMove no tiene acceso a este dispositivo, así que no los ve.
- **Dispositivo proxy** `EVEmove_PowerLimit_Public`, para que EveMove pueda consultar el valor en cualquier momento (GET) sin acceso al dispositivo real. La regla copia el valor al atributo compartido `maxPowerKw` del proxy, que no tiene otra cosa (ya existe con ese nombre). La copia se hace con una relación desde el dispositivo real, *Change Originator* y *Save Attributes*. EveMove lo lee con el token de acceso del proxy: `GET /api/v1/<token del proxy>/attributes?sharedKeys=maxPowerKw`. Ese token no vence y solo da acceso al proxy.

Hay que conectar estos dos caminos a la salida de R3, en lugar del atributo de prueba que usan hoy.

**Debug del nodo REST.** Con el debug activado, ThingsBoard guarda en los eventos del nodo los metadatos del mensaje, token incluido. Sirve para probar, pero en producción hay que apagarlo.

**Si EveMove no puede leer el valor** (ThingsBoard caído o sin respuesta), el cargador pasa a modo seguro: `safe_ongrid_kw`, hoy 35 kW, por debajo de `grid_import_kw` (40 kW). Es lo simétrico de R1, que cubre la caída del ESP32 pero no la de ThingsBoard. Ese valor no cubre la isla, que pide 25 kW (`safe_offgrid_kw`): EveMove no sabe si estamos en isla, y si se cae ThingsBoard tampoco puede enterarse. En ese caso acota el daño el límite local de descarga del ESP32 en isla, como en R1.

*A confirmar con EveMove:*

- Que el modo seguro sea 35 kW.
- Cada cuánto consultan el proxy; estiman que poco, se verifica en la prueba.
- Qué pasa si se corta internet en el sitio. Si el cargador comparte la conexión con el ESP32, EveMove pierde también el cargador, y el límite que aplica es el que el cargador tenga configurado localmente para operar sin conexión. Conviene que ese valor sea también un valor seguro.

### R5 — Rampa de corriente de carga

Calcula la corriente de carga de la batería en función de la tensión de la celda más alta y la envía al ESP32 como atributo compartido `charge_current_a`.

Es un **campo calculado** del perfil del dispositivo (ThingsBoard 4.3, tipo script), no una rama de la cadena de reglas. Se carga con `thingsboard/tb_set_calculated_fields.sh` (sección 2.3), y el script está en `thingsboard/calculated_fields.py`. Se recalcula cada vez que cambia alguna de sus entradas: la telemetría del BMS, los parámetros de la rampa o el propio `charge_current_a`. Así, un cambio de `V1` o `V2` desde el dashboard se aplica sin esperar a la próxima telemetría. Al guardar el atributo compartido, ThingsBoard se lo envía al ESP32.

Con `V = bms_cell_v_max`:

| Condición | `charge_current_a` |
| --- | --- |
| `bms_soc_pct` = 100 | 0 |
| `V ≤ V1` | `I_MAX` |
| `V1 < V < V2` | `I_MAX × (V2 − V) / (V2 − V1)`, con un mínimo de `I_MIN` |
| `V ≥ V2` | `I_MIN` |

Es decir: carga a corriente plena hasta que la celda más alta llega a `V1`; entre `V1` y `V2` la corriente baja en línea recta; desde `V2`, un goteo de `I_MIN` hasta que el SOC llega a 100 %.

Ejemplo con los valores por defecto: con la celda más alta en 4,05 V (a mitad de camino entre 4,00 y 4,10), la corriente es 25 × (4,10 − 4,05) / 0,10 = 12,5 A.

Solo se reenvía si la diferencia con el último valor enviado llega a `charge_current_deadband_a`, para no generar un atributo por cada telemetría. Los valores de los extremos (0, `I_MIN` e `I_MAX`) se envían siempre que cambien, para que la corriente quede exactamente en ellos y no a menos de un margen. El valor se redondea a 0,1 A. El ESP32 la satura con `bms_max_charge_a` y, sin conexión, mantiene el último valor recibido.

*A revisar:* `V1` y `V2` dependen de la química de las celdas. La batería es de auto: por los datos del banco (celdas en 3,83–3,86 V con SOC 99 %, cortes del BMS de 373 V y 265 V con unas 90 celdas en serie, es decir 4,15 V y 2,94 V por celda) es probablemente NMC. Los valores por defecto de abajo están pensados para eso y quedan *a confirmar con Sebastián* contra la hoja de datos. Los valores de v1 (3,20 V y 3,40 V) eran para otra química: con estas celdas la rampa habría mandado siempre `I_MIN`.

### R6 — Estrategia de operación

`grid_import_kw` (40 kW típico) se fija a mano desde el dashboard de configuración. Si más adelante se quiere variar en el tiempo (por ejemplo, según la tarifa horaria), esta es la regla donde iría. Cada cambio dispara R2.

### R7 — Alarmas

Se crean cuando la condición aparece y se limpian solas cuando desaparece.

Salvo `ESP32 inactivo`, que sale de un evento y está en la cadena de reglas (R1), se cargan con `thingsboard/tb_set_alarms.sh` (sección 2.3) como **reglas de alarma** de ThingsBoard 4.3 (*Alarms → Alarm rules*), asignadas al perfil del dispositivo: cada una tiene una condición de creación y una de limpieza sobre atributos o telemetría, y no lleva código. El tipo de la alarma es el nombre de la regla. No dependen del nodo *Device profile* de la cadena: se evalúan cuando se guardan los datos. Las reglas de alarma viejas del perfil (*Old* en la interfaz) no se usan.

Las alarmas que dependen de una key u otra van separadas, para que se vea cuál disparó. El sistema nuevo permite combinar keys distintas con O, así que se podrían unir si se prefiere.

| Alarma | Key (tipo) | Crea | Limpia | Severidad |
| --- | --- | --- | --- | --- |
| ESP32 inactivo | Evento de inactividad (R1, cadena de reglas) | Inactividad | Actividad | Crítica |
| Gas | `prot_gas` (atributo) | `= true` | `= false` | Crítica |
| Temperatura crítica | `prot_temp_critical` (atributo) | `= true` | `= false` | Crítica |
| SOC bajo en isla | `prot_soc_min_offgrid` (atributo) | `= true` | `= false` | Mayor |
| Temperatura alta | `prot_temp_high` (atributo) | `= true` | `= false` | Mayor |
| Sistema en isla | `off_grid` (atributo) | `= true` | `= false` | Mayor |
| Falla del inversor | `inv_fault` (telemetría) | `= 1` | `= 0` | Mayor |
| Falla del BMS | `bms_fault` (telemetría) | `≠ 0` | `= 0` | Mayor |
| Protección del BMS | `bms_protection` (telemetría) | `≠ 0` | `= 0` | Mayor |
| Sin comunicación con el inversor | `inv_comm_ok` (atributo) | `= false` | `= true` | Mayor |
| Dato del BMS inválido | `bms_data_ok` (atributo) | `= false` | `= true` | Mayor |
| SOC mínimo | `prot_soc_min` (atributo) | `= true` | `= false` | Menor |
| Modo seguro del ESP32 | `sys_safe_mode` (atributo) y `active` (atributo de servidor) | `sys_safe_mode = true` y `active = true` | `sys_safe_mode = false` | Menor |
| Sensor ambiente caído | `env_sensor_ok` (atributo) | `= false` | `= true` | Menor |
| Detector de gas sin respuesta | `gas_sensor_ok` (atributo) | `= false` | `= true` | Menor |
| Configuración rechazada | `sys_config_rejected` (atributo) | contiene `=` | no contiene `=` | Advertencia |
| Alarma del inversor | `inv_alarm` (telemetría) | `= 1` | `= 0` | Advertencia |
| Alarma del BMS | `bms_alarm` (telemetría) | `≠ 0` | `= 0` | Advertencia |

Las alarmas de gas y temperatura crítica no se limpian solas: el ESP32 mantiene el latch hasta el rearme manual por RPC (sección 4.2).

**Configuración rechazada.** `sys_config_rejected` tiene la forma `key=valor (motivo)` cuando hay un rechazo y queda vacío cuando el siguiente cambio se aplica. La condición "contiene `=`" evita comparar contra un texto vacío, que la interfaz no siempre acepta.

**Modo seguro del ESP32.** La condición `active = true` evita que se dispare junto con `ESP32 inactivo`, que ya cubre ese caso. Si el ESP32 se pierde estando en modo seguro, la alarma queda activa hasta que vuelva y publique `sys_safe_mode = false`.

## 4. Dashboards

Dos dashboards, para separar quién mira de quién modifica: el de monitoreo es de solo lectura y el de configuración requiere permisos de administrador. Ambos se construyen exclusivamente con las keys de [telemetria.md](telemetria.md).

### 4.1 Monitoreo

| Panel | Contenido | Keys |
| --- | --- | --- |
| Estado general | Indicadores de estado | `active` (servidor), `off_grid`, `sys_safe_mode`, `bat_state`, `inv_running`, `inv_grid_tied`, `inv_shutdown`, `sys_thermal_state` |
| Salud de las fuentes | Indicadores verde/rojo | `bms_data_ok`, `inv_comm_ok`, `env_sensor_ok`, `gas_sensor_ok` |
| Protecciones | Indicadores | `prot_temp_high`, `prot_temp_critical`, `prot_gas`, `prot_soc_min`, `prot_soc_min_offgrid` |
| Alarmas activas | Tabla de alarmas | Alarmas de R7 |
| Potencias | Gráfico temporal | `grid_p_kw`, `inv_p_kw`, `inv_dc_p_kw`; referencias `grid_import_kw` y `evse_limit_kw` |
| Batería | Valores actuales | `bms_soc_pct`, `bms_soh_pct`, `bms_voltage_v`, `bms_current_a` |
| Batería | Gráfico temporal | `bms_soc_pct`, `bms_current_a`, `bms_cell_v_max`, `bms_cell_v_min` |
| Límites de corriente | Gráfico temporal | `charge_current_a` (pedida), `bms_max_charge_a`, `bms_max_discharge_a` |
| Temperaturas | Gráfico temporal | `bms_temp_cell_max_c`, `bms_temp_cell_min_c`, `env_temp_c`; referencias `cool_on_c`, `cool_pot_c`, `cool_critical_c` |
| Red | Gráfico temporal | `grid_v_a`, `grid_v_b`, `grid_v_c`, `grid_i_a`, `grid_i_b`, `grid_i_c`, `grid_freq_hz` |
| Gabinete | Valores actuales | `env_temp_c`, `env_hum_pct` |
| Diagnóstico | Valores actuales | `bms_fault`, `bms_alarm`, `bms_protection`, `inv_fault`, `inv_alarm`, `bms_charge_forbidden`, `bms_discharge_forbidden` |

### 4.2 Configuración

| Panel | Contenido |
| --- | --- |
| Operación | Edición de `grid_import_kw`, `safe_ongrid_kw`, `safe_offgrid_kw`, `soc_min_pct`, `soc_min_offgrid_pct`, `inv_max_discharge_a` |
| Rampa de carga | Edición de `V1`, `V2`, `I_MAX`, `I_MIN`, `charge_current_deadband_a` (atributos de servidor) |
| Térmicos | Edición de `cool_on_c`, `cool_off_c`, `cool_pot_c`, `cool_critical_c` |
| Tiempos | Edición de `telemetry_period_ms` y los tiempos de la sección 5.3 de telemetria.md |
| Inversor | Edición de los `inv_cfg_*` |
| Rechazos | Último valor de `sys_config_rejected` |
| Rearme | Botones RPC `reset_protection` para `thermal` y `gas`, con la respuesta del ESP32 |
| Versiones | `sys_fw_version`, `inv_fw_version`, `bms_charge_cutoff_v`, `bms_discharge_cutoff_v` |

Los dashboards actuales (carpeta `thingsboard/`) se reemplazan por estos.

## 5. Pendientes

- Límite del cargador en operación normal (R3).
- `temp_high_evse_limit_kw`.
- Corte simultáneo de red e internet (R1).
- Defaults de las entradas de R5 (`calculated_fields.py`): hoy los parámetros de la rampa y `charge_current_a` tienen default, así que R5 calcula aunque falten. Revisar si los de la rampa se sacan, para que R5 no calcule con valores que nadie cargó.
- Con EveMove (R4): modo seguro de 35 kW si no pueden leer `maxPowerKw`, frecuencia de consulta y límite local del cargador sin conexión.
- `V1` y `V2` según la hoja de datos de las celdas (R5).
