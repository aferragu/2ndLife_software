# EMS original del fabricante

Qué hace el EMS de SinoSoar (ENEMS) con el inversor por Modbus, según las capturas tomadas en el banco, y qué se aprendió de las pruebas. Es la referencia para los valores que replica el firmware (por ejemplo, los defaults de configuración del inversor en [telemetria.md](telemetria.md), sección 5.4).

Este documento reúne análisis hechos en conversaciones anteriores. Los archivos de captura no están en el repositorio; los valores de abajo son los que se extrajeron de ellos.

## 1. Fuentes

| Fuente | Qué es | Confiabilidad |
| --- | --- | --- |
| `prueba_modbus.pcapng` | Tráfico Modbus RTU crudo, unos 55 s, 2076 paquetes. EMS del fabricante | Alta: se decodificó trama por trama |
| `Test 00 Inicialización.txt` (y `Test 00_1`) | Log de un sniffer, unos 67 s (13:37:59 a 13:39:06). EMS del fabricante | Media: ver nota |
| `Test 01` a `Test 07.txt` | Logs del mismo sniffer durante las pruebas de la sección 5 | Media |
| `Inicializacion_20052026_1450.txt` | Log de otra herramienta | Baja: las líneas de eco aparecen corridas (cada "Write addr: X" seguido de un eco de otra dirección). El `.pcapng` muestra que el eco real coincide; es un defecto del registrador |
| Planilla de pruebas | Resultados anotados a mano de los tests 1 a 7 | Ver sección 5 |
| `Sniffeo_Debugging_04122026.txt` | Log del mismo sniffer, unos 86 s en dos tramos (antes y después de reiniciar el EMS). EMS del fabricante, con el inversor **sin responder** | Media para lo que escribe el EMS; los tiempos no sirven (sección 9) |

## 2. Escrituras del EMS

El EMS **reescribe la configuración en cada ciclo**, no solo al arrancar. Usa siempre la función 0x06 (un registro por escritura).

### 2.1 Configuración (cada ciclo, unos 1 s)

| Registro | Valor | Significado | Observación |
| --- | --- | --- | --- |
| 763 | 1500 | Corriente máxima de descarga DC: 150 A | |
| 764 | 0 | Corriente máxima de carga DC | En `Test 00` es 0. Un análisis anterior lo registró en 1500; ver sección 6 |
| 341 | 1 | Control de potencia activa por fase | La tabla indica 0 por defecto |
| 652 | 0 | Interruptor de PV | La tabla dice que solo acepta 1 o 2 |
| 795 | 0 | | Nombre ambiguo en la tabla |
| 656 | 0 | Interruptor DC/DC | La tabla dice que solo acepta 1 o 2 |
| 873 | 1 | Bit 0: anti-reflujo (autoconsumo) | Habilita el control de potencia de red por el 353 |
| 353 | Ver 2.3 | Potencia de red | |
| 650 | 1 | Encendido | Se escribe en cada ciclo, al final de la secuencia |

### 2.2 Modo BMS por EMS (cada 10 s)

Solo en `Test 00`. No aparecen en `prueba_modbus.pcapng`.

| Registro | Valor | Significado |
| --- | --- | --- |
| 329 | 1 | El inversor toma los datos de batería del bloque 6000 (esclavo) |
| 334 | 1 | Potencia limitada según los datos de batería |
| 351 | 2 | Regulación de potencia en isla. El valor 2 **no está documentado**: la tabla solo define 0 y 1 |

Los tres se reescriben exactamente cada 10 s, el mismo valor por defecto del timeout de BMS del inversor (registro 324). Probablemente el EMS los reafirma por si el inversor los pierde.

### 2.3 Potencia de red (registro 353)

| Captura | Valores |
| --- | --- |
| `prueba_modbus.pcapng` | Siempre 65535 (−1 como int16), en las 111 escrituras. Significado no confirmado: posiblemente un valor especial |
| `Test 00` | 0 durante los primeros 34 s; desde las 13:38:45 pasa a 20 (2,0 kW) y queda fijo |

### 2.4 Datos de batería (bloque 6000)

| Captura | Valores |
| --- | --- |
| `prueba_modbus.pcapng` | **No escribe** el bloque. Lo lee (6000, 23 registros, cada unos 0,7 s) y devuelve todo en cero |
| `Test 00` | Escribe en cada ciclo `6003 = 1000` (SOC 100,0 %), `6005 = 0` (carga máxima 0 A), `6006 = 1500` (descarga máxima 150 A). Valores redondos y constantes: probablemente cargados a mano en el EMS para simular la batería |

Las dos capturas corresponden a configuraciones distintas del EMS: el bloque 6000 se escribe solo cuando está activo el modo de 2.2 (329 = 1, 334 = 1).

Escalas que confirma `Test 00`: SOC en 0,1 % (1000 = 100 %), corrientes en 0,1 A.

## 3. Lecturas del EMS

En cada ciclo:

| Registro | Cantidad | Contenido |
| --- | --- | --- |
| 0 | 22 | Versiones de firmware |
| 17 | | |
| 32 | 1 | Estado |
| 50 | 6 | Incluye el 52 (presencia de red) |
| 100 | 50 | Mediciones AC del inversor |
| 150 | 50 | Mediciones de red (incluye 170–192) |
| 317 | 51 | Configuración (no identificado en detalle) |
| 650 | | |
| 757 | 36 | Configuración (no identificado en detalle) |
| 840 | 39 | No identificado |
| 6000 | 23 | Bloque de datos de batería |

## 4. Secuencia de arranque

Orden observado: configuración (763, 764, 341, 652, 795, 656, 873), 353, y **650 = 1 al final**. En `Test 00`, 329/334/351 se escriben cerca de los segundos 9 y 39 y luego cada 10 s.

## 5. Pruebas en el banco

Pruebas hechas con el EMS del fabricante, inversor SP60 y pack de unos 350 V. Las columnas de la planilla se transcriben con sus encabezados originales (potencias en kW); la columna "353 en el log" sale de los logs `Test 01` a `Test 07`. En la planilla, Pot BAT positiva es descarga y Pot red positiva es importación.

| Test | Pot grid (EMS) | 353 en el log | SOC set (EMS) | Pot BAT | SOC | Pot Load | Pot red | Obs |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 5 | +5,0 | 50 | 6,3 | 99 | 1,5 | −5 | Descarga BESS |
| 2 | −3 | −3,0 | 80 | −1,2 | 60 | 1,5 | 3 | Carga BESS |
| 3 | −3 | −3,0 | 80 | 0 | 60 | 4 | 3 | Descansa la batería. Se sube de 1,5 a 4 kW la potencia consumida. Al desconectar las cargas, la batería vuelve a cargar a 1,2 kW (cargas 1,5 kW) |
| 4 | −3 | **0** | 80 | 1,5 | 100 | 1,5 | 0 | Descarga BESS |
| 5 | −3 | **0** | 80 | 4 | 100 | 4 | 0 | Descarga BESS |
| 6 | 3 | **0** | 80 | 0 | 50 | 1,5 | 1,5 | |
| 7 | 3 | **0** | 80 | 0 | 50 | 4 | 4 | |

Datos de los logs que completan la planilla: en el test 3, `6003 = 600` (60,0 %, coincide con la columna SOC) y `6006 = 0` (descarga bloqueada, por eso la batería "descansa"); en los tests 6 y 7 la descarga también está bloqueada con `6006 = 0`.

En los tests 4 a 7 el log muestra 353 = 0, no el valor de la planilla; los resultados son coherentes con 353 = 0. Probablemente el setpoint no se volvió a cargar entre pruebas. Esos cuatro tests no sirven para sacar conclusiones sobre el 353.

## 6. Conclusiones

**Confirmado:**

- **Signo del 353:** negativo = tomar de la red. El signo del setpoint es opuesto al de la potencia de red medida (tests 1 a 3). Validado después en el banco con 5 kW: la red no supera el setpoint y, con 1,5 kW de carga, el resto va a la batería.
- **Reparto red/batería:** con el 353 fijo, el inversor reparte solo. Si la carga supera el setpoint, la batería aporta la diferencia; si es menor, el excedente carga la batería (test 3).
- **El bloque 6000 se puede escribir**, con 329 = 1 y 334 = 1.
- **Los límites de corriente del bloque 6000 actúan:** con 6006 = 0 la batería no descarga (tests 3, 6 y 7).

**Hallazgo importante: límites de potencia (6007 y 6008).** En una prueba con 353 alto, la batería no cargaba más de unos 10 kW (unos 28 A a 350 V), aunque 6005 permitía más. El bloque 6000 tiene además límites de **potencia**: 6007 (carga máxima, 0,1 kW) y 6008 (descarga máxima, 0,1 kW). El firmware no los escribía, y el inversor se quedaba con un valor remanente. Se descartó que fuera la curva de derateo por tensión del SP60: a 350 V permite unos 50 kW. Hay que escribirlos, calculados como corriente máxima del BMS × tensión del pack, o con un valor que no limite.

**A confirmar:**

- 764: 0 en `Test 00` y 1500 en un análisis anterior. Con 0, la carga igual quedó limitada por 6005, lo que sugiere que el inversor no usa el 764 en este modo.
- 353 = −1 constante en `prueba_modbus.pcapng`: significado.
- 351 = 2: valor no documentado.
- Se observó que, después de escribir el 353, podría hacer falta forzar algún registro de la serie 700 para que el valor se aplique. No se identificó cuál ni se encontró en la tabla.
- 795: la tabla lo nombra de forma distinta según la columna.

## 7. Impacto en el diseño

- Los valores por defecto de la configuración del inversor (`inv_cfg_*`) replican la sección 2.1.
- La configuración (los registros de 2.1 que no son de control, y los de 2.2) se escribe una vez y no se refresca; ver la sección 8.
- 6007 y 6008 se escriben siempre en el pasamanos con valores fijos de referencia del pack (`bat_max_charge_kw`, `bat_max_discharge_kw`, 50 kW por defecto, *a confirmar con Sebastián*). El control se hace por corriente; estos límites son un respaldo. En la prueba de banco quedó un valor remanente de 10 kW porque el firmware v1 no los escribía.
- 329 y 334 ya los escribía el firmware v1; 351 = 2 se agrega a la configuración fija.

## 8. Diferencias con el EMS original

Lo que el firmware hace distinto de lo que muestran las capturas. Si algo falla en el equipo, son los primeros lugares donde mirar.

| Qué | EMS original | Firmware v2 | Por qué |
| --- | --- | --- | --- |
| Configuración (341, 652, 795, 656, 873) | En cada ciclo | Al arrancar, al cambiar, y toda de nuevo cuando el inversor vuelve a responder después de estar caído | El inversor la guarda: reescribirla no hace falta. Si la pierde, volver al refresco periódico |
| 329, 334, 351 | Cada 10 s | Igual que el resto de la configuración | Ídem |
| Encendido (650) | `650 = 1` en cada ciclo | 650 o 651 al cambiar, y refresco cada 5 s | Menos escrituras; el apagado por protección necesita 651 |
| Control (763, 764, 353, 6003, 6005, 6006) | En cada ciclo | Al cambiar, y refresco cada 5 s | Menos escrituras por segundo |
| Bloque de batería | Solo 6003, 6005 y 6006 | Completo, de 6000 a 6010 (tensión, corriente, temperatura, SOC, SOH, corrientes y potencias máximas, cortes) | Prueba de un pasamanos más completo; si el inversor se comporta raro, se vuelve a los tres registros del EMS original. El signo de 6001 (positivo = carga) está sin verificar |
| 6007 y 6008 | No los escribe | Siempre, con `bat_max_charge_kw` y `bat_max_discharge_kw` | En el banco quedó un remanente de 10 kW (sección 7) |
| 655 (pase automático a isla) | No lo escribe | Siempre 0 (automático) | v1 lo dejó en 1 en el banco, y el inversor guarda el valor |
| 324, 331, 339 (timeouts de BMS y EMS) | No los escribe | Como el resto de la configuración | Protección si el ESP32 deja de escribir (estados.md, 4.3) |
| 758 (modo de despacho) | No lo escribe | Como el resto de la configuración, `inv_cfg_grid_sched_mode` | Lo configuraba v1 |

## 9. Captura del 4 de diciembre (inversor sin responder)

Captura tomada mientras el inversor no respondía a nadie, ni al EMS original; probablemente por una resistencia de terminación de más en el bus. En los 86 s no hay ninguna respuesta del inversor: el EMS manda cada pedido, espera su timeout (unos 100 ms) y sigue. La única línea "Slave" del log es un error del sniffer: en la función 06 el pedido y la respuesta son idénticos y el registrador no puede distinguirlos.

**Lo que coincide con las secciones 2 a 4:**

- Reescribe la configuración en cada ciclo: 341 = 1, 652 = 0, 795 = 0, 656 = 0.
- 329 = 1, 334 = 1 y 351 = 2, periódicos.
- Bloque de batería: escribe solo 6003, 6005 y 6006.
- Orden del ciclo: 6003, 6005, 6006, 763, 764, 341, 652, 873, 795, 656 y, cuando aparece, 650 = 1 al final.
- Lee los mismos bloques de la sección 3.

**Lo que cambia:**

| Qué | Antes | 4 de diciembre | Comentario |
| --- | --- | --- | --- |
| 873 | 1 (bit 0) | **4 (bit 2)** | Según la tabla V2.0, que es la del firmware instalado en el inversor: bit 0 = anti-reflujo, bit 1 = arranque automático de PV; **el bit 2 no está definido**. El anti-reflujo queda apagado |
| 353 | En cada ciclo | **No lo escribe** | Coherente con el anti-reflujo apagado: es el que habilita el control de la potencia de red por el 353 (sección 2.1). La tabla V2.0 no lo dice explícitamente; la V3.0 sí (con el bit 0 en 0, el 353 no se usa) |
| 763 | 1500 (150 A) | 810 (81 A) | |
| 764 | 0 | 240 (24 A) | Igual al 6005: el EMS pasa al 764 el límite de carga del bloque de batería, como hace el firmware v2 |
| 6003, 6005, 6006 | 1000, 0, 1500 | 550, 240, 1500 | SOC 55,0 %, carga 24 A, descarga 150 A |
| Lectura del 0 | 22 registros | 16 registros | |
| Lecturas del 17 y del 650 | Sin cantidad registrada | 5 y 12 registros | Completa la tabla de la sección 3 |
| 650 = 1 | En cada ciclo | Recién a los 20 s del primer tramo y a los 28 s del reinicio del EMS; después, en cada ciclo | Puede ser por la falta de respuestas; no alcanza para sacar conclusiones |

**Tiempos:** el ciclo dura 1,3 a 1,4 s y 329/334/351 se repiten cada unos 13 s, contra 1 s y 10 s en las capturas anteriores. Es el efecto de esperar el timeout en cada pedido sin respuesta: no indica un cambio en el EMS.

**Para el firmware:** nada que cambiar. El firmware escribe 873 = `inv_cfg_anti_backflow` (1 por defecto) y controla la red con el 353, que es el modo de las capturas anteriores. El EMS quedó en este modo probablemente por una prueba puntual; si se vuelve a usar como referencia, conviene volverlo a 873 = 1 para que las capturas sean comparables.

**Sobre las tablas:** el inversor tiene instalado el firmware de la tabla V2.0 (`PCS Modbus Communication Protocol_2V2.0`). La V3.0 (`SinoSoar PCSmodbus Communication Protocol V3.0`) es posterior y redefine bits del 873 (cambio V2.2.1); sirve como pista, pero lo que vale es la V2.0.

