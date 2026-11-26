# Contrato de datos con ThingsBoard

Lista única de lo que el ESP32 envía a ThingsBoard y de lo que recibe. El firmware, los dashboards y las cadenas de reglas se construyen contra esta lista. Complementa la sección 6 de [arquitectura.md](arquitectura.md).

Estado: **propuesta**. El firmware todavía no la implementa; los nombres actuales del código se listan al final para la migración.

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

**Opcional:** los campos marcados como opcionales no se envían por defecto. Se habilitan en el firmware si hacen falta para diagnóstico, y cuentan en el presupuesto de la sección 6.

## 2. Frecuencias

La lectura de los equipos y la publicación a ThingsBoard corren a frecuencias distintas e independientes:

| Lazo | Período | Qué hace |
| --- | --- | --- |
| Recepción BMS | continuo | Recibe los frames CAN a medida que llegan y actualiza el estado interno con hora de recepción |
| Control del inversor | 1 s | Lee el estado del inversor, escribe límites de corriente, setpoint y pasamanos BMS → registros 6000 |
| Sensores del gabinete | 3 s | Lee DHT y alarma de gas, evalúa protecciones y control térmico |
| Lectura de mediciones del inversor | igual al de telemetría | Lee los bloques AC, DC y red |
| **Telemetría** | `telemetry_period_ms` (20 s por defecto) | Publica las series de la sección 3 |
| Atributos de cliente | por cambio | Publica los estados de la sección 4 cuando cambian, y todos al conectar |
| Atributos compartidos | por cambio | ThingsBoard los envía cuando cambian; el ESP32 los pide todos al conectar |

## 3. Telemetría

Se publica un mensaje por grupo en cada período: BMS, inversor (incluye red) y gabinete.

### 3.1 BMS

| Key | Unidad | Fuente | Descripción | Opcional |
| --- | --- | --- | --- | --- |
| `bms_voltage_v` | V | CAN 0x4210 | Tensión del pack | |
| `bms_current_a` | A | CAN 0x4210 | Corriente del pack (convención de signo *a discutir*) | |
| `bms_soc_pct` | % | CAN 0x4210 | Estado de carga | |
| `bms_soh_pct` | % | CAN 0x4210 | Estado de salud | |
| `bms_temp_avg_c` | °C | CAN 0x4210 | Temperatura promedio | |
| `bms_cell_v_max` | V | CAN 0x4230 | Tensión de la celda más alta | |
| `bms_cell_v_min` | V | CAN 0x4230 | Tensión de la celda más baja | |
| `bms_temp_cell_max_c` | °C | CAN 0x4240 | Temperatura de la celda más caliente | |
| `bms_temp_cell_min_c` | °C | CAN 0x4240 | Temperatura de la celda más fría | |
| `bms_max_charge_a` | A | CAN 0x4220 | Corriente máxima de carga que permite el BMS | |
| `bms_max_discharge_a` | A | CAN 0x4220 | Corriente máxima de descarga que permite el BMS | |
| `bms_fault` | código | CAN 0x4250 | Byte de fallas | |
| `bms_alarm` | código | CAN 0x4250 | Palabra de alarmas | |
| `bms_protection` | código | CAN 0x4250 | Palabra de protecciones | |
| `bms_temp_cell_max_id` | número | CAN 0x4240 | Celda más caliente | Sí |
| `bms_temp_cell_min_id` | número | CAN 0x4240 | Celda más fría | Sí |
| `bms_soe_pct` | % | CAN 0x4280 | Estado de energía | Sí |

### 3.2 Inversor

| Key | Unidad | Fuente | Descripción | Opcional |
| --- | --- | --- | --- | --- |
| `inv_fault` | 0/1 | Reg. 32, bit 0 | Falla del inversor | |
| `inv_alarm` | 0/1 | Reg. 32, bit 1 | Alarma del inversor | |
| `inv_p_kw` | kW | Reg. 122 | Potencia activa total del inversor | |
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
| `grid_p_kw` | kW | Reg. 192 | Potencia intercambiada con la red | |

No hay mediciones del lado de la carga: los registros 200–214 son del protocolo V3, que no se usa.

### 3.4 Gabinete

| Key | Unidad | Fuente | Descripción | Opcional |
| --- | --- | --- | --- | --- |
| `env_temp_c` | °C | DHT | Temperatura ambiente del gabinete | |
| `env_hum_pct` | % | DHT | Humedad relativa | |

Solo se publican si la lectura es válida.

## 4. Atributos de cliente (ESP32 → ThingsBoard)

Se publican cuando cambian, y todos juntos al conectar.

| Key | Tipo | Descripción |
| --- | --- | --- |
| `off_grid` | bool | No hay red (reg. 52, bit 13); el sistema opera en isla |
| `sys_safe_mode` | bool | El ESP32 está aplicando `safe_limit_power` porque perdió ThingsBoard o recién arrancó |
| `sys_thermal_state` | texto | `MONITOR`, `HEATING` o `COOLING` |
| `bms_status` | texto | `sleep`, `charge`, `discharge` o `idle` (CAN 0x4250) |
| `bms_data_ok` | bool | El dato del BMS es válido y reciente |
| `inv_comm_ok` | bool | El inversor responde por Modbus |
| `env_sensor_ok` | bool | El DHT da lecturas válidas |
| `gas_sensor_ok` | bool | La alarma de gas responde |
| `prot_temp_high` | bool | Temperatura alta: ThingsBoard debe pedir al vehículo que baje la potencia |
| `prot_temp_critical` | bool | Apagado por temperatura crítica (con latch) |
| `prot_gas` | *a definir* | Estado de la protección por gas |
| `prot_soc_min` | bool | Descarga bloqueada por SOC mínimo |
| `inv_shutdown` | bool | El ESP32 está manteniendo apagado el inversor por una protección |
| `inv_running` | bool | Reg. 32, bit 2 |
| `inv_grid_tied` | bool | Reg. 32, bit 3 |
| `inv_derating` | bool | Reg. 32, bit 5 (opcional) |
| `bms_charge_cutoff_v` | V | Tensión de corte de carga (CAN 0x4220) |
| `bms_discharge_cutoff_v` | V | Tensión de corte de descarga (CAN 0x4220) |
| `bms_charge_forbidden` | bool | CAN 0x4280, byte 0 |
| `bms_discharge_forbidden` | bool | CAN 0x4280, byte 1 |
| `inv_fw_version` | texto | Versiones de firmware del inversor (reg. 0–21), al arrancar |
| `sys_fw_version` | texto | Versión del firmware del ESP32, al arrancar |

## 5. Atributos compartidos (ThingsBoard → ESP32)

El ESP32 los pide todos al conectar y recibe los cambios. Todos se guardan en flash, para que un reinicio sin conexión arranque con la última configuración recibida. Un valor fuera de rango se rechaza y se mantiene el anterior.

Los rangos son una propuesta inicial.

### 5.1 Operación

| Key | Unidad | Default | Rango | Descripción |
| --- | --- | --- | --- | --- |
| `limit_power` | kW | = `safe_limit_power` | 0–60 | Potencia máxima tomada de la red (reg. 353, con signo negativo) |
| `safe_limit_power` | kW | 40 | 0–60 | Potencia segura con red, usada sin conexión y al arrancar |
| `safe_limit_power_offgrid` | kW | *a definir con Sebastián* (≈ 20) | 0–60 | Potencia segura del cargador en isla; define el límite local de descarga |
| `charge_current_a` | A | 10 | 0–150 | Corriente de carga pedida por ThingsBoard. El ESP32 la satura con `bms_max_charge_a` |
| `inv_max_discharge_a` | A | 90 | 0–150 | Tope general de corriente de descarga |
| `soc_min_pct` | % | *a definir* | 5–30 | Piso de SOC de último recurso |

### 5.2 Térmicos

| Key | Unidad | Default | Descripción |
| --- | --- | --- | --- |
| `cool_on_c` | °C | 35 | Enciende ventiladores |
| `cool_off_c` | °C | 30 | Apaga ventiladores |
| `cool_pot_c` | °C | 50 | Temperatura alta (`prot_temp_high`) |
| `cool_critical_c` | °C | 60 | Temperatura crítica (`prot_temp_critical`) |
| `heat_enter_c` | °C | 10 | Entra en heating |
| `heat_exit_c` | °C | 20 | Sale de heating |
| `plate_max_c` | °C | 45 | Apaga placas |
| `plate_min_c` | °C | 30 | Vuelve a prender placas |

Deben cumplir `cool_off_c < cool_on_c < cool_pot_c < cool_critical_c` y `heat_enter_c < heat_exit_c`, `plate_min_c < plate_max_c`. Rangos *a definir*. Sujeto a la estrategia térmica (sección 4.3 de arquitectura.md).

### 5.3 Tiempos

| Key | Unidad | Default | Rango | Descripción |
| --- | --- | --- | --- | --- |
| `telemetry_period_ms` | ms | 20000 | 10000–300000 | Período de publicación de telemetría |
| `bms_timeout_ms` | ms | *a definir* | | Tiempo sin dato válido para `bms_data_ok = false` |
| `cloud_timeout_ms` | ms | *a definir* | | Tiempo sin ThingsBoard para entrar en modo seguro |
| `sensor_fail_count` | n | *a definir* | | Lecturas fallidas seguidas para marcar un sensor como caído |
| `thermal_rearm_ms` | ms | *a definir* | | Tiempo mínimo antes de rearmar el apagado crítico |
| `offgrid_confirm_ms` | ms | *a definir con Sebastián* | | Tiempo con o sin red antes de cambiar de estado (estados.md, 2.2) |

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
| `inv_cfg_ems_timeout_ms` | 331 | *a definir* | Tiempo sin escrituras del EMS para que el inversor actúe solo (el registro va en 0,1 s) |
| `inv_cfg_ems_timeout_action` | 339 | 1 | Acción al vencer el timeout de EMS: 0 standby, 1 apagado. Cualquiera de las dos corta la carga del vehículo |
| `inv_cfg_bms_timeout_s` | 324 | 10 | Tiempo sin datos en los registros 6000 para que el inversor deje de usar la batería |

## 6. RPC (ThingsBoard → ESP32)

Comandos puntuales que necesitan confirmación. El ESP32 responde si se pudo ejecutar.

| Método | Parámetros | Descripción |
| --- | --- | --- |
| `reset_protection` | `{"target": "thermal" \| "gas"}` | Rearma una protección con latch. Se rechaza si la condición sigue activa |

## 7. Presupuesto

Límite de ThingsBoard Cloud por dispositivo: 15.000 data points de telemetría por hora. La cuenta es: data points por hora = keys × 3600 / período en segundos.

| Configuración | Keys | Período 20 s | Período 10 s |
| --- | --- | --- | --- |
| Solo campos obligatorios | 29 | 5.220 | 10.440 |
| Con todos los opcionales | 45 | 8.100 | 16.200 (supera el límite) |

Se publican 3 mensajes por período: unos 540 mensajes por hora a 20 s.

Regla: con todos los opcionales habilitados, el período no puede bajar de 10,8 s (solo con los obligatorios, de 7 s); conviene dejar margen sobre esos valores. Los atributos de cliente no cuentan como telemetría, pero sí como mensajes, y se publican solo cuando cambian.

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

`running`, `grid_tied`, `charge_cutoff_v`, `discharge_cutoff_v`, `sleep`, `charging`, `discharging` (los tres últimos se reúnen en `bms_status`).

### 8.3 Keys que se eliminan

- Telemetría: `voltaje_6000`, `current_6001`, `bms_temperature_6002`, `battery_soc_6003`, `battery_soh_6004`, `capacity_6020`, `power_6022` (son el eco de lo que el ESP32 escribe en el inversor), `balace_charge_request`.
- Atributos de cliente: `grid_ok` (reemplazado por `off_grid`), `power_off` (reemplazado por `inv_shutdown`), `reducir_pot_temp` (reemplazado por `prot_temp_high`).
- Atributos compartidos: `set_power`, `dc_max_chg_current`, `power_on_value`, `off_grid_ack`, `vehiculo_conectado`, `verify_init_ms`, `disable_auto_offgrid`, `save_params`, `listen_bms_ms`, `poll_modbus_ms`, `poll_gas_alarm_ms`. `V1`, `V2`, `I_MAX` e `I_MIN` pasan a la cadena de reglas de ThingsBoard, que calcula `charge_current_a`.
- Atributos compartidos que cambian de nombre: `dc_max_dischg_current` → `inv_max_discharge_a`; `three_phase_ctrl_mode_value`, `pv_switch_value`, `dcdc_switch_value`, `leakage_detect_value`, `anti_backflow_value`, `grid_sched_mode_value` → `inv_cfg_*`.

### 8.4 Dashboards

Se rehacen contra esta lista. Las keys que usan hoy y que no existen en el firmware (`bms_status`, `bms_temperature_c`, `off_grid`, `p_in`, `standby`, `load_p_k`, `load_p_kw`) quedan cubiertas así: `bms_status` y `off_grid` son atributos de cliente, `bms_temperature_c` es `bms_temp_avg_c`, `standby` se descarta, y `p_in`, `load_p_k` y `load_p_kw` no tienen equivalente (no se usa el protocolo V3, que es el que tiene las mediciones de la carga).
