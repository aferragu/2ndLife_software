# Arquitectura del sistema 2ndLife

Documento vivo. Cada sección registra decisiones tomadas; lo que está marcado como *pendiente* todavía no se discutió.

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
| Estrategia de operación: potencia tomada de la red (`limit_power`) | ThingsBoard | Típicamente 40 kW |
| Corriente de carga de la batería (rampa por tensión de celda, ex-CCCV) | ThingsBoard | El ESP32 satura al máximo que permite el BMS |
| Potencia permitida al cargador | ThingsBoard → EveMove | Cadena de reglas existente |
| Pasamanos BMS → inversor (registros 6000) | ESP32 | El inversor exige el dato cada pocos segundos |
| Saturación de comandos contra límites del BMS | ESP32 | Nunca se escribe más corriente que la que informa el BMS |
| Detección de falta de red y pase a isla | ESP32 | Autónomo; se reporta con el atributo `off_grid` |
| Protecciones (térmica, gas, dato del BMS inválido) | ESP32 | Prioridad sobre cualquier comando de la nube (sección 4) |
| Control de ventiladores y placas calefactoras | ESP32 | Umbrales configurables desde ThingsBoard |
| Modo seguro ante pérdida de ThingsBoard | ESP32 + ThingsBoard | Ver sección 3.2 |
| Histórico, dashboards, alarmas a operadores | ThingsBoard | |

## 3. Decisiones

### 3.1 `limit_power`: potencia tomada de la red

`limit_power` fija cuánta potencia toma el inversor de la red; el ESP32 lo escribe en el registro 353 con signo negativo (negativo = importar de la red, verificado en el equipo). Si el cargador consume más que `limit_power`, la diferencia la aporta la batería; si consume menos, el excedente carga la batería.

El valor lo define ThingsBoard. Al encender, el ESP32 arranca con la **potencia segura** (sección 3.2), porque hasta que ThingsBoard responde también está en lazo abierto, y la reemplaza con el valor que lee de ThingsBoard en la primera pasada. Arrancar con un valor bajo sería peligroso: si el ESP32 se reinicia con un vehículo cargando, la demanda caería sobre la batería.

### 3.2 Modo seguro ante pérdida de ThingsBoard

Sin conexión, el ESP32 no sabe cuánto consume el cargador ni puede coordinar con EveMove: está en lazo abierto. La regla es que **el vehículo se alimente de la red, no de la batería**:

- **ThingsBoard** detecta que el ESP32 dejó de reportar (por `lastActivityTime` del dispositivo) y le pide a EveMove que el cargador no consuma más que la potencia segura.
- **El ESP32** asume que eso va a ocurrir y fija `limit_power` en la misma potencia segura, para que todo lo que consuma el vehículo venga de la red.
- Al reconectarse, el ESP32 vuelve a leer los atributos y ThingsBoard retoma el control.

**No** se pasa `limit_power` a 0 al perder la conexión: con un vehículo cargando, toda la demanda caería sobre la batería y dispararía alguna protección.

Esta potencia segura aplica cuando hay red (para el caso sin red, ver sección 3.4). Tiene que ser la misma en los dos lados. Se define como atributo compartido `safe_limit_power`: ThingsBoard la usa en la regla que le habla a EveMove, y el ESP32 la guarda en flash al recibirla, para tenerla disponible aunque arranque sin conexión. El firmware trae 40 kW como valor por defecto.

### 3.3 Corriente de carga de la batería

La rampa de corriente en función de la tensión de celda (parámetros `V1`, `V2`, `I_MAX`, `I_MIN`) se mueve a ThingsBoard. ThingsBoard envía la corriente de carga deseada y el ESP32 escribe en el inversor el mínimo entre ese valor y la corriente máxima de carga que informa el BMS.

### 3.4 Modo isla

La falta de red la detecta el ESP32 (registro 52, bit 13) y el pase a isla ocurre sin intervención de ThingsBoard. El ESP32 lo reporta con el atributo de cliente `off_grid`. En isla, la batería es la única fuente: la protección de la batería (límites de descarga, reserva de SOC) tiene prioridad sobre la potencia del cargador.

Sin red, toda la potencia del cargador sale de la batería, así que el valor seguro es otro: **`safe_limit_power_offgrid`**, atributo compartido, del orden de 20 kW (**valor a definir con Sebastián**). Cuando el sistema está en isla, ThingsBoard le pide a EveMove que el cargador no consuma más que ese valor. Se confía en que el cargador baje a tiempo; el comportamiento real hay que verificarlo en el equipo.

La transición no es instantánea: al salir de la red, el inversor tiene que pasar a generar su propia referencia de tensión y frecuencia, y eso tarda. Durante ese tiempo el cargador puede quedarse sin alimentación y cortar la sesión de carga. Se acepta como comportamiento esperado.

Es habitual que el corte de red también corte internet. En ese caso ThingsBoard deja de ver al ESP32 y aplica la regla de inactividad de la sección 3.2. El detalle de cómo se protege la batería en isla sin conexión queda para la sección 4.

**A verificar en el equipo:** si el cargador reduce su consumo a tiempo al pasar a isla, y qué hace el inversor si el cargador pide más de lo que permite la batería (si limita o si se dispara).

**A decidir en la regla de ThingsBoard:** si la red e internet se cortan a la vez, el ESP32 probablemente no llegue a publicar `off_grid`. El último estado que ve ThingsBoard es "con red", y la regla de inactividad pediría `safe_limit_power` en lugar de `safe_limit_power_offgrid`. El límite local de descarga en isla (sección 4.2) acota el daño mientras tanto.

## 4. Capa de seguridad local

Protecciones que el ESP32 ejecuta por su cuenta, sin esperar a ThingsBoard. Las estrategias de operación (cuánto cargar, cuánto pedirle al vehículo) quedan en ThingsBoard; acá solo va lo que tiene que actuar aunque no haya conexión.

### 4.1 Principios

1. **La protección manda sobre la nube.** El ESP32 escribe en el inversor el mínimo entre lo que pide ThingsBoard y lo que permiten las protecciones activas. Un apagado por protección no se revierte con un comando de la nube.
2. **Todo dato tiene vencimiento.** Cada fuente (BMS, DHT, inversor, alarma de gas) lleva la hora de su última lectura válida. Un dato viejo cuenta como inválido, y un dato inválido no se usa para decidir ni se le escribe al inversor.
3. **Se dispara rápido y se rearma con histéresis.** Ninguna protección se libera apenas la variable vuelve a cruzar el umbral. Las graves se rearman solo a mano.
4. **Todo se reporta por cambio.** Cada protección tiene un atributo de cliente que se publica cuando cambia de estado.
5. **Umbrales configurables.** Los umbrales y tiempos son atributos compartidos de ThingsBoard, con un valor por defecto en el firmware y un rango válido: un valor fuera de rango se rechaza y se mantiene el anterior. El detalle va en la sección 6.

### 4.2 Condiciones

| Condición | Dispara | Acción local | Rearme |
| --- | --- | --- | --- |
| Temperatura alta | Ver 4.3 | Ventiladores ON y aviso a ThingsBoard (`reducir_pot_temp`). ThingsBoard le pide al vehículo que baje la potencia; el ESP32 no limita corriente | Por debajo del umbral de apagado de ventiladores |
| Temperatura crítica | Ver 4.3 | Apagar el inversor (registro 651) con latch, ventiladores ON | Por debajo del umbral de temperatura alta **y** después de un tiempo mínimo (*a definir*) |
| Gas | *A definir con Sebastián* (acciones por nivel, uso de ventiladores) | | |
| Sensor de gas sin respuesta | N lecturas fallidas seguidas (*a definir*) | Reportar falla del sensor | Automático |
| BMS inválido | Sin frames completos durante más de X s (*a definir*), o sin dato desde el arranque | Corrientes de carga y descarga a 0 (registros 763, 764, 6005 y 6006): la batería no entrega y el cargador se alimenta de la red | Automático, al volver un dato válido |
| DHT caído | N lecturas inválidas seguidas (*a definir*) | Controlar solo con la temperatura de celda, ventiladores ON preventivo, reportar | Automático |
| Sin ThingsBoard | MQTT caído durante más de T s (*a definir*) | `limit_power = safe_limit_power` (3.2) | Al reconectar y releer atributos |
| Isla | Registro 52, bit 13 = 0 | Límite local de descarga en el registro 763: `safe_limit_power_offgrid / V_pack`. Protege la batería aunque el cargador no baje a tiempo y aunque no haya internet | Al volver la red |
| SOC mínimo | SOC por debajo de `soc_min_pct` | Descarga a 0 | Con histéresis (*a definir*) |
| Sin comunicación con el inversor | 5 fallas de lectura seguidas | Reportar `inv_comm_ok = false`, separado de `grid_ok` | Automático |

**SOC mínimo.** Es un piso de último recurso, bajo y configurable (*valor a definir*). En operación normal no se alcanza, porque la lógica de carga de ThingsBoard mantiene la batería por encima de, por ejemplo, 20 %.

**Heating.** Las placas solo se prenden con dato válido del BMS, para no arrancar calentando con valores en cero, y se reactiva el timeout de seguridad del heating, hoy comentado.

### 4.3 Estrategia térmica (a discutir)

Hoy conviven dos implementaciones:

**`thermal_control.cpp`, la que usa `main`.** Máquina de tres estados (MONITOR, HEATING, COOLING) evaluada cada 3 s:

- Heating: entra si la temperatura mínima de celda baja de 10 °C; cicla las placas con la máxima de celda (las apaga a 45 °C y las vuelve a prender a 30 °C); sale cuando la mínima supera 20 °C.
- Cooling: decide **solo con la temperatura ambiente**. Prende ventiladores por encima de 35 °C, los apaga por debajo de 30 °C, avisa entre 50 y 60 °C, y apaga el inversor desde 60 °C.

Problemas:

- No mira la temperatura de celda para el cooling: una celda caliente con ambiente fresco no prende ventiladores.
- El apagado crítico se rearma solo, sin histéresis: cerca de 60 °C el inversor puede ciclar.
- Con el DHT caído (NaN), todas las comparaciones dan falso: no entra a cooling, no sale si ya estaba, y el apagado crítico no se dispara.
- Al arrancar sin dato del BMS (temperaturas en 0), entra a heating.
- El timeout de seguridad del heating está comentado.
- Las placas están en GPIO 12, pin de *strapping*: si el relé lo tira a HIGH durante el arranque, el ESP32 no bootea.

**`cooling_control.cpp`, de Seba, solo en `test_seba`.** Controla con el **máximo entre la temperatura ambiente y la de celda**, con los mismos cuatro umbrales, y deja las placas siempre apagadas (sin heating).

Problemas:

- No está integrada en `main`.
- El test no linkea: el header declara `coolingControlUpdate(float, cb)` y el `.cpp` define `coolingControlUpdate(float, float, cb)`.
- En el test se llama en cada vuelta del loop, así que en cooling publica `reducir_pot_temp` cientos de veces por segundo.
- Hereda el rearme sin histéresis y el problema del NaN.

**A discutir:** cuál queda como estrategia definitiva y si el heating se mantiene. Cualquiera sea la elección, se corrigen los problemas comunes (latch del apagado crítico, sensor inválido, dato del BMS inválido).

## 5. Modelo de estados

El modelo completo está en [estados.md](estados.md).

Decisiones:

- En lugar de una máquina de estados única hay cuatro independientes: conectividad con ThingsBoard, red, protecciones y térmica.
- Un resolvedor, que corre en cada ciclo de control, combina sus estados y calcula cada salida (encendido, setpoint de red, límites de corriente, pasamanos, relés) en un solo lugar y con prioridad fija.
- Ante la pérdida de comunicación con el inversor, o si se cuelga el ESP32, se usan los timeouts propios del inversor (EMS y BMS) y el watchdog de hardware del ESP32. El cargador no tiene bypass, así que en ese caso se corta la carga del vehículo, y se acepta.

## 6. Contrato con ThingsBoard

El contrato completo (telemetría, atributos de cliente, atributos compartidos, RPC y presupuesto de data points) está en [telemetria.md](telemetria.md).

Decisiones:

- Las keys llevan prefijo por fuente y sufijo por unidad, para evitar colisiones y que firmware, dashboards y reglas usen una única lista.
- La lectura de los equipos y la publicación a ThingsBoard corren a frecuencias distintas: el control del inversor y el pasamanos BMS → inversor corren cada 1 s, y la telemetría cada `telemetry_period_ms` (20 s por defecto).
- Los estados se publican como atributos de cliente, solo cuando cambian.
- Los atributos compartidos se guardan en flash y se validan contra un rango.
- Los rearmes manuales se hacen por RPC.
- Los dashboards se rehacen contra el contrato.

## 7. Estructura del firmware

*Pendiente.*
