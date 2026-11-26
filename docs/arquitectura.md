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
| Protecciones (térmica, gas, dato del BMS inválido) | ESP32 | Prioridad sobre cualquier comando de la nube. *Detalle pendiente (sección 4)* |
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

La potencia segura tiene que ser la misma en los dos lados. Se define como atributo compartido `safe_limit_power`: ThingsBoard la usa en la regla que le habla a EveMove, y el ESP32 la guarda en flash al recibirla, para tenerla disponible aunque arranque sin conexión. El firmware trae 40 kW como valor por defecto.

### 3.3 Corriente de carga de la batería

La rampa de corriente en función de la tensión de celda (parámetros `V1`, `V2`, `I_MAX`, `I_MIN`) se mueve a ThingsBoard. ThingsBoard envía la corriente de carga deseada y el ESP32 escribe en el inversor el mínimo entre ese valor y la corriente máxima de carga que informa el BMS.

### 3.4 Modo isla

La falta de red la detecta el ESP32 (registro 52, bit 13) y el pase a isla ocurre sin intervención de ThingsBoard. El ESP32 lo reporta con el atributo de cliente `off_grid`. En isla, la batería es la única fuente: la protección de la batería (límites de descarga, reserva de SOC) tiene prioridad sobre la potencia del cargador.

La transición no es instantánea: al salir de la red, el inversor tiene que pasar a generar su propia referencia de tensión y frecuencia, y eso tarda. Durante ese tiempo el cargador puede quedarse sin alimentación y cortar la sesión de carga. Se acepta como comportamiento esperado.

Es habitual que el corte de red también corte internet. En ese caso ThingsBoard deja de ver al ESP32 y aplica la regla de inactividad de la sección 3.2. El detalle de cómo se protege la batería en isla sin conexión queda para la sección 4.

## 4. Capa de seguridad local

*Pendiente.*

## 5. Modelo de estados

*Pendiente.*

## 6. Contrato con ThingsBoard

*Pendiente.* Keys de telemetría, atributos de cliente, atributos compartidos (con rangos válidos) y presupuesto de data points.

## 7. Estructura del firmware

*Pendiente.*
