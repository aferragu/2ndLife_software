# Arquitectura del sistema 2ndLife

Documento vivo. Cada sección registra decisiones tomadas; lo marcado como *a definir*, *a discutir* o *a verificar* sigue abierto. La organización del firmware y el plan de implementación están en [firmware.md](firmware.md).

## 1. Contexto y actores

La batería (módulos Pylontech HV de segunda vida, con su BMS) se conecta a un inversor híbrido SinoSoar. El inversor toma potencia de la red y alimenta un cargador de vehículos eléctricos de EveMove. La batería **apoya a la red** para alimentar al cargador, pero no la sustituye: entra en segundo lugar. Ante la duda se prioriza cuidar la batería sobre maximizar la potencia de carga del vehículo.

Un ESP32 hace de gateway local: lee el BMS por CAN, lee y escribe el inversor por Modbus RTU, maneja sensores y relés del gabinete, y se comunica con ThingsBoard por MQTT. ThingsBoard aloja la lógica de operación y, mediante una cadena de reglas, le indica al backend de EveMove cuánta potencia puede consumir el cargador.

```mermaid
flowchart LR
    RED[Red eléctrica] --- INV[Inversor SinoSoar]
    BAT[Batería + BMS Pylontech] --- INV
    INV --- EVSE[Cargador EveMove]

    BAT -- CAN --> ESP[ESP32 gateway]
    ESP -- Modbus RTU --> INV
    SENS[DHT, alarma de gas, relés] --- ESP

    ESP -- MQTT --> TB[ThingsBoard]
    TB -- cadena de reglas --> EM[Backend EveMove]
    EM --> EVSE
```

## 2. División de responsabilidades

**Criterio:** en el ESP32 va lo que tiene que funcionar sin internet o reaccionar en segundos, y la saturación de cualquier comando contra los límites físicos. En ThingsBoard va la estrategia y todo lo que pueda cambiar seguido.

| Función | Dónde | Notas |
| --- | --- | --- |
| Estrategia de operación: potencia tomada de la red (`grid_import_kw`) | ThingsBoard | Típicamente 40 kW |
| Corriente de carga de la batería (rampa por tensión de celda, ex-CCCV) | ThingsBoard | El ESP32 satura al máximo que permite el BMS |
| Potencia permitida al cargador | ThingsBoard → EveMove | Cadena de reglas existente |
| Pasamanos BMS → inversor (registros 6000) | ESP32 | El inversor exige el dato cada pocos segundos |
| Saturación de comandos contra límites del BMS | ESP32 | Nunca se escribe más corriente que la que informa el BMS |
| Detección de falta de red y pase a isla | ESP32 | Autónomo; se reporta con el atributo `off_grid` |
| Protecciones (térmica, gas, dato del BMS inválido) | ESP32 | Prioridad sobre cualquier comando de la nube (sección 4) |
| Control de ventiladores | ESP32 | Umbrales configurables desde ThingsBoard. Las placas calefactoras no se usan por ahora (sección 4.3) |
| Modo seguro ante pérdida de ThingsBoard | ESP32 + ThingsBoard | Ver sección 3.2 |
| Histórico, dashboards, alarmas a operadores | ThingsBoard | |

## 3. Decisiones

### 3.1 `grid_import_kw`: potencia tomada de la red

`grid_import_kw` fija cuánta potencia toma el inversor de la red; el ESP32 lo escribe en el registro 353 con signo negativo (negativo = importar de la red, verificado en el equipo). Si el cargador consume más que `grid_import_kw`, la diferencia la aporta la batería; si consume menos, el excedente carga la batería.

El valor lo define ThingsBoard; el valor de operación típico es 40 kW. Al encender, el ESP32 arranca con la **potencia segura** (sección 3.2), porque hasta que ThingsBoard responde también está en lazo abierto, y la reemplaza con el valor que lee de ThingsBoard en la primera pasada. Arrancar con un valor bajo sería peligroso: si el ESP32 se reinicia con un vehículo cargando, la demanda caería sobre la batería.

### 3.2 Modo seguro ante pérdida de ThingsBoard

Sin conexión, el ESP32 no sabe cuánto consume el cargador ni puede coordinar con EveMove: está en lazo abierto. La regla es que **el vehículo se alimente de la red, no de la batería**:

- **ThingsBoard** detecta que el ESP32 dejó de reportar (por `lastActivityTime` del dispositivo) y le pide a EveMove que el cargador no consuma más que la potencia segura.
- **El ESP32** asume que eso va a ocurrir y fija `grid_import_kw` en la misma potencia segura, para que todo lo que consuma el vehículo venga de la red.
- Al reconectarse, el ESP32 vuelve a leer los atributos y ThingsBoard retoma el control.

**No** se pasa `grid_import_kw` a 0 al perder la conexión: con un vehículo cargando, toda la demanda caería sobre la batería y dispararía alguna protección.

Esta potencia segura aplica cuando hay red (para el caso sin red, ver sección 3.4). Tiene que ser la misma en los dos lados. Se define como atributo compartido `safe_ongrid_kw`: ThingsBoard la usa en la regla que le habla a EveMove, y el ESP32 la guarda en flash al recibirla, para tenerla disponible aunque arranque sin conexión. Valor: **36 kW**, que es también el default del firmware y el mismo que `grid_import_kw`. La red banca 40 kW, pero el límite del cargador es la potencia que se le ofrece al auto, y el consumo real puede quedar 2–3 kW por encima: limitado a 40 kW, consume 41–43 kW. Al perder la conexión, ThingsBoard le pide a EveMove que el cargador no supere esos 36 kW. EveMove usa un valor fijo propio cuando no puede leer el proxy (hoy 37 kW; se le pidió que lo baje a 36).

### 3.3 Corriente de carga de la batería

La rampa de corriente en función de la tensión de celda (parámetros `V1`, `V2`, `I_MAX`, `I_MIN`) se mueve a ThingsBoard. ThingsBoard envía la corriente de carga deseada y el ESP32 escribe en el inversor el mínimo entre ese valor y la corriente máxima de carga que informa el BMS.

### 3.4 Modo isla

La falta de red la detecta el ESP32 (registro 52, bit 13) y el pase a isla ocurre sin intervención de ThingsBoard. El ESP32 lo reporta con el atributo de cliente `off_grid`. En isla, la batería es la única fuente: la protección de la batería (límites de descarga, reserva de SOC) tiene prioridad sobre la potencia del cargador.

Sin red, toda la potencia del cargador sale de la batería, así que el valor seguro es otro: **`safe_offgrid_kw`**, atributo compartido, con valor **25 kW**. Cuando el sistema está en isla, ThingsBoard le pide a EveMove que el cargador no consuma más que ese valor. Se confía en que el cargador baje a tiempo; el comportamiento real hay que verificarlo en el equipo.

**SOC bajo en isla.** Cuando en isla el SOC baja de `soc_min_offgrid_pct` (**15 %**), la batería ya no alcanza para sostener otra carga. El ESP32 apaga el inversor (651) de forma limpia: como el cargador no tiene bypass, se queda sin alimentación, EveMove detecta el cargador apagado y lo saca de la app para que no lleguen más vehículos. Al volver la red, el inversor se enciende de nuevo. Este umbral es más alto que el piso general de 10 % (sección 4.2) para dejar margen.

La transición no es instantánea: al salir de la red, el inversor tiene que pasar a generar su propia referencia de tensión y frecuencia, y eso tarda. Durante ese tiempo el cargador puede quedarse sin alimentación y cortar la sesión de carga. Se acepta como comportamiento esperado.

Es habitual que el corte de red también corte internet. En ese caso ThingsBoard deja de ver al ESP32 y aplica la regla de inactividad de la sección 3.2. El detalle de cómo se protege la batería en isla sin conexión queda para la sección 4.

**A verificar en el equipo:** si el cargador reduce su consumo a tiempo al pasar a isla, y qué hace el inversor si el cargador pide más de lo que permite la batería (si limita o si se dispara).

**Corte de red e internet a la vez (decidido: se acepta).** El ESP32 probablemente no llegue a publicar `off_grid`. El último estado que ve ThingsBoard es "con red", y la regla de inactividad pide `safe_ongrid_kw` en lugar de `safe_offgrid_kw`. Se acepta porque el cargador comparte internet con el ESP32 y en ese caso EveMove tampoco le llega. El límite local de descarga en isla (sección 4.2) protege la batería igual (thingsboard.md, R1).

## 4. Capa de seguridad local

Protecciones que el ESP32 ejecuta por su cuenta, sin esperar a ThingsBoard. Las estrategias de operación (cuánto cargar, cuánto pedirle al vehículo) quedan en ThingsBoard; acá solo va lo que tiene que actuar aunque no haya conexión.

### 4.1 Principios

1. **La protección manda sobre la nube.** El ESP32 escribe en el inversor el mínimo entre lo que pide ThingsBoard y lo que permiten las protecciones activas. Un apagado por protección no se revierte con un comando de la nube.
2. **Todo dato tiene vencimiento.** Cada fuente (BMS, DHT, inversor, alarma de gas) lleva la hora de su última lectura válida. Un dato viejo cuenta como inválido, y un dato inválido no se usa para decidir ni se le escribe al inversor.
3. **Se dispara rápido y se rearma con histéresis.** Ninguna protección se libera apenas la variable vuelve a cruzar el umbral. Las graves se rearman solo a mano.
4. **Todo se reporta por cambio.** Cada protección tiene un atributo de cliente que se publica cuando cambia de estado.
5. **Umbrales configurables, con rangos fijos en el firmware.** Los umbrales y tiempos son atributos compartidos de ThingsBoard, con un valor por defecto en el firmware. Cada uno tiene un rango válido **fijado en el código del micro**, que no se puede cambiar desde ThingsBoard: protege contra errores de tipeo y contra un acceso indebido a la plataforma. También se validan las relaciones entre valores (por ejemplo, que el umbral de apagado de ventiladores sea menor que el de encendido). Un valor rechazado no se aplica, se mantiene el anterior y se reporta con el atributo `sys_config_rejected`. El detalle va en [telemetria.md](telemetria.md).

### 4.2 Condiciones

| Condición | Dispara | Acción local | Rearme |
| --- | --- | --- | --- |
| Temperatura alta | Ver 4.3 | Ventiladores ON y aviso a ThingsBoard (`prot_temp_high`). ThingsBoard le pide al vehículo que baje la potencia; el ESP32 no limita corriente | Por debajo del umbral de apagado de ventiladores |
| Temperatura crítica | Ver 4.3 | Apagar el inversor (registro 651) con latch, ventiladores ON | Manual, por RPC, y solo con la temperatura por debajo del umbral de temperatura alta. Es una falla, no una condición de operación: alguien tiene que mirar antes de volver a encender |
| Gas | La alarma de gas informa nivel 1 o 2 (los niveles se configuran en el propio detector) | **v1:** apagar el inversor (651) y prender los ventiladores inmediatamente, con latch. Ver nota | Manual, por RPC, y solo con el detector respondiendo en estado normal |
| Sensor de gas sin respuesta | 3 lecturas fallidas seguidas | Reportar falla del sensor y seguir: la lectura nunca bloquea el resto del sistema | Automático |
| BMS inválido | Sin frames completos durante más de `bms_timeout_ms` (5 s), o sin dato desde el arranque | Corrientes de carga y descarga a 0 (registros 763, 764, 6005 y 6006): la batería no entrega y el cargador se alimenta de la red | Automático, al volver un dato válido |
| DHT caído | 3 lecturas inválidas seguidas | Controlar solo con la temperatura de celda, ventiladores ON preventivo, reportar | Automático |
| Sin ThingsBoard | MQTT caído durante más de `cloud_timeout_ms` (30 s) | `grid_import_kw = safe_ongrid_kw` (3.2) | Al reconectar y releer atributos |
| Isla | Registro 52, bit 13 = 0 | Límite local de descarga en el registro 763: `safe_offgrid_kw / V_pack`. Protege la batería aunque el cargador no baje a tiempo y aunque no haya internet | Al volver la red |
| SOC bajo en isla | En isla, SOC por debajo de `soc_min_offgrid_pct` (15 %) | Apagar el inversor (651): el cargador se apaga y EveMove lo saca de la app (3.4) | Al volver la red |
| SOC mínimo | SOC por debajo de `soc_min_pct` (10 %) | Descarga a 0 | Por encima de `soc_min_pct` + 5 puntos (15 %). La histéresis evita que la descarga se corte y se libere repetidamente alrededor del 10 %. Los 5 puntos están prácticamente decididos; *a confirmar con Sebastián* |
| Sin comunicación con el inversor | `sensor_fail_count` (3) fallas de lectura seguidas | Reportar `inv_comm_ok = false`, separado de `off_grid` | Automático |

**Gas (v1, a verificar).** La versión inicial es simple: apagar el inversor y prender los ventiladores de inmediato. Queda por verificar el riesgo de chispa: los propios ventiladores y los relés que los encienden pueden ser fuente de ignición si hay gas en el gabinete. Alternativas para una versión posterior: ventiladores aptos para atmósfera explosiva o con el relé fuera del gabinete, ventiladores siempre en marcha a baja velocidad (con gas, subir la velocidad en lugar de arrancar un motor), y una secuencia de apagado que abra los contactores sin corriente (apagado del inversor, esperar corriente cercana a 0 y recién entonces mandar el BMS a sleep).

**SOC mínimo.** Es un piso de último recurso: 10 %, configurable. En operación normal no se alcanza, porque la lógica de carga de ThingsBoard mantiene la batería por encima de, por ejemplo, 20 %.

### 4.3 Estrategia térmica

**Decisión:** el control térmico solo enfría. Entra en cooling con el **máximo entre la temperatura ambiente y la temperatura máxima de celda que informa el BMS**, y no hay heating por ahora: en el sitio no hay riesgo de frío. Si alguna vez hiciera frío, el propio BMS reduce su corriente máxima de carga, y el ESP32 ya satura con ese valor.

Es la estrategia de `cooling_control.cpp` (de Seba, hoy solo en `test_seba`). Con dos estados, MONITOR y COOLING, y estos umbrales:

- Ventiladores ON por encima de `cool_on_c` y OFF por debajo de `cool_off_c`.
- Temperatura alta por encima de `cool_pot_c`: aviso a ThingsBoard.
- Temperatura crítica por encima de `cool_critical_c`: apagado del inversor con latch.

Al implementarla hay que corregir problemas que hoy tienen las dos versiones del código:

- El apagado crítico se rearma solo, sin histéresis: cerca del umbral el inversor puede ciclar. Pasa a tener latch (tabla 4.2).
- Con el DHT caído (NaN), todas las comparaciones dan falso y el apagado crítico no se dispara. Con DHT caído se usa solo la temperatura de celda.
- En `test_seba` el control se llama en cada vuelta del loop y publica el aviso cientos de veces por segundo; además, el test no linkea (el header y el `.cpp` de `coolingControlUpdate` no coinciden).
- Las placas calefactoras quedan siempre apagadas. Su relé está en GPIO 12, pin de *strapping*: si lo tira a HIGH durante el arranque, el ESP32 no bootea. Ese pin se deja sin configurar o se desconecta el relé.

## 5. Modelo de estados

El modelo completo está en [estados.md](estados.md).

Decisiones:

- En lugar de una máquina de estados única hay cuatro independientes que intervienen en el control: conectividad con ThingsBoard, red, protecciones y térmica. Una quinta, el estado de la batería (cargando, descargando, standby u offline), es solo de observación: se reporta a ThingsBoard pero no decide nada.
- Un resolvedor, que corre en cada ciclo de control, combina sus estados y calcula cada salida (encendido, setpoint de red, límites de corriente, pasamanos, relés) en un solo lugar y con prioridad fija.
- Ante la pérdida de comunicación con el inversor, o si se cuelga el ESP32, se usan los timeouts propios del inversor (EMS y BMS) y el watchdog de hardware del ESP32. El cargador no tiene bypass, así que en ese caso se corta la carga del vehículo, y se acepta.

## 6. Contrato con ThingsBoard

El contrato completo (telemetría, atributos de cliente, atributos compartidos, RPC y presupuesto de data points) está en [telemetria.md](telemetria.md). Lo que hace ThingsBoard con esos datos (configuración del dispositivo, cadenas de reglas, alarmas y dashboards) está en [thingsboard.md](thingsboard.md).

Decisiones:

- Las keys llevan prefijo por fuente y sufijo por unidad, para evitar colisiones y que firmware, dashboards y reglas usen una única lista.
- La lectura de los equipos y la publicación a ThingsBoard corren a frecuencias distintas: el control del inversor y el pasamanos BMS → inversor corren cada 1 s, y la telemetría cada `telemetry_period_ms` (15 s por defecto).
- Los estados se publican como atributos de cliente, solo cuando cambian.
- Los atributos compartidos se guardan en flash y se validan contra rangos fijos en el firmware.
- Los rearmes manuales se hacen por RPC.
- Los dashboards se rehacen contra el contrato.
