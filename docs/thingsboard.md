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
| `evse_max_kw` | 60 kW | Potencia máxima del cargador (R3) |
| `evemove_api_url` | dada por EveMove | URL de la API de EveMove a la que R4 hace el POST. Así cambiar de ambiente (desarrollo, producción) no requiere tocar la regla |
| `evemove_status_url` | dada por EveMove | URL del estado del cargador en la API de EveMove (GET con `?chargeBoxId=`), que la cadena de EveMove consulta cada 3 minutos |
| `evemove_charge_box_id` | dado por EveMove | Identificador del cargador en la API de EveMove (R4). Fijo para la etapa de desarrollo |
| `evemove_charge_box_token` | dado por EveMove | Token de la API de EveMove (R4). Fijo para la etapa de desarrollo |

ThingsBoard mantiene además, automáticamente, `active`, `lastActivityTime` e `inactivityAlarmTime`.

Las reglas escriben otros tres atributos de servidor, que no se cargan a mano:

| Atributo | Lo escribe | Qué es |
| --- | --- | --- |
| `evse_mode` | R1 | `NORMAL` mientras el ESP32 está activo, `SAFE` cuando se pierde. No existe hasta el primer evento de actividad o inactividad; R3 lo toma como `SAFE` |
| `evse_limit_kw` | R3 | Cuánto puede consumir el cargador, en kW. R4 lo envía a EveMove |
| `bat_offer_kw` | *Batería ofrecida* (R3) | Cuánto puede contar R3 de la batería, en kW, con el arranque escalonado |

### 2.2 Atributos compartidos

Los que lista [telemetria.md](telemetria.md), sección 5, con los valores acordados. Los carga `tb_init_device.sh` (sección 2.3) y se cambian a mano en la pestaña de atributos del dispositivo. El ESP32 valida cada valor contra su rango; si lo rechaza, lo informa en `sys_config_rejected`.

### 2.3 Scripts de carga y limpieza

En la carpeta `thingsboard/` del repositorio. Usan la API REST de ThingsBoard con el JWT del usuario: se copia desde el perfil (*Copy JWT token*), y si no está en la variable `TB_JWT` el script lo pide sin mostrarlo. ThingsBoard lo copia con el prefijo `Bearer `; el script lo saca. Vence en unas horas, y si está vencido el script lo avisa con la hora. El ID de cada device se copia desde sus detalles (*Copy device Id*). La URL por defecto es `https://thingsboard.cloud`; se cambia con `TB_URL`. Necesitan `bash`, `curl` y `python3`.

- **`tb_init_device.sh DEVICE_ID [PROXY_ID]`** carga la configuración del device:
  - los atributos compartidos de telemetria.md §5, leídos de la tabla del firmware (`src/app/params.cpp`), así que las keys son siempre las que espera el ESP32; todos con su default, salvo `grid_import_kw`, que va en su valor de operación (40 kW);
  - los atributos de servidor de la sección 2.1 que se cargan a mano: `inactivityTimeout`, los de la rampa de carga y `evse_max_kw`;
  - las URLs de la API de EveMove (la del POST del límite y la del estado del cargador) y sus credenciales; las credenciales las pide sin mostrarlas, para que no queden en el historial de la terminal; con Enter se saltea cada una y queda la que había;
  - si se da `PROXY_ID`, la relación `PowerLimitProxy` hacia el proxy de EveMove (R4).

  Pisa las keys que ya existen y deja las demás. Al final avisa si el device tiene atributos compartidos que el firmware no usa, como nombres viejos o errores de tipeo.
- **`tb_clear_device.sh [--all] DEVICE_ID`** deja el device vacío: borra los atributos de cliente, los compartidos y toda la telemetría, con su historial. Los atributos de cliente no se pueden borrar desde la interfaz, solo por la API. Los de servidor se conservan, porque tienen los parámetros de las reglas y las credenciales de EveMove; con `--all` se borran también. Los que mantiene ThingsBoard (`active`, `lastActivityTime`, …) no se tocan nunca. Antes de borrar muestra qué va a borrar y pide escribir el nombre del device.
- **`tb_set_alarms.sh [--dry-run] DEVICE_ID`** carga las reglas de alarma de R7 para el perfil del device, definidas en `alarms.py`. Son reglas del sistema de alarmas de ThingsBoard 4.3 (*Alarms → Alarm rules*), que se guardan con `POST /api/alarm/rule`. Si se corre otra vez, actualiza las que ya existen en vez de duplicarlas. Las reglas de alarma viejas del perfil (*Old* en la interfaz) no las toca. Con `--dry-run` deja en `thingsboard/.backup/`, que git ignora, lo que enviaría, sin enviarlo. Si el device está en el perfil por defecto, no hace nada.
- **`tb_set_calculated_fields.sh [--test-only] DEVICE_ID`** carga los campos calculados del perfil (R3 y la batería ofrecida, R5, la potencia del cargador, las energías por hora y la energía por tramo), definidos en `calculated_fields.py`. Antes de guardar, corre los casos de prueba de cada script en el motor TBEL del propio ThingsBoard (`POST /api/calculatedField/testScript`) y, si alguno no da lo esperado, no guarda nada. Si se corre otra vez, actualiza los campos que ya existen. Con `--test-only` solo corre las pruebas.
- **`tb_export_csv.sh DEVICE_ID "DESDE" "HASTA" [KEY ...]`** exporta a CSV la telemetría de un intervalo, con las horas en hora de Montevideo (`"2026-12-25 14:30"`): una fila por marca de tiempo y una columna por key, sin agregar. Sin keys, exporta todas las del dispositivo. Para estudiar un evento, por ejemplo un corte de red, junto con los `sys_event` del intervalo.
- **`tb_set_dashboards.sh`** carga los dos dashboards de la sección 4 (`dashboard_monitoreo.json`, `dashboard_testing.json`). Si ya existe uno con el mismo título, lo reemplaza conservando su identificador, así los enlaces y permisos siguen andando. También se pueden importar a mano (*Dashboards → + → Import dashboard*).
- **`params_json.py`** imprime los atributos compartidos del firmware en JSON. Lo usa `tb_init_device.sh`; sirve también para mirar los defaults.

Para dejar un device como nuevo: `tb_clear_device.sh` y después `tb_init_device.sh`.

### 2.4 Instalación desde cero

Pasos para dejar un sistema funcionando en una cuenta de ThingsBoard vacía (o en una que ya tiene otros dispositivos) con los archivos de la carpeta `thingsboard/` del repositorio. Hace falta ThingsBoard 4.3 o posterior, por las reglas de alarma y los campos calculados, y una computadora con `bash`, `curl` y `python3`. Los pasos con interfaz se hacen con un usuario administrador del tenant.

**1. Perfil del dispositivo.** En *Device profiles*, crear el perfil **`Battery Backed Charger`**, transporte por defecto. Todavía sin cadena de reglas. Los dashboards buscan el dispositivo por este nombre (sección 4).

**2. Cadenas de reglas.** En *Rule chains*, importar en este orden:

1. `rule_chains/2ndlife_evemove_api.json` (R4).
2. `rule_chains/2ndlife_ems.json` (R1 y el resto de la Root). Al importarla, abrir el nodo *To EveMove API* y volver a elegir como destino la cadena `2ndLife EveMove API`: la exportación la guarda por su identificador interno, que cambia de una cuenta a otra. Guardar.

Después, en el perfil `Battery Backed Charger`, elegir `2ndLife EMS` como *Default rule chain*. Ojo con el límite de cadenas del plan (sección 3).

**3. Dispositivo proxy de EveMove.** En *Devices*, crear **`2ndLife Proxy`** (puede quedar en el perfil por defecto). EveMove lo lee con su propio usuario de ThingsBoard (R4): crear un grupo de dispositivos que tenga solo el proxy, y darle al usuario de EveMove acceso de solo lectura a ese grupo. No hace falta cargarle nada al proxy: la regla escribe `maxPowerKw` en el primer envío.

**4. Dispositivo del equipo.** En *Devices*, crear el dispositivo con el perfil `Battery Backed Charger`. Anotar:

- su **ID** (*Copy device Id*) y el del proxy, para los scripts;
- su **token de acceso** (*Copy access token*), que va como `TB_ACCESS_TOKEN` en `include/credentials.h` del firmware.

**5. JWT.** En el perfil del usuario, *Copy JWT token*. Para no pegarlo en cada script, se puede dejar en la variable de la terminal (el script le saca el `Bearer`). Si la cuenta no está en `https://thingsboard.cloud`, definir también `TB_URL`:

```bash
cd thingsboard
read -r -s -p "JWT: " TB_JWT; export TB_JWT; echo
# export TB_URL=https://eu.thingsboard.cloud   # solo si corresponde
```

El JWT vence en unas horas; si un script dice que venció, se copia uno nuevo.

**6. Configuración del dispositivo.**

```bash
./tb_init_device.sh <ID_DEL_EQUIPO> <ID_DEL_PROXY>
```

Carga los 28 atributos compartidos, los atributos de servidor (inactividad, rampa, `evse_max_kw`) y la relación `PowerLimitProxy` con el proxy. Pide la URL de la API de EveMove y las credenciales del cargador (estas sin mostrarlas); se obtienen de EveMove. Tiene que terminar sin avisos.

**7. Alarmas** (R7):

```bash
./tb_set_alarms.sh <ID_DEL_EQUIPO>
```

Las 17 reglas aparecen en *Alarms → Alarm rules*, asignadas al perfil.

**8. Campos calculados** (R3 y la batería ofrecida, R5, potencia del cargador y energías):

```bash
./tb_set_calculated_fields.sh --test-only <ID_DEL_EQUIPO>   # tiene que decir 43 ok
./tb_set_calculated_fields.sh <ID_DEL_EQUIPO>
```

En el perfil, pestaña *Calculated fields*, quedan 6.

**9. Dashboards:**

```bash
./tb_set_dashboards.sh
```

Aparecen *2ndLife - Monitoreo* y *2ndLife - Testing*.

**10. Prueba sin el ESP32.** Con el token del dispositivo se simula al ESP32: unos atributos de estado y un mensaje de telemetría.

```bash
TOKEN=<token del equipo>
TB=${TB_URL:-https://thingsboard.cloud}
curl -sS -X POST "$TB/api/v1/$TOKEN/attributes" -H "Content-Type: application/json" \
  -d '{"off_grid": false, "inv_shutdown": false, "prot_temp_high": false, "bms_data_ok": true}'
curl -sS -X POST "$TB/api/v1/$TOKEN/telemetry" -H "Content-Type: application/json" \
  -d '{"grid_p_kw": 40, "inv_p_kw": 12, "bms_voltage_v": 350, "inv_discharge_limit_a": 30}'
```

Lo que tiene que pasar:

- `evse_mode` = `NORMAL` (R1, por la actividad) y `bat_offer_kw` = 9,9 (30 × 350 / 1000 × 0,95 = 9,975, hacia abajo; completa porque `inv_p_kw` = 12 pasa de 1 kW) y `evse_limit_kw` = 49 (R3: 40 + 9,9, hacia abajo);
- un POST a EveMove con `maxPowerKw` = 49 (se ve en el log del nodo *Notify EVEMOVE*) y `maxPowerKw` = 49 en el proxy;
- `evse_p_kw` = 52 en la telemetría y en el gauge del cargador;
- unos 2 minutos sin mandar nada: `evse_mode` = `SAFE`, `evse_limit_kw` = 35 y la alarma `EMS Inactive`.

**11. Limpieza.** La prueba deja datos que no son reales. Borrarlos y volver a cargar la configuración:

```bash
./tb_clear_device.sh <ID_DEL_EQUIPO>
./tb_init_device.sh <ID_DEL_EQUIPO> <ID_DEL_PROXY>   # Enter en las tres preguntas de EveMove
```

Las energías de la hora de la prueba se escriben recién cuando la hora cierra (más un minuto): si quedan, se borran después. Las alarmas de la prueba se pueden borrar desde la pestaña *Alarms* del dispositivo.

**12. ESP32.** Poner el token del paso 4 en `credentials.h`, compilar y flashear. Al conectarse: `evse_mode` = `NORMAL`, `sys_config_rejected` vacío, y los dashboards con datos reales.

**Debug.** Al terminar, apagar el debug de los nodos de las cadenas: con el debug activo, ThingsBoard guarda el token de EveMove en los eventos (R4).

## 3. Cadenas de reglas

**Límite del plan:** la cuenta de ThingsBoard admite pocas cadenas de reglas (unas 3, *a confirmar*). Se usan las tres:

- **Root:** la usan los otros dispositivos de la cuenta y no se toca.
- **`2ndLife EMS`:** la cadena por defecto del perfil `Battery Backed Charger`. Es una copia de la Root (guarda telemetría y atributos) más R1, y manda los mensajes de atributos actualizados a la cadena de EveMove.
- **`2ndLife EveMove API`:** R4, el envío a EveMove y al proxy. Se llama desde `2ndLife EMS` con un nodo *Rule chain*.

Como no hay lugar para más cadenas, lo que se puede resolver en el perfil del dispositivo va ahí, porque no cuenta como cadena: las alarmas (R7, reglas de alarma) y los cálculos (R3 y R5, campos calculados). En las cadenas quedan solo R1, que sale de un evento de la plataforma, y R4, que necesita el nodo de llamada REST. La cadena anterior de EveMove, `EMS - Oferta de potencia`, se pasó a R4 y se borró.

**Exportaciones.** Las dos cadenas propias están exportadas en `thingsboard/rule_chains/` (`2ndlife_ems.json` y `2ndlife_evemove_api.json`). No contienen credenciales: están en atributos del dispositivo. Para importarlas en otra cuenta, primero se importa `2ndlife_evemove_api.json`, después `2ndlife_ems.json`, y en esta última se vuelve a elegir la cadena de destino del nodo *To EveMove API*, porque la exportación la guarda por su identificador interno, que cambia en cada cuenta. Después de cambiar una cadena en ThingsBoard, se vuelve a exportar y se reemplaza el archivo.

| Regla | Dónde | Disparo | Qué hace |
| --- | --- | --- | --- |
| R1 | Cadena `2ndLife EMS` | Inactividad / actividad del dispositivo | `evse_mode` y alarma `EMS Inactive` |
| R2 | — | — | Ya no existe: era el disparador de R3, y el campo calculado se recalcula solo |
| R3 | Dos campos calculados del perfil | Cambio de cualquiera de sus entradas | Límite del cargador, `evse_limit_kw`, y la batería que cuenta, `bat_offer_kw` |
| R4 | Cadena `2ndLife EveMove API` | Cambio de `evse_limit_kw` | Envía el límite a EveMove y al proxy |
| R5 | Campo calculado del perfil | Telemetría del BMS o cambio de parámetros | Rampa de corriente de carga |
| R6 | — | — | Estrategia de operación: por ahora, `grid_import_kw` fijo |
| R7 | Reglas de alarma del perfil | Atributos de cliente y telemetría | Alarmas |

### R1 — Inactividad del ESP32

Usa la detección de actividad de la plataforma: si pasa `inactivityTimeout` desde el `lastActivityTime` del dispositivo, ThingsBoard genera un evento de inactividad; cuando el dispositivo vuelve a enviar datos, un evento de actividad.

- **Evento de inactividad:** marca el dispositivo como sin control (`evse_mode = SAFE`, atributo de servidor) y crea la alarma `EMS Inactive` (crítica).
- **Evento de actividad:** vuelve a `evse_mode = NORMAL` y limpia la alarma.

`evse_mode` es una entrada de R3, así que al cambiar el límite del cargador se recalcula solo.

El ESP32 hace lo simétrico de su lado: sin ThingsBoard, toma de la red `safe_ongrid_kw` (estados.md, máquina A).

**Demora de detección:** hasta `inactivityTimeout` (60 s) más el intervalo de revisión de la plataforma (60 s), o sea hasta 2 minutos. Durante ese tiempo el cargador sigue con el último límite. El ESP32 entra en modo seguro antes, a los 30 s (`cloud_timeout_ms`), así que en ese intervalo la batería aporta la diferencia entre el límite del cargador y los 36 kW de red.

**Corte de red e internet a la vez (decidido: se acepta).** El ESP32 probablemente no llegue a publicar `off_grid = true`, y R3 usaría el límite con red (`safe_ongrid_kw`, 36 kW) en vez del de isla (25 kW). Se acepta así porque el cargador comparte la conexión a internet con el ESP32: sin internet, EveMove tampoco le llega, y el cargador queda con su propio límite sin conexión (R4). La batería la protege igual el límite local de descarga del ESP32 en isla (arquitectura.md, sección 4.2), que no depende de ThingsBoard.

### R3 — Límite del cargador

Calcula cuánto puede consumir el cargador en cada momento, `evse_limit_kw`, en kW. Es un **campo calculado** del perfil del dispositivo (ThingsBoard 4.3, tipo script), cargado con `thingsboard/tb_set_calculated_fields.sh` (sección 2.3). El script y sus casos de prueba están en `thingsboard/calculated_fields.py`. Es el equivalente del resolvedor del ESP32: una sola regla decide, con un orden fijo.

ThingsBoard lo recalcula cada vez que cambia alguna de sus entradas, sin que nada lo dispare. Por eso ya no existe R2, que en el diseño original era el nodo que juntaba las entradas y llamaba a R3. El resultado se guarda como atributo de servidor solo si cambia, y cada cambio se avisa a la cadena de reglas como un evento de atributos actualizados, que es lo que dispara R4.

**Reglas.** Se aplica la primera fila que corresponde:

| Condición | `evse_limit_kw` | Por qué |
| --- | --- | --- |
| `inv_shutdown = true` | 0 | El ESP32 apagó el inversor por una protección (gas, temperatura crítica o SOC bajo en isla). Con el inversor apagado, la red sigue llegando al cargador por el bypass interno del inversor; el límite en 0 hace que el cargador también se detenga. Gas y temperatura crítica quedan con latch hasta el rearme manual (`reset_protection`) y disparan su alarma (R7) |
| `evse_mode` distinto de `NORMAL` | `safe_offgrid_kw` si el último `off_grid` fue `true`; si no, `safe_ongrid_kw` | El ESP32 está perdido (R1) o todavía no se vio nunca. ThingsBoard no sabe cuánto puede dar la batería, así que pide el valor seguro, el mismo que aplica el ESP32 de su lado (que puede seguir andando sin internet) |
| `inv_comm_ok = false` | `safe_ongrid_kw`; 0 si el último `off_grid` fue `true` | El ESP32 anda pero no le habla al inversor. A los 10 s (timeout de BMS, 324) el inversor deja de usar la batería y a los 30 s se apaga (339 = 1): el último límite de descarga publicado ya no vale. Con red, el valor seguro por las dudas; en isla no queda de dónde tomar |
| `off_grid = true` | mín(`safe_offgrid_kw`, batería) | En isla toda la potencia sale de la batería |
| `prot_temp_high = true` | `grid_import_kw` | Temperatura alta: el cargador toma solo lo que da la red y la batería deja de aportar, lo que reduce su calentamiento |
| Operación normal | mín(`evse_max_kw`, `grid_import_kw` + batería) | La batería apoya a la red: el cargador puede tomar lo que da la red más lo que la batería puede entregar |

Al final, el resultado se limita a `evse_max_kw` en todos los casos y se redondea **hacia abajo** al kW entero.

**Potencia de la batería.** R3 no la calcula: la toma del atributo de servidor `bat_offer_kw`, que escribe otro campo calculado del perfil, *Batería ofrecida*. Está separado porque R3 ya usa todas las entradas que permite un campo calculado.

batería = `inv_discharge_limit_a` × `bms_voltage_v` / 1000 × 0,95, redondeada hacia abajo a 0,1 kW, con el arranque escalonado que se explica más abajo.

- **`inv_discharge_limit_a`** es la corriente máxima de descarga que el ESP32 escribe de verdad en el inversor (registro 763, telemetria.md 3.5). Ya incluye todo lo que limita a la batería: lo que permite el BMS (que baja con frío, con SOC bajo o en sus protecciones), el tope configurado `inv_max_discharge_a`, el 0 cuando el BMS no es válido o el SOC está en el mínimo, y el recorte en isla a `safe_offgrid_kw`. Por eso R3 no necesita mirar `bms_data_ok` ni `prot_soc_min`: en esos casos el ESP32 ya puso la descarga en 0 y la batería da 0. Del mismo modo, en isla sin batería el límite da 0 sin una fila aparte.
- **× `bms_voltage_v` / 1000** pasa la corriente a potencia DC en kW.
- **× 0,95** es la eficiencia del inversor: la batería entrega en DC y el cargador consume en AC, y en la conversión se pierde un poco. Multiplica, porque lo que llega al cargador es menos que lo que sale de la batería. *Valor a confirmar con Sebastián.*

**Arranque escalonado.** Cuando sube el límite, el cargador toma la potencia nueva enseguida, y el inversor tarda en poner la batería: su lazo de regulación de la red es lento (30–45 s en empezar a corregir un error de unos 4 kW, unos 90 s si estaba dormido) y casi no corrige errores de menos de 1 kW, que quedan como una banda muerta (medido el 31/12 y el 1/1; el protocolo no tiene un parámetro para eso). Durante ese rato la red pasa de `grid_import_kw`: no llega a afectar la térmica, pero queda en la curva de consumo. Para evitarlo, con red, *Batería ofrecida* da la batería completa solo cuando la batería está entregando, es decir, cuando `inv_p_kw` pasó de 1 kW en alguna de las últimas 3 muestras (argumento rodante, ventana de 60 s). Si no, da como mucho 4 kW, y el límite queda en `grid_import_kw` + 4 (40 kW con la red en 36, el valor de operación).

Ese margen es el empujón que saca al inversor de su banda muerta: con el auto tomando el límite de arranque, la red queda por encima de `grid_import_kw`, el inversor pone batería para bajarla, y apenas pasa de 1 kW el límite sube al completo. Lo que el cargador consume respecto de su límite depende del auto: la mayoría toma 2,5–3 kW más, y alguno 1 kW menos. Con margen 4, aun ese auto deja la red unos 3 kW por encima de `grid_import_kw`, fuera de la banda muerta; los que toman de más la dejan en unos 42,5–43 kW durante los 30–45 s que tarda el inversor. Con margen 2 y la red en 37 (lo primero que se probó), un auto que tomaba 1 kW menos dejó la red medio kW arriba y el inversor no reaccionó en 4 minutos. Vuelve al valor de arranque solo cuando ninguna de las últimas 3 muestras pasa de 1 kW (45 s con telemetría cada 15 s), para que el límite no salte si la batería queda rondando el umbral. Mientras el auto pide menos que `grid_import_kw`, la batería no entrega y el límite queda en el de arranque, que de todos modos no usa. En isla la batería es la única fuente: se ofrece completa, sin escalón. El margen (4 kW) y el umbral (1 kW) están fijos en el script.

**Con la batería cargando.** Si cuando llega el auto la batería se está cargando, la red ya trae esa potencia, y el auto sumaría los 40 kW encima. Por eso, mientras la batería no entrega, a lo ofrecido se le resta lo que está cargando (la última muestra de `inv_p_kw`, si es negativa), y `bat_offer_kw` puede quedar negativo: con 10 kW de carga, 4 − 10 = −6, y el límite en 36 − 6 = 30. El auto arranca con eso y la red queda en unos 40 más lo que el cargador tome de más. El inversor regula la red a `grid_import_kw`, así que baja la carga lo justo para volver a ese valor; en la muestra siguiente lo ofrecido sube en lo que bajó la carga, y así hasta que la batería deja de cargar y empieza a entregar, y se ofrece completa. Cada paso es el margen más lo que el cargador tome de más o de menos, así que con 10 kW de carga lleva unas pocas muestras, y la red queda cerca de `grid_import_kw` + 4 durante el escalón.

Sin auto, el límite que ve EveMove baja mientras la batería carga (30 con 10 kW de carga) y sigue la rampa de carga: un POST más cada vez que cruza un kW entero. Con el SOC en el mínimo la descarga está en 0 y lo ofrecido es solo menos la carga: el límite sube a medida que el inversor deja de cargar, hasta `grid_import_kw`. El auto tiene prioridad sobre la recarga.

Si la batería deja de entregar en medio de una carga (el inversor en falla o dormido), el límite vuelve al de arranque a los 45 s, y la red no queda sosteniendo el límite completo.

El campo tiene 4 entradas: `inv_discharge_limit_a` y `bms_voltage_v` (telemetría, default 0), `off_grid` (atributo de cliente, default `false`) e `inv_p_kw` (rodante, sin default: sin muestras recientes, valor de arranque sin resta). Guarda `bat_offer_kw` solo cuando cambia y sin aviso a la cadena de reglas: lo único que lo usa es R3, que se recalcula cuando cambia.

**Por qué se calcula y no es un valor fijo.** `grid_import_kw` es un objetivo para el inversor, no un tope (arquitectura.md, 3.1). Si el cargador consume más de lo que la batería puede aportar, el inversor completa con la red y se pasa de `grid_import_kw`. Lo que la batería puede aportar cambia con el estado del BMS; un valor fijo tendría que ser el del peor caso y desaprovecharía la batería el resto del tiempo.

**Por qué se redondea hacia abajo.** Nunca promete más de lo que hay, y evita que pequeñas variaciones de tensión manden un límite nuevo a EveMove con cada telemetría. Con el redondeo, el límite cambia cuando la potencia disponible cruza un kW entero.

**Ejemplos** con `grid_import_kw` = 40, `bms_voltage_v` = 350 y `evse_max_kw` = 60, con la batería entregando salvo donde se indica (son casos de prueba de los dos scripts):

| Situación | `inv_discharge_limit_a` | Batería | `evse_limit_kw` |
| --- | --- | --- | --- |
| Normal, BMS permite 90 A | 90 A | 29,9 kW | 60 (tope del cargador) |
| Normal, BMS limita a 30 A | 30 A | 9,9 kW | 49 |
| Normal, batería todavía sin entregar | 90 A | 4 kW (arranque) | 44 |
| Normal, batería cargando a 10 kW, sin entregar | 90 A | 4 − 10 = −6 kW | 34 |
| BMS inválido o SOC mínimo | 0 A | 0 | 40 |
| Temperatura alta | — | — | 40 |
| Isla, descarga recortada a 25 kW / 350 V | 71,4 A | 23,7 kW | 23 |
| Isla sin batería | 0 A | 0 | 0 |
| ESP32 perdido, con red | — | — | 35 |
| Inversor sin comunicación, con red | — | — | 35 |
| ESP32 perdido, último estado isla | — | — | 25 |

**Entradas** (10, el máximo por campo calculado en ThingsBoard Cloud). Cada una tiene un valor por defecto para cuando todavía no existe, elegido para que, sin datos del ESP32, el resultado sea el valor seguro:

| Entrada | Tipo | Default |
| --- | --- | --- |
| `evse_mode` | Atributo de servidor (R1) | `SAFE` |
| `inv_shutdown`, `off_grid`, `prot_temp_high` | Atributos de cliente | `false` |
| `inv_comm_ok` | Atributo de cliente | `true` |
| `grid_import_kw`, `safe_ongrid_kw`, `safe_offgrid_kw` | Atributos compartidos | 36, 36, 25 |
| `bat_offer_kw` | Atributo de servidor (*Batería ofrecida*) | 0 |
| `evse_max_kw` | Atributo de servidor | 60 |

**Datos viejos.** Si el ESP32 deja de publicar, `bat_offer_kw` queda con el último valor hasta que R1 detecta la inactividad (hasta 2 minutos) y pasa a `SAFE`. Es la misma demora de detección de R1.

### R4 — Envío a EveMove

`evse_limit_kw` es cuánto puede consumir el cargador en cada momento. EveMove lo usa como `maxPowerKw`: es la potencia que el cargador ofrece al vehículo en la negociación OCPP, que no manejamos nosotros.

**Nombres.** Adentro del sistema el valor se llama `evse_limit_kw`, que es el atributo que escribe R3. Hacia EveMove se llama `maxPowerKw` (así, con `K` mayúscula y `w` minúscula), que es la clave que espera su API. Se usa ese nombre en los dos lugares que ve EveMove: el cuerpo del POST y el atributo del proxy.

El valor llega a EveMove por dos caminos:

- **POST a la API de EveMove** cada vez que el valor cambia: nodo REST API Call con el cuerpo `{"chargeBoxId": …, "timestamp": …, "maxPowerKw": …}` (`timestamp` en ISO-8601) y el token en el encabezado `X-API-Key`. La URL, el identificador del cargador y el token son atributos de servidor del dispositivo (`evemove_api_url`, `evemove_charge_box_id`, `evemove_charge_box_token`, sección 2.1), no van escritos en la regla: un nodo *Originator attributes* los trae a los metadatos del mensaje, y el nodo REST los toma de ahí (el campo de URL acepta `${clave}` para metadatos y `$[clave]` para datos del mensaje). EveMove no tiene acceso a este dispositivo, así que no los ve.
- **Dispositivo proxy** `2ndLife Proxy`, para que EveMove pueda consultar el valor en cualquier momento (GET) sin acceso al dispositivo real. La regla copia el valor al atributo compartido `maxPowerKw` del proxy, que no tiene otra cosa. La copia se hace con una relación desde el dispositivo real, *Change Originator* y *Save Attributes*. EveMove lo lee con un usuario propio de ThingsBoard, de solo lectura y con acceso solo a un grupo de dispositivos que tiene únicamente el proxy: se loguea (`POST /api/auth/login`) y consulta `GET /api/plugins/telemetry/DEVICE/<id del proxy>/values/attributes/SHARED_SCOPE?keys=maxPowerKw` con el JWT. El token de acceso del proxy no se usa.

**Cómo lo usa EveMove** (deducido de lo observado; EveMove no lo explicó completo). Aplica cada POST en el momento. Además consulta el proxy cada minuto, aproximadamente, y regula según ese valor. El POST da la respuesta rápida y el proxy da la persistencia: EveMove no quiere quedar en lazo abierto, aplicando un valor que nadie confirma. Si un POST se pierde, a más tardar en un minuto EveMove toma el valor correcto del proxy, y si los dos difieren, termina mandando el del proxy. Si no puede leer el proxy, vuelve a su valor fijo (37 kW): mientras tenían un identificador de proxy viejo, aplicaban cada POST y a los 4 minutos volvían al valor fijo. Si el cargador está desconectado de EveMove (sin internet o sin luz en el sitio), el POST falla y queda la alarma *EveMove API Write Fail* (el 29/12 y el 1/1); cuando vuelve, el reenvío de la rama del estado lo corrige. Por eso el acceso de EveMove al proxy tiene que andar siempre; si se corta (por ejemplo, al cambiar la contraseña de su usuario), el cargador queda en 37 kW a los pocos minutos de cada POST, sin apoyo de la batería pero sin riesgo para la red.

**Nodos.** R4 es la cadena `2ndLife EveMove API`. En la cadena `2ndLife EMS`, la salida *Attributes Updated* del *Message Type Switch* va al nodo *To EveMove API*, que le pasa el mensaje. Por ahí entra el aviso de R3: cada vez que cambia `evse_limit_kw`, ThingsBoard manda a la cadena un mensaje de atributos actualizados con el valor nuevo, y en los metadatos el ámbito (`scope`) en que se guardó. También entran otros mensajes de atributos actualizados, por ejemplo cuando se cambia un atributo compartido a mano; el filtro los descarta.

1. **Filtro** (script): `return msg.evse_limit_kw != null && metadata.scope == "SERVER_SCOPE";`. No hace falta preguntar qué dispositivo es: a esta cadena solo llegan mensajes de dispositivos con el perfil `Battery Backed Charger`. De acá salen las dos ramas.

Rama de la API:

2. **Originator attributes**: trae a los metadatos los atributos de servidor `evemove_api_url`, `evemove_charge_box_id` y `evemove_charge_box_token`. ThingsBoard les agrega un prefijo según el ámbito (`ss_` para los de servidor); el nombre exacto se ve en el debug del nodo. Si falta alguno, sale por *Failure*, que va al mismo log y a la misma alarma que una falla del POST (paso 5): sin credenciales no hay envío, y así se ve.
3. **Script** (transformación): arma el cuerpo `{"chargeBoxId": metadata.ss_evemove_charge_box_id, "timestamp": <hora en ISO-8601>, "maxPowerKw": msg.evse_limit_kw}`.
4. **REST API Call**: POST a `${ss_evemove_api_url}` con los encabezados `Content-Type: application/json` y `X-API-Key: ${ss_evemove_charge_box_token}`. El token va en el encabezado, tomado de los metadatos, y nunca entra en el cuerpo del mensaje. Espera la respuesta hasta 5 s.
5. **Resultado**: la salida *Success* va a un log y a *Clear alarm* `EveMove API Write Fail`; la salida *Failure*, a un log y a *Create alarm* del mismo tipo (mayor). El POST sale cuando el límite cambia; si falla, lo reintenta la rama del estado (pasos 15 y 16) en la próxima consulta. Mientras tanto, EveMove puede leer el valor correcto del proxy.

Rama del proxy, desde el filtro del paso 1, para que nunca le lleguen las credenciales:

6. **Script**: `{"maxPowerKw": msg.evse_limit_kw}`, con tipo de mensaje `POST_ATTRIBUTES_REQUEST` y **metadatos vacíos**. El mensaje que llega de R3 trae en los metadatos `scope = SERVER_SCOPE`, y *Save attributes* usa ese valor antes que el ámbito configurado en el nodo: si se dejan, `maxPowerKw` se guarda en el proxy como atributo de servidor, y EveMove no lo puede leer con el token del proxy.
7. **Change Originator**: entidad relacionada por la relación `PowerLimitProxy`, dirección *From*.
8. **Save attributes**, ámbito compartido.

Rama del estado del cargador, que no depende de R3: cada 3 minutos consulta a EveMove el estado del cargador, lo guarda en el equipo para el dashboard y, si la potencia habilitada no coincide con `evse_limit_kw`, reenvía el POST.

9. **Generator** (*Consulta API status*): un mensaje cada 180 s, sin fin, con el equipo como originador. El originador es un dispositivo concreto (su ID queda en la exportación): al importar la cadena para otro equipo, elegirlo de nuevo en el nodo.
10. **Originator attributes**: `evemove_charge_box_id`, `evemove_charge_box_token`, `evemove_status_url` y `evse_limit_kw` a los metadatos.
11. **REST API Call** (*Call EVEMOVE status*): GET a `${ss_evemove_status_url}?chargeBoxId=${ss_evemove_charge_box_id}` con `X-API-Key`. Responde `{"chargeBoxId": …, "status": "Available", "enabledPowerKw": 37.0, "instantPowerKw": null, "energyDeliveredKwh": null}`: el estado OCPP, la potencia habilitada (para ver si el cargador aplica `maxPowerKw`) y, durante una sesión, la potencia instantánea y la energía entregada.
12. **Script** (TBEL): pasa la respuesta a los atributos `evemove_status`, `evemove_enabled_kw`, `evemove_instant_kw` y `evemove_session_kwh`, con 0 en lugar de los nulos. Los valores se calculan antes de armar el objeto: en TBEL, un ternario (`a ? b : c`) adentro de `{...}` se confunde con la separación entre clave y valor.
13. **Save attributes**, ámbito de servidor, solo cuando cambian y sin notificación de atributos actualizados: la consulta periódica no genera eventos que entren a la cadena EMS.
14. **Resultado**: *Success* del GET a *Clear alarm* `EveMove API Read Fail`; *Failure* del GET o de los atributos a *Create alarm* del mismo tipo (advertencia).
15. **Filtro** (*EveMove distinto?*, TBEL), desde *Success* del GET, con la respuesta tal como llega (el paso 12 vacía los metadatos): `msg.enabledPowerKw == null || Math.abs(msg.enabledPowerKw - parseFloat(metadata.ss_evse_limit_kw)) > 0.5`. La tolerancia cubre que el límite es entero y EveMove devuelve, por ejemplo, 37.0.
16. **Script** (*Pido reenvio*, TBEL), desde *True*: `{"evse_limit_kw": parseFloat(metadata.ss_evse_limit_kw)}` con metadatos vacíos, a la entrada del paso 2. Sigue el camino del POST, con su alarma, pero no pasa por la rama del proxy, que ya tiene el valor.

Con esto, un POST fallido (por ejemplo, con el cargador sin internet durante un corte) se corrige solo en 3 min como mucho, y se limpia la alarma. Si el cargador sigue sin conexión, el reenvío falla cada 3 min y la alarma queda activa, que es lo que corresponde. Si EveMove guardara un valor distinto del enviado (redondeo, un tope propio), el reenvío se repetiría cada 3 min sin alarma, porque cada POST sale bien; se nota en el dashboard si `evemove_enabled_kw` difiere de `evse_limit_kw` de forma sostenida.

La rama del estado es toda TBEL, y desde ella solo corre JavaScript (el paso 3) cuando hay un reenvío: las ejecuciones de JavaScript tienen un límite mensual propio, mucho menor, y la consulta corre 14.400 veces por mes.

**Debug.** Con el debug activado, ThingsBoard guarda los metadatos del mensaje en los eventos de los nodos, y entre ellos el token. Sirve para probar, pero en producción hay que apagarlo.

**Si EveMove no puede leer el valor** (ThingsBoard caído o sin respuesta), el cargador pasa a su valor fijo, que debería ser `safe_ongrid_kw` (36 kW). Es lo simétrico de R1, que cubre la caída del ESP32 pero no la de ThingsBoard. Ese valor no cubre la isla, que pide 25 kW (`safe_offgrid_kw`): EveMove no sabe si estamos en isla, y si se cae ThingsBoard tampoco puede enterarse. En ese caso acota el daño el límite local de descarga del ESP32 en isla, como en R1.

*A confirmar con EveMove:*

- Que bajen su valor fijo a 36 kW, como `safe_ongrid_kw` (hoy es 37, al que volvieron cuando no podían leer el proxy), y cuánto esperan antes de volver (se vieron 4 min).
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

`grid_import_kw` (40 kW típico) se fija a mano desde el dashboard de configuración. Si más adelante se quiere variar en el tiempo (por ejemplo, según la tarifa horaria), esta es la regla donde iría. Como `grid_import_kw` es una entrada de R3, cada cambio recalcula el límite del cargador.

### R7 — Alarmas

Se crean cuando la condición aparece y se limpian solas cuando desaparece.

Salvo `EMS Inactive` y `EveMove API Write Fail`, que salen de eventos y están en las cadenas de reglas (R1 y R4), se cargan con `thingsboard/tb_set_alarms.sh` (sección 2.3) como **reglas de alarma** de ThingsBoard 4.3 (*Alarms → Alarm rules*), asignadas al perfil del dispositivo: cada una tiene una condición de creación y una de limpieza sobre atributos o telemetría, y no lleva código. El tipo de la alarma es el nombre de la regla. No dependen del nodo *Device profile* de la cadena: se evalúan cuando se guardan los datos. Las reglas de alarma viejas del perfil (*Old* en la interfaz) no se usan.

Las alarmas que dependen de una key u otra van separadas, para que se vea cuál disparó. El sistema nuevo permite combinar keys distintas con O, así que se podrían unir si se prefiere.

| Alarma | Key (tipo) | Crea | Limpia | Severidad |
| --- | --- | --- | --- | --- |
| EMS Inactive | Evento de inactividad (R1, cadena de reglas) | Inactividad | Actividad | Crítica |
| EveMove API Write Fail | Resultado del POST (R4, cadena de reglas) | Falla | Éxito | Mayor |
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

**Modo seguro del ESP32.** La condición `active = true` evita que se dispare junto con `EMS Inactive`, que ya cubre ese caso. Si el ESP32 se pierde estando en modo seguro, la alarma queda activa hasta que vuelva y publique `sys_safe_mode = false`.

## 4. Dashboards

Dos dashboards que se usan a la vez, uno al lado del otro, sin repetir contenido:

- **Monitoreo** (`thingsboard/dashboard_monitoreo.json`): la operación normal, el que se vigila en el día a día.
- **Testing** (`thingsboard/dashboard_testing.json`): solo lo que hace falta para seguir el control durante las pruebas y que no está en el de monitoreo.

Ninguno edita parámetros: los atributos compartidos y de servidor se cambian a mano en la pestaña de atributos del dispositivo. Ambos se construyen exclusivamente con las keys de [telemetria.md](telemetria.md), de la sección 2.1 y de los campos calculados.

**Sin identificadores.** Los dashboards no llevan el identificador de ningún dispositivo: usan dos alias, *Equipo* (el dispositivo con el perfil `Battery Backed Charger`) y *Proxy EveMove* (el dispositivo llamado `2ndLife Proxy`). Se importan tal cual en cualquier cuenta, con `tb_set_dashboards.sh` o a mano. Con más de un equipo en el perfil, el alias *Equipo* toma uno; para ese caso habría que agregar un selector.

**Origen.** La primera versión se generó a partir del dashboard del firmware v1 (los widgets que tenía, con las keys de telemetria.md, sección 8) y de la configuración por defecto que trae ThingsBoard para la tabla de alarmas y el botón de comando. De ahora en más, el archivo es la exportación: después de cambiar un dashboard en ThingsBoard, se exporta y se reemplaza el archivo.

*Estado:* armados, falta cargarlos y revisarlos en ThingsBoard.

### 4.1 Monitoreo

| Panel | Contenido | Keys |
| --- | --- | --- |
| Estado | Indicadores | `active` (servidor), `off_grid`, `sys_safe_mode`, `bat_state`, `inv_running`, `inv_grid_tied`, `inv_shutdown`, `sys_thermal_state` |
| Salud de las fuentes | Indicadores verde/rojo | `bms_data_ok`, `inv_comm_ok`, `env_sensor_ok`, `gas_sensor_ok` |
| Protecciones | Indicadores | `prot_temp_high`, `prot_temp_critical`, `prot_gas`, `prot_soc_min`, `prot_soc_min_offgrid` |
| Alarmas activas | Tabla de alarmas | Alarmas de R7, `EMS Inactive`, `EveMove API Write Fail` |
| Potencias | Tres gauges | Inversor (`inv_p_kw`) y red (`grid_p_kw`), de −60 a 60 kW porque pueden ir en los dos sentidos; cargador (`evse_p_kw`, sección 4.3), de 0 a 60 kW |
| Potencias | Gráfico temporal | `grid_p_kw`, `inv_p_kw`, `evse_p_kw` |
| Potencias | Valores actuales | `grid_import_kw` (objetivo de red), `evse_limit_kw` (límite del cargador), `evse_p_kw` (lo que consume ahora) |
| Energía | Valores del período elegido | Suma de `energy_evse_kwh`, `energy_grid_kwh` y `energy_battery_kwh` (sección 4.3) en el período del dashboard |
| Batería | Valores actuales y nivel | `bms_soc_pct`, `bms_soh_pct`, `bms_voltage_v`, `bms_current_a` |
| Batería | Gráfico temporal | `bms_soc_pct`, `bms_current_a` |
| Red | Valores actuales | `grid_v_a`, `grid_v_b`, `grid_v_c`, `grid_i_a`, `grid_i_b`, `grid_i_c`, `grid_freq_hz` |
| Gabinete | Valores actuales | `env_temp_c`, `env_hum_pct` |
| Rearme | Botones de comando | RPC `reset_protection` con `{"target": "thermal"}` y con `{"target": "gas"}` |

El rearme va en este dashboard porque es una acción de la operación normal: después de un gas o una temperatura crítica alguien tiene que poder rearmar sin entrar a la configuración del dispositivo.

*A verificar:*
- En ThingsBoard, que las tarjetas de energía sumen en el período del dashboard. Si la versión de ThingsBoard no suma en una tarjeta de valor, se reemplazan por un gráfico de barras con agregación por día.

### 4.2 Testing

| Panel | Contenido | Keys |
| --- | --- | --- |
| Límite del cargador (R3, R4) | Valores y gráfico | `evse_mode`, `evse_limit_kw`, `evse_max_kw`; `maxPowerKw` del proxy, para comparar con lo enviado |
| Corrientes (R5 y resolvedor) | Gráfico temporal | Carga: `charge_current_a` (pedida), `bms_max_charge_a`, `inv_charge_limit_a` (aplicada). Descarga: `inv_max_discharge_a`, `bms_max_discharge_a`, `inv_discharge_limit_a` (aplicada) |
| Rampa | Gráfico temporal | `bms_cell_v_max`, `bms_cell_v_min`; referencias `V1`, `V2` |
| Temperaturas | Gráfico temporal | `bms_temp_cell_max_c`, `bms_temp_cell_min_c`, `env_temp_c`; referencias `cool_on_c`, `cool_pot_c`, `cool_critical_c` |
| Códigos | Valores actuales | `bms_fault`, `bms_alarm`, `bms_protection`, `inv_fault`, `inv_alarm`, `bms_charge_forbidden`, `bms_discharge_forbidden` |
| Eventos | Tabla de telemetría, lo más nuevo arriba | `sys_event` (telemetria.md, sección 3.6) |
| Configuración | Valores actuales | `sys_config_rejected`, `sys_fw_version`, `inv_fw_version`, `sys_can_reinits`, `sys_reset_reason`, `bms_charge_cutoff_v`, `bms_discharge_cutoff_v` |
| Reinicio | Botón de comando con confirmación | RPC `reboot` |
| Parámetros vigentes | Tabla de solo lectura | Atributos compartidos de telemetria.md, sección 5 |
| Inversor (opcionales) | Valores y gráfico | `inv_v_*`, `inv_i_*`, `inv_p_*_kw`, `inv_freq_hz`, `inv_q_kvar`, `inv_dc_v`, `inv_dc_a`, solo si el firmware se compila con los opcionales |

### 4.3 Energía

Tres campos calculados del perfil del dispositivo, cargados con `tb_set_calculated_fields.sh` (sección 2.3):

1. **Potencia del cargador** (campo *simple*, una fórmula): `evse_p_kw = grid_p_kw + inv_p_kw`. El cargador es el único consumo del sitio y no se mide; lo que consume es lo que da la red más lo que da el inversor, con los signos de telemetria.md, sección 1 (red positiva al importar, inversor positivo al entregar). Se guarda como telemetría con cada mensaje del inversor, que trae las dos keys juntas.
2. **Energías por hora** (*Time series data aggregation*): el promedio de cada potencia en cada hora, con el huso horario de Montevideo. Acepta datos que lleguen hasta 60 s después de cerrar la hora.
3. **Energía por tramo** (script): la energía de cada tramo entre dos mensajes del inversor, cada 15 s, que el dashboard suma en cualquier período.

| Key | Cálculo por hora | Para qué sirve |
| --- | --- | --- |
| `energy_evse_kwh` | promedio de `evse_p_kw` | Energía entregada al cargador |
| `energy_grid_kwh` | promedio de `grid_p_kw` | Energía tomada de la red |
| `energy_battery_kwh` | promedio de `inv_p_kw` | Energía aportada por la batería |

`evse_p_kw` existe como key porque la agregación solo acepta keys como entrada, no expresiones.

El promedio de la potencia en kW durante una hora es la energía de esa hora en kWh. El campo guarda un valor por hora como telemetría, y el dashboard los suma en el período elegido (hoy, el mes, desde siempre): esa suma es el acumulador.

Es para monitoreo, no para facturación, que se hace por otro lado. Si el ESP32 deja de publicar durante una hora, el promedio usa solo los datos que llegaron y el valor de esa hora puede quedar desviado.

Cada valor por hora se guarda con la hora en que empieza el intervalo, y recién cuando la hora cierra. Una tarjeta que suma estas keys en la última hora no encuentra datos (N/A), y la de "hoy" muestra el total hasta la última hora cerrada.

**Energía por tramo.** Para un valor en vivo, el campo *Energía por tramo* calcula, con cada mensaje del inversor, la energía del tramo desde el mensaje anterior, por trapecios: el promedio de la potencia al principio y al final del tramo por su duración.

| Key | Potencia que integra | Para qué sirve |
| --- | --- | --- |
| `energy_evse_step_kwh` | `grid_p_kw + inv_p_kw`, si es positiva | Energía entregada al cargador |
| `energy_grid_step_kwh` | `grid_p_kw`, si es positiva | Energía importada de la red |
| `energy_bat_charge_step_kwh` | `−inv_p_kw`, si `inv_p_kw` es negativa | Energía que entró al inversor para cargar la batería (lado de alterna, con las pérdidas del inversor) |
| `energy_bat_discharge_step_kwh` | `inv_p_kw`, si es positiva | Energía que entregó la batería (lado de alterna) |

- La energía de un período es la **suma** de los tramos del período: en el dashboard, agregación SUM con la ventana que se quiera (hoy, el mes, desde una fecha). No hay contador que poner en 0: el "desde cuándo" es la ventana.
- El mensaje anterior sale de un argumento *rolling* con los dos últimos valores de cada potencia (ventana de 2 min). El campo no lee su propia salida: ThingsBoard no actualiza los argumentos de un campo con lo que el propio campo escribe (se vio con el debug: un primer diseño con totales que se leían a sí mismos quedaba fijo en 0).
- Un tramo de más de 40 s (más de dos períodos de telemetría: ESP32 apagado o sin conexión) no se cuenta, para no atribuir la última potencia a todo el hueco. Tampoco un mensaje que traiga solo una de las dos potencias.
- Los valores se redondean a 9 decimales. ThingsBoard guarda como texto un número con más de 16 decimales, y las agregaciones (SUM, COUNT) ignoran el texto: sin redondear, una tarjeta sumaba solo una parte de los tramos.

## 5. Pendientes

- **Credenciales después del aviso de seguridad de ThingsBoard (31/12).** Rotar lo que podría haberse leído de la cuenta:
  - Token de la API de EveMove: pedido el 31/12. Cuando lo manden, confirmar que revocaron el viejo y cargar el nuevo a mano en `evemove_charge_box_token` (no con `tb_init_device.sh`, que pisa los atributos compartidos).
  - Contraseña del usuario de EveMove en ThingsBoard: pedido el 31/12 que la cambien.
  - Token del ESP32: cambiarlo en *Manage credentials* junto con el reflasheo de la placa con el token nuevo en `credentials.h`. Apenas se guarda, la placa queda desconectada (el cargador en modo seguro) hasta que tenga el firmware nuevo.
- **Autenticación de EveMove con JWT.** Hoy EveMove consulta el proxy con el usuario y la contraseña de un usuario de ThingsBoard de solo lectura. Acordar con ellos cómo lo hacen bien: login para obtener el JWT, renovación con el *refresh token* en lugar de guardar la contraseña en cada consulta, qué hacen si falla, y cómo se rota la contraseña sin cortar el servicio.
- Eficiencia del inversor en *Batería ofrecida* (0,95, fija en el script), con Sebastián.
- Defaults de las entradas de R5 (`calculated_fields.py`): hoy los parámetros de la rampa y `charge_current_a` tienen default, así que R5 calcula aunque falten. Revisar si los de la rampa se sacan, para que R5 no calcule con valores que nadie cargó.
- Con EveMove (R4): valor fijo de 36 kW si no pueden leer `maxPowerKw` (hoy 37) y límite local del cargador sin conexión.
- `V1` y `V2` según la hoja de datos de las celdas (R5).
- **R3 con el inversor apagado:** si el inversor responde por Modbus pero no está andando (`inv_running` = false, por ejemplo dormido), R3 igual suma la batería al límite y le promete al cargador potencia que no hay. Tratar `inv_running` = false como la pérdida de comunicación (`safe_ongrid_kw`, 0 en isla).
- **Energía por tramo:** al cargarlo, borrar a mano el campo viejo *Energías acumuladas* (el script no borra campos) y verificar con el debug que salga un tramo por mensaje del inversor, con valores coherentes con la potencia.
- **R5 al final de la carga.** El 23/12, cargando a 25 A cerca del 100 %, la celda más alta pasó un momento de `V2` (4,1 V): la rampa bajó la corriente, la celda se relajó y la corriente volvió a subir (demora del lazo: telemetría cada 15 s más la respuesta del inversor). Si se repite en operación normal: primero bajar `V1` (por ejemplo a 3,95 V); si no alcanza, en el script, subir despacio y bajar de inmediato, e histéresis en `V2`.
