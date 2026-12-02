# 2ndLife

Firmware del gateway ESP32 del sistema 2ndLife: batería de segunda vida (BMS Pylontech), inversor SinoSoar y cargador EveMove, operado desde ThingsBoard.

## Documentación

- [docs/arquitectura.md](docs/arquitectura.md): responsabilidades, decisiones y protecciones.
- [docs/estados.md](docs/estados.md): modelo de estados del ESP32.
- [docs/telemetria.md](docs/telemetria.md): contrato de datos con ThingsBoard.
- [docs/thingsboard.md](docs/thingsboard.md): reglas y dashboards de ThingsBoard.
- [docs/firmware.md](docs/firmware.md): organización del firmware y plan de trabajo.
- [docs/ems_original.md](docs/ems_original.md): qué hace el EMS del fabricante según las capturas Modbus.
- [docs/hardware_connection.md](docs/hardware_connection.md): qué va en cada pin del ESP32 y cómo se cablea cada módulo.
- [docs/banco.md](docs/banco.md): pruebas de banco, un periférico por vez.

## Compilar

Requiere [PlatformIO](https://platformio.org/).

1. Copiar `include/credentials.example.h` como `include/credentials.h` y completar los datos reales. Ese archivo no se sube al repositorio.
2. Compilar y cargar: `pio run -e esp32 -t upload`.
3. Monitor serie: `pio device monitor`.

## Pruebas

Las pruebas de la lógica corren en la PC, sin hardware: `pio test -e native`.

La CI de GitHub compila el firmware y corre las pruebas en cada push y PR.

## Versiones

- `v1`: firmware original del proyecto, antes de la reescritura.
