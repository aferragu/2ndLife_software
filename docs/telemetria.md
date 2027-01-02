# Contrato de datos con ThingsBoard

Lista única de lo que el ESP32 envía a ThingsBoard y de lo que recibe. El firmware, los dashboards y las cadenas de reglas se construyen contra esta lista. Complementa la sección 6 de [arquitectura.md](arquitectura.md).

Estado: implementado en el firmware v2: la telemetría, los atributos compartidos y los atributos de cliente de las lecturas desde la etapa 3; los de las máquinas de estados y las protecciones, y el RPC `reset_protection`, desde la etapa 4; el RPC `reboot`, `sys_can_reinits`, `sys_reset_reason` y los eventos (`sys_event`), después de la etapa 5; los registros 50–55 al pasar a isla y la configuración de conexión a la red, después. La sección 8 lista los nombres del firmware v1, para la migración.

## 1. Convenciones

**Prefijo por fuente:**

| Prefijo | Fuente |
| --- | --- |
| `bms_` | BMS Pylontech, por CAN |
| `inv_` | Inversor, mediciones propias (lado AC y DC) |
| `grid_` | Inversor, mediciones del lado de la red |
| `env_` | Sensores del gabinete (DHT, alarma de gas) |
| `sys_` | Estado del propio ESP32 |
| `prot_` | Protecciones locales (sección 4 de arquitectura.md) |

**Sufijo por unidad:** `_v`, `_a`, `_kw`, `_kvar`, `_kva`, `_hz`, `_c`, `_pct`, `_ms`. Las keys sin sufijo son adimensionales (factor de potencia, códigos, booleanos, estados).

**Signos de potencia y corriente:**

| Keys | Positivo | Negativo |
| --- | --- | --- |
| `grid_p_kw` | Se importa de la red | Se exporta a la red |
| `inv_p_kw`, `inv_p_a_kw` a `inv_p_c_kw`, `inv_dc_p_kw`, `inv_dc_a` | El inversor entrega: descarga la batería | El inversor absorbe: carga la batería |
| `bms_current_a` | La batería se carga | La batería se descarga |

```
red ── grid_p_kw ──┬── inv_p_kw ── inversor ── batería
   (+ importa)      │  (+ entrega)               (bms_current_a: + carga)
                    │
                 cargador (consumo, no medido)
```

El inversor y el BMS informan así, salvo la red: el registro 192 es negativo cuando se importa, y el firmware le invierte el signo para publicarlo. Con esta convención, lo que consume el cargador es `grid_p_kw + inv_p_kw` (thingsboard.md, sección 4.3). Las corrientes de fase (`inv_i_*`, `grid_i_*`) son valores eficaces, siempre positivos.

Ejemplo medido en el banco, cargando la batería desde la red sin consumo en el sitio: `grid_p_kw` ≈ 9,0, `inv_p_kw` ≈ −8,9, `inv_dc_a` ≈ −25 A, `bms_current_a` ≈ +23 A.

**Opcional:** los campos marcados como opcionales no se envían por defecto. Se habilitan en el firmware si hacen falta para diagnóstico, y cuentan en el presupuesto de la sección 6.

## 2. Frecuencias

La lectura de los equipos y la publicación a ThingsBoard corren a frecuencias distintas e independientes:

| Lazo | Período | Qué hace |
| --- | --- | --- |
| Recepción BMS | continuo | Recibe los frames CAN a medida que llegan y actualiza el estado interno con hora de recepción |
| Control del inversor | 1 s | Lee el estado del inversor, escribe límites de corriente, setpoint y pasamanos BMS → registros 6000 |
| Sensores del gabinete | 3 s | Lee DHT y alarma de gas, evalúa protecciones y control térmico |
| Lectura de mediciones del inversor | igual al de telemetría | Lee los bloques AC, DC y red |
| **Telemetría** | `telemetry_period_ms` (15 s por defecto) | Publica las series de la sección 3 |
| Atributos de cliente | por cambio | Publica los estados de la sección 4 cuando cambian, y todos al conectar |
| Atributos compartidos | por cambio | ThingsBoard los envía cuando cambian; el ESP32 los pide todos al conectar |

## 3. Telemetría

Se publica un mensaje por grupo en cada período: BMS, inversor (incluye red) y gabinete.

### 3.1 BMS

| Key | Unidad | Fuente | Descripción | Opcional |
| --- | --- | --- | --- | --- |
| `bms_voltage_v` | V | CAN 0x4210 | Tensión del pack | |
| `bms_current_a` | A | CAN 0x4210 | Corriente del pack (positivo: carga; sección 1) | |
| `bms_soc_pct` | % | CAN 0x4210 | Estado de carga | |
| `bms_soh_pct` | % | CAN 0x4210 | Estado de salud | |
| `bms_cell_v_max` | V | CAN 0x4230 | Tensión de la celda más alta | |
| `bms_cell_v_min` | V | CAN 0x4230 | Tensión de la celda más baja | |
| `bms_temp_cell_max_c` | °C | CAN 0x4240 | Temperatura de la celda más caliente | |
| `bms_temp_cell_min_c` | °C | CAN 0x4240 | Temperatura de la celda más fría | |
| `bms_max_charge_a` | A | CAN 0x4220 | Corriente máxima de carga que permite el BMS | |
| `bms_max_discharge_a` | A | CAN 0x4220 | Corriente máxima de descarga que permite el BMS | |
| `bms_fault` | código | CAN 0x4250 | Byte de fallas | |
| `bms_alarm` | código | CAN 0x4250 | Palabra de alarmas | |
| `bms_protection` | código | CAN 0x4250 | Palabra de protecciones | |

No se transmiten la temperatura promedio (0x4210), la identificación de las celdas más caliente y más fría (0x4240) ni el estado de energía (0x4280): en este BMS no dan valores útiles.

### 3.2 Inversor

| Key | Unidad | Fuente | Descripción | Opcional |
| --- | --- | --- | --- | --- |
| `inv_fault` | 0/1 | Reg. 32, bit 0 | Falla del inversor | |
| `inv_alarm` | 0/1 | Reg. 32, bit 1 | Alarma del inversor | |
| `inv_p_kw` | kW | Reg. 122 | Potencia activa total del inversor (positivo: entrega; sección 1) | |
| `inv_pf` | | Reg. 125 | Factor de potencia total | |
| `inv_dc_p_kw` | kW | Reg. 141 | Potencia del lado DC (batería) | |
| `inv_freq_hz` | Hz | Reg. 100 | Frecuencia de salida | Sí |
| `inv_v_a`, `inv_v_b`, `inv_v_c` | V | Reg. 107–109 | Tensiones de fase | Sí |
| `inv_i_a`, `inv_i_b`, `inv_i_c` | A | Reg. 104–106 | Corrientes de fase | Sí |
| `inv_p_a_kw`, `inv_p_b_kw`, `inv_p_c_kw` | kW | Reg. 110–112 | Potencia activa por fase | Sí |
| `inv_q_kvar` | kvar | Reg. 123 | Potencia reactiva total | Sí |
| `inv_dc_v` | V | Reg. 142 | Tensión DC medida por el inversor | Sí |
| `inv_dc_a` | A | Reg. 143 | Corriente DC medida por el inversor | Sí |

### 3.3 Red

| Key | Unidad | Fuente | Descripción | Opcional |
| --- | --- | --- | --- | --- |
| `grid_freq_hz` | Hz | Reg. 170 | Frecuencia de red | |
| `grid_v_a`, `grid_v_b`, `grid_v_c` | V | Reg. 177–179 | Tensiones de fase de red | |
| `grid_i_a`, `grid_i_b`, `grid_i_c` | A | Reg. 174–176 | Corrientes de fase de red | |
| `grid_p_kw` | kW | Reg. 192, con el signo invertido | Potencia intercambiada con la red (positivo: importa; sección 1) | |

No hay mediciones del lado de la carga: los registros 200–214 son del protocolo V3, que no se usa.

### 3.4 Gabinete

| Key | Unidad | Fuente | Descripción | Opcional |
| --- | --- | --- | --- | --- |
| `env_temp_c` | °C | DHT | Temperatura ambiente del gabinete | |
| `env_hum_pct` | % | DHT | Humedad relativa | |

Solo se publican si la lectura es válida.

### 3.5 Límites aplicados al inversor

No son mediciones: son las corrientes máximas que el ESP32 decide y escribe en el inversor. Las calcula el resolvedor (estados.md, sección 3) en cada ciclo de control.

| Key | Unidad | Fuente | Descripción | Opcional |
| --- | --- | --- | --- | --- |
| `inv_charge_limit_a` | A | Reg. 764 | Corriente máxima de carga escrita en el inversor: `charge_current_a` (rampa de ThingsBoard, R5) saturada con `bms_max_charge_a`, o 0 si el BMS no es válido | |
| `inv_discharge_limit_a` | A | Reg. 763 | Corriente máxima de descarga escrita en el inversor: el mínimo entre `inv_max_discharge_a` y `bms_max_discharge_a`; 0 si el BMS no es válido o el SOC está en el mínimo; en isla, además, recortada a `safe_offgrid_kw` / `bms_voltage_v` | |

No confundir con los otros dos límites de descarga, que son entradas de este: `bms_max_discharge_a` es lo que el BMS permite, e `inv_max_discharge_a` es el tope configurado desde ThingsBoard. `inv_discharge_limit_a` es lo que la batería puede entregar de verdad en ese momento, y es lo que usa ThingsBoard para calcular cuánto puede consumir el cargador (thingsboard.md, R3). Lo mismo para la carga: `inv_charge_limit_a` muestra cuánto quedó de la corriente pedida por la rampa después de saturarla con el BMS.

Se publican mientras las salidas del control están vigentes, es decir, con la misma condición con que se escriben en el inversor (no más viejas que 3 s). Con el firmware compilado en modo de solo lectura (`INVERTER_READ_ONLY`) se publican igual: son los valores que se escribirían.

### 3.6 Eventos

Una key de texto, `sys_event`, que se publica sola, en un mensaje propio, cada vez que pasa algo. Es lo que mostraría el monitor serie, para verlo desde ThingsBoard sin conexión a la placa. ThingsBoard le pone la hora de llegada, en milisegundos; el ESP32 manda un evento por pasada del loop, así cada uno llega con su propia hora (dos con la misma hora son un solo dato, y el segundo pisa al primero). Sin conexión, los eventos esperan en una cola de 16 (si se llena, se descartan los más viejos y después sale `events: N lost (queue full)`), y uno que sale más de 30 s después de pasar lleva al final cuánto hace que pasó: `(hace 45 s)`, `(hace 5 min)`, `(hace 3 h)`. Con el reloj interno del ESP32: un reinicio vacía la cola.

| Evento | Cuándo |
| --- | --- |
| `boot: reset <causa>, fw <versión>` | Al arrancar; la causa es la de `sys_reset_reason` |
| `prot_temp_high on`, `prot_temp_critical on`, `prot_gas on`, `prot_soc_min on`, `prot_soc_min_offgrid on` (y `off`) | Una protección se activa o se libera (sección 4) |
| `bms data invalid on` / `off` | Se pierden o vuelven los datos del BMS |
| `dht not answering on` / `off`, `gas sensor not answering on` / `off` | Un sensor deja de contestar o vuelve |
| `can: no frames for 10 s, MCP2515 reconfigured, ready` | El firmware reconfiguró el controlador CAN (firmware.md, sección 7). Uno por cada silencio, aunque reintente cada 10 s |
| `inverter not answering` / `inverter answering` | El inversor deja de contestar por Modbus o vuelve |
| `inverter running` / `inverter stopped` | Cambia el bit de marcha del registro 32 |
| `inverter fault flag on` / `off`, `inverter alarm flag on` / `off` | Cambian los bits de falla o alarma del registro 32 |
| `inverter command: on (650)` / `off (651)` | Cambia la orden de encendido que escribe el firmware |
| `grid: on-grid`, `grid: island`, `grid: unknown` | Cambia el estado de la red (estados.md, máquina B) |
| `fans on` / `off` | El firmware prende o apaga los ventiladores del gabinete |
| `inverter 50=XXXX 51=XXXX 52=XXXX 53=XXXX 54=XXXX 55=XXXX: <causas>` | Al pasar a isla o activarse la marca de falla: los registros 50–55 en hex (tabla V2.0) y, al final, los nombres de los bits de falla de red del registro 52 que estén activos (por ejemplo `low grid voltage, LVRT fault`) |
| `param <key>: <antes> -> <después>`, `param rejected: ...` | Cambia un atributo compartido, o se rechaza (sección 5). Salvo `charge_current_a`, que lo recalcula la rampa R5 con cada mensaje del BMS: queda en la telemetría (`inv_charge_limit_a`) |
| `rpc <método>: <respuesta>` | Llega un RPC (sección 6) |
| `mqtt connection lost (state N)`, `mqtt reconnected after N s` | Se corta o vuelve la conexión con ThingsBoard |

Los estados de marcha, falla y alarma del inversor se comparan solo mientras el inversor contesta: al dejar de contestar sale solo `inverter not answering`. Son pocos por día, así que casi no suman al presupuesto (sección 7).

## 4. Atributos de cliente (ESP32 → ThingsBoard)

Se publican cuando cambian, y todos juntos al conectar.

| Key | Tipo | Descripción |
| --- | --- | --- |
| `off_grid` | bool | No hay red (reg. 52, bit 13); el sistema opera en isla |
| `sys_safe_mode` | bool | El ESP32 está aplicando `safe_ongrid_kw` porque perdió ThingsBoard o recién arrancó |
| `sys_thermal_state` | texto | `MONITOR` o `COOLING` |
| `sys_config_rejected` | texto | Último atributo compartido rechazado por estar fuera de rango o ser incoherente: key y valor recibido |
| `sys_reset_reason` | texto | Por qué arrancó el ESP32: `power_on` (alimentación), `brownout` (caída de tensión), `software` (`ESP.restart()`, RPC `reboot`), `task_watchdog` (el lazo se trabó más de 10 s), `panic` (error del programa), `external` (botón EN), u otras de ESP-IDF |
| `sys_can_reinits` | número | Veces que se reconfiguró el MCP2515 por falta de tramas desde el arranque (firmware.md, sección 7). Si sube con el BMS encendido, el controlador se está reseteando (por ejemplo, por caídas de la alimentación); con el BMS apagado sube cada 10 s |
| `bat_state` | texto | `OFFLINE`, `CARGANDO`, `DESCARGANDO` o `STANDBY` (estados.md, 2.5) |
| `bms_data_ok` | bool | El dato del BMS es válido y reciente |
| `inv_comm_ok` | bool | El inversor responde por Modbus |
| `env_sensor_ok` | bool | El DHT da lecturas válidas |
| `gas_sensor_ok` | bool | La alarma de gas responde |
| `prot_temp_high` | bool | Temperatura alta: ThingsBoard debe pedir al vehículo que baje la potencia |
| `prot_temp_critical` | bool | Apagado por temperatura crítica (con latch) |
| `prot_gas` | bool | Apagado por alarma de gas (con latch, rearme por RPC) |
| `prot_soc_min` | bool | Descarga bloqueada por SOC mínimo |
| `prot_soc_min_offgrid` | bool | Inversor apagado por SOC bajo en isla |
| `inv_shutdown` | bool | El ESP32 está manteniendo apagado el inversor por una protección |
| `inv_running` | bool | Reg. 32, bit 2 |
| `inv_grid_tied` | bool | Reg. 32, bit 3 |
| `inv_derating` | bool | Reg. 32, bit 5 (opcional) |
| `bms_charge_cutoff_v` | V | Tensión de corte de carga (CAN 0x4220) |
| `bms_discharge_cutoff_v` | V | Tensión de corte de descarga (CAN 0x4220) |
| `bms_charge_forbidden` | bool | CAN 0x4280, byte 0 |
| `bms_discharge_forbidden` | bool | CAN 0x4280, byte 1 |
| `inv_fw_version` | texto | Versiones de firmware del inversor (reg. 0–21), al arrancar |
| `inv_grid_reconnect_s` | s | Tiempo que la red tiene que estar estable antes de que el inversor se reconecte después de pasar a isla (reg. 786). Se lee una vez al arrancar, como las siguientes |
| `inv_island_detection` | bool | Detección de isla (anti-isla) habilitada (reg. 790) |
| `inv_fvrt` | bool | Tolerancia a huecos de tensión y frecuencia habilitada (reg. 791): sin ella, un hueco corto saca al inversor de la red |
| `inv_reconnect_v_max_pct`, `inv_reconnect_v_min_pct` | % | Ventana de tensión de red para reconectar, en % de la nominal (reg. 890–891) |
| `inv_reconnect_f_max_hz`, `inv_reconnect_f_min_hz` | Hz | Ventana de frecuencia para reconectar, como desvío de la nominal (reg. 892–893; el mínimo es negativo) |
| `sys_fw_version` | texto | Versión del firmware del ESP32, al arrancar |

## 5. Atributos compartidos (ThingsBoard → ESP32)

El ESP32 los pide todos al conectar y recibe los cambios. Todos se guardan en flash, para que un reinicio sin conexión arranque con la última configuración recibida.

**Validación.** Los rangos están fijos en el código del micro y no se pueden cambiar desde ThingsBoard: protegen contra errores de tipeo y contra un acceso indebido a la plataforma. También se validan las relaciones entre valores. Un valor fuera de rango o incoherente no se aplica, se mantiene el anterior y se reporta en `sys_config_rejected`. Los rangos son una propuesta inicial.

### 5.1 Operación

| Key | Unidad | Default | Rango | Descripción |
| --- | --- | --- | --- | --- |
| `grid_import_kw` | kW | = `safe_ongrid_kw` | 0–60 | Objetivo de potencia tomada de la red (reg. 353, con signo negativo). No es un tope: si el cargador consume menos, el excedente carga la batería. Valor de operación típico: 40 kW |
| `safe_ongrid_kw` | kW | 36 | 0–60 | Potencia segura con red. Es a la vez el objetivo de red del ESP32 sin conexión o al arrancar, y el tope del cargador cuando ThingsBoard pierde al ESP32 o EveMove pierde a ThingsBoard |
| `safe_offgrid_kw` | kW | 25 | 0–60 | Potencia segura del cargador en isla; define el límite local de descarga |
| `charge_current_a` | A | 25 | 0–150 | Corriente de carga pedida por ThingsBoard (rampa R5, con máximo `I_MAX`). El ESP32 la satura con `bms_max_charge_a`. El default de 25 A lo dio Sebastián: es el valor hasta que ThingsBoard mande el primero, y el máximo de la rampa |
| `inv_max_discharge_a` | A | 90 | 0–150 | Tope general de corriente de descarga |
| `bat_max_charge_kw` | kW | 50 | 5–60 | Límite de potencia de carga del bloque de batería (registro 6007). Valor de referencia del pack, *a confirmar con Sebastián*: el control se hace por corriente y este límite solo actúa como respaldo |
| `bat_max_discharge_kw` | kW | 50 | 5–60 | Ídem para descarga (registro 6008) |
| `soc_min_pct` | % | 10 | 5–30 | Piso de SOC de último recurso |
| `soc_min_offgrid_pct` | % | 15 | 10–50 | En isla, SOC por debajo del cual se apaga el inversor |

Deben cumplir `soc_min_pct < soc_min_offgrid_pct`.

### 5.2 Térmicos

| Key | Unidad | Default | Rango | Descripción |
| --- | --- | --- | --- | --- |
| `cool_on_c` | °C | 35 | 25–60 | Por encima, se encienden los ventiladores |
| `cool_off_c` | °C | 30 | 20–55 | Por debajo, se apagan los ventiladores |
| `cool_pot_c` | °C | 50 | 35–60 | Por encima, aviso de temperatura alta a ThingsBoard (`prot_temp_high`) |
| `cool_critical_c` | °C | 60 | 40–60 | Por encima, apagado del inversor con latch (`prot_temp_critical`) |

Se comparan contra el máximo entre la temperatura ambiente y la máxima de celda (sección 4.3 de arquitectura.md). Deben cumplir `cool_off_c < cool_on_c < cool_pot_c < cool_critical_c`. Los rangos son los límites que el firmware acepta desde ThingsBoard; un valor fuera de rango se rechaza. Los topes de `cool_pot_c` y `cool_critical_c` están en 60 °C por ahora, para que un valor puesto desde ThingsBoard no lleve la protección por encima de lo que probablemente aguantan las celdas (batería de auto, probablemente NMC: del orden de 55–60 °C en descarga). Defaults y rangos *a confirmar con Sebastián*. Sin heating por ahora, así que no hay umbrales de placas.

### 5.3 Tiempos

| Key | Unidad | Default | Rango | Descripción |
| --- | --- | --- | --- | --- |
| `telemetry_period_ms` | ms | 15000 | 10000–60000 | Período de publicación de telemetría. 15 s es el compromiso entre detalle y volumen de datos: no afecta el control, que corre cada 1 s en el ESP32 |
| `bms_timeout_ms` | ms | 5000 | 2000–8000 | Tiempo sin dato válido para `bms_data_ok = false` |
| `cloud_timeout_ms` | ms | 30000 | 10000–120000 | Tiempo sin ThingsBoard para entrar en modo seguro |
| `sensor_fail_count` | n | 3 | 1–10 | Lecturas fallidas seguidas para marcar un sensor como caído |
| `bat_idle_current_a` | A | 2 | 0,5–10 | Corriente por debajo de la cual la batería se considera en standby (estados.md, 2.5) |
| `offgrid_confirm_ms` | ms | 5000 | 1000–30000 | Tiempo con o sin red antes de cambiar de estado (estados.md, 2.2). *Propuesto; a confirmar con Sebastián* |

**Cómo se eligieron y qué relaciones se validan:**

- **`bms_timeout_ms` (5 s) < `inv_cfg_bms_timeout_s` (10 s).** El ESP32 detecta el BMS caído y pone las corrientes en 0 antes de que el inversor dispare su propia protección. El BMS manda datos varias veces por segundo, así que 5 s son varias tandas perdidas, no un frame suelto.
- **`cloud_timeout_ms` (30 s).** El ESP32 detecta el corte de MQTT en unos 20 s (keepalive de 15 s). Con 30 s, un corte breve no lo saca del modo normal, y entra en modo seguro bastante antes de que ThingsBoard detecte la inactividad (hasta 2 minutos, thingsboard.md R1). En ese intervalo el cargador sigue con el límite normal y la red ya está en 36 kW, así que la batería aporta la diferencia por poco tiempo.
- **`telemetry_period_ms` (máximo 60 s) y el `inactivityTimeout` de ThingsBoard (60 s).** ThingsBoard ve actividad cuando llega telemetría; si el período fuera más largo que el timeout de inactividad, marcaría al dispositivo como inactivo entre publicaciones. Por eso el rango del período se acota a 60 s, y debe cumplirse `inactivityTimeout ≥ 3 × telemetry_period_ms` (con el default de 20 s, exactamente 60 s).
- **`offgrid_confirm_ms` (5 s).** Filtra microcortes sin demorar demasiado la reacción en isla. El inversor pasa a isla solo; esta demora afecta solo a cuándo el ESP32 aplica el límite de descarga en isla y avisa a ThingsBoard.
- **`bat_idle_current_a` (2 A).** Por encima del error de medición y del consumo propio, pero bien por debajo de cualquier carga o descarga real.

### 5.4 Configuración del inversor

Se escriben al arrancar y cuando cambian.

| Key | Registro | Default | Descripción |
| --- | --- | --- | --- |
| `inv_cfg_three_phase_mode` | 341 | 1 | Modo de control trifásico |
| `inv_cfg_pv_switch` | 652 | 0 | Habilitación de PV |
| `inv_cfg_dcdc_switch` | 656 | 0 | Habilitación del DC/DC |
| `inv_cfg_leakage_detect` | 795 | 0 | Detección de fuga |
| `inv_cfg_anti_backflow` | 873 | 1 | Anti-reflujo hacia la red |
| `inv_cfg_grid_sched_mode` | 758 | 0 | Modo de despacho de red |
| `inv_cfg_ems_timeout_ms` | 331 | 30000 | Tiempo sin escrituras del EMS para que el inversor actúe solo (el registro va en 0,1 s: 300). Rango 10000–120000. Es más largo que lo que tarda el ESP32 en reiniciarse por el watchdog y volver a escribir, para que un reinicio no apague el inversor; si el ESP32 queda colgado de verdad, el inversor se apaga en 30 s |
| `inv_cfg_ems_timeout_action` | 339 | 1 | Acción al vencer el timeout de EMS: 0 standby, 1 apagado. Cualquiera de las dos corta la carga del vehículo |
| `inv_cfg_bms_timeout_s` | 324 | 10 | Tiempo sin datos en los registros 6000 para que el inversor deje de usar la batería |

Los valores por defecto de esta tabla replican lo que escribe el EMS original del fabricante, según las capturas Modbus. Además, el firmware escribe con valores fijos, sin parámetro, 329 = 1, 334 = 1 y 351 = 2, como el EMS original, y 655 = 0 (pase automático a isla). En el caso de 652 y 656, la tabla del protocolo dice que solo aceptan 1 (arrancar) o 2 (parar), pero el EMS escribe 0 en cada ciclo; se mantiene ese valor.

## 6. RPC (ThingsBoard → ESP32)

Comandos puntuales que necesitan confirmación. El ESP32 responde si se pudo ejecutar.

| Método | Parámetros | Descripción |
| --- | --- | --- |
| `reboot` | ninguno | Reinicia el ESP32. Responde `{"ok": true}` y reinicia 1 s después, para que la respuesta llegue. Mientras reinicia, el inversor mantiene lo último que recibió hasta su timeout de EMS (30 s) |
| `reset_protection` | `{"target": "thermal" \| "gas"}` | Rearma una protección con latch. Se rechaza si la condición sigue presente: para `thermal`, temperatura desconocida o no por debajo de `cool_pot_c`; para `gas`, detector sin respuesta o no en estado normal. Responde `{"ok": true\|false, "result": "reset" \| "condition still present" \| "protection not active" \| "unknown target"}` |

## 7. Presupuesto

Límite de ThingsBoard Cloud por dispositivo: 15.000 data points de telemetría por hora. La cuenta es: data points por hora = keys × 3600 / período en segundos.

| Configuración | Keys | Período 20 s | Período 15 s | Período 10 s |
| --- | --- | --- | --- | --- |
| Solo campos obligatorios | 30 | 5.400 | 7.200 | 10.800 |
| Con todos los opcionales | 43 | 7.740 | 10.320 | 15.480 (**pasa el límite**) |

Se publican 4 mensajes por período: unos 960 mensajes por hora a 15 s.

Regla: con todos los opcionales habilitados, el período no puede bajar de 10,4 s (solo con los obligatorios, de 7,2 s); conviene dejar margen sobre esos valores. El rango de `telemetry_period_ms` empieza en 10 s, así que **con los opcionales habilitados no hay que bajarlo de 11 s**. Los opcionales están deshabilitados por defecto (sección 1).

*A confirmar con Sebastián:* si los opcionales se habilitan desde esta etapa. Con el período por defecto de 15 s y todos los opcionales quedan 10.320 data points por hora, dentro del límite. Los atributos de cliente no cuentan como telemetría, pero sí como mensajes, y se publican solo cuando cambian.

**Pendiente: ritmo rápido solo para lo que usan las reglas.** Hoy todas las keys salen cada `telemetry_period_ms` (unos 7.200 data points por hora a 15 s, lo que se ve en ThingsBoard). Pero lo único que acciona en ThingsBoard son las reglas; el control térmico, las protecciones y los límites del inversor los resuelve el ESP32 con sus propias lecturas, y ThingsBoard solo le pasa los umbrales. El resto de la telemetría es monitoreo y puede ir más lento. Propuesta, para hacer junto con el próximo reflasheo (es un cambio de firmware):

- **Rápido, cada `telemetry_period_ms`:** lo que leen los campos calculados.
  - `grid_p_kw` e `inv_p_kw`: la potencia del cargador, la energía por tramo y el arranque escalonado. La energía por tramo necesita que las dos lleguen en el mismo mensaje, con la misma marca de tiempo.
  - `inv_discharge_limit_a` y `bms_voltage_v`: la batería que cuenta R3 (*Batería ofrecida*).
  - `bms_cell_v_max` y `bms_soc_pct`: la rampa de carga (R5), que también es control.
  - `inv_fault`, `inv_alarm`, `bms_fault`, `bms_alarm` y `bms_protection`: las alarmas (R7). Cambian poco; otra opción es mandarlas solo cuando cambian.
- **Lento, un período aparte (por ejemplo 60 s):** todo lo demás. Tensiones, corrientes y frecuencia de red; factor de potencia y potencia DC del inversor; corriente, SOH, celda mínima, temperaturas y corrientes máximas del BMS; límite de carga aplicado; temperatura y humedad del gabinete.

Con ese reparto, los opcionales (sección 3) pueden pasar a ser fijos en el grupo lento: 11 keys rápidas a 15 s son 2.640 data points por hora, y las otras 32 (las 19 obligatorias que quedan más las 13 opcionales) a 60 s son 1.920, unos 4.600 en total contra los 7.200 de hoy. Para analizar un corte alcanza: la transición a isla y la vuelta quedan en los eventos con su hora exacta.

## 8. Migración desde el firmware actual

### 8.1 Keys de telemetría que cambian de nombre

| Actual | Nueva |
| --- | --- |
| `cell_voltage_max_v`, `cell_voltage_min_v` | `bms_cell_v_max`, `bms_cell_v_min` |
| `temp_cell_max_c`, `temp_cell_min_c` | `bms_temp_cell_max_c`, `bms_temp_cell_min_c` |
| `max_charge_a`, `max_discharge_a` | `bms_max_charge_a`, `bms_max_discharge_a` |
| `fault`, `alarm`, `protection` (BMS) | `bms_fault`, `bms_alarm`, `bms_protection` |
| `fault`, `alarm` (inversor) | `inv_fault`, `inv_alarm` |
| `p_inv_kw`, `pf_total` | `inv_p_kw`, `inv_pf` |
| `dc_p_kw`, `dc_v`, `dc_i` | `inv_dc_p_kw`, `inv_dc_v`, `inv_dc_a` |
| `freq_hz`, `v_a`, `i_a` | `inv_freq_hz`, `inv_v_a`, `inv_i_a` |
| `temp_amb`, `hum_amb` | `env_temp_c`, `env_hum_pct` |

### 8.2 Keys que pasan de telemetría a atributo de cliente

`running`, `grid_tied`, `charge_cutoff_v`, `discharge_cutoff_v`, `sleep`, `charging`, `discharging` (los tres últimos se reemplazan por `bat_state`).

### 8.3 Keys que se eliminan

- Telemetría: `voltaje_6000`, `current_6001`, `bms_temperature_6002`, `battery_soc_6003`, `battery_soh_6004`, `capacity_6020`, `power_6022` (son el eco de lo que el ESP32 escribe en el inversor), `balace_charge_request`, `bms_temp_avg_c`, `battery_cell_temp_num_max`, `battery_cell_temp_num_min`.
- Atributos de cliente: `grid_ok` (reemplazado por `off_grid`), `power_off` (reemplazado por `inv_shutdown`), `reducir_pot_temp` (reemplazado por `prot_temp_high`).
- Atributos compartidos: `set_power`, `dc_max_chg_current`, `power_on_value`, `off_grid_ack`, `vehiculo_conectado`, `verify_init_ms`, `disable_auto_offgrid`, `save_params`, `listen_bms_ms`, `poll_modbus_ms`, `poll_gas_alarm_ms`, `heat_enter_c`, `heat_exit_c`, `plate_max_c`, `plate_min_c` (sin heating por ahora). `V1`, `V2`, `I_MAX` e `I_MIN` pasan a la cadena de reglas de ThingsBoard, que calcula `charge_current_a`.
- Atributos compartidos que cambian de nombre: `dc_max_dischg_current` → `inv_max_discharge_a`; `three_phase_ctrl_mode_value`, `pv_switch_value`, `dcdc_switch_value`, `leakage_detect_value`, `anti_backflow_value`, `grid_sched_mode_value` → `inv_cfg_*`.

### 8.4 Dashboards

Se rehacen contra esta lista. Las keys que usan hoy y que no existen en el firmware (`bms_status`, `bms_temperature_c`, `off_grid`, `p_in`, `standby`, `load_p_k`, `load_p_kw`) quedan cubiertas así: `bms_status` se reemplaza por el atributo de cliente `bat_state`, `off_grid` es un atributo de cliente, `bms_temperature_c` se reemplaza por `bms_temp_cell_max_c` y `bms_temp_cell_min_c`, `standby` se cubre con `bat_state`, y `p_in`, `load_p_k` y `load_p_kw` no tienen equivalente (no se usa el protocolo V3, que es el que tiene las mediciones de la carga).
