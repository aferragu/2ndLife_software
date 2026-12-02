#pragma once
// Plantilla de credenciales.
// Copiar como include/credentials.h y completar con los valores reales.
// include/credentials.h está en .gitignore: nunca se sube al repositorio.

#define WIFI_SSID        "nombre-de-la-red"
#define WIFI_PASSWORD    "contraseña-de-la-red"
#define TB_ACCESS_TOKEN  "token-del-dispositivo-en-thingsboard"

// Token de un dispositivo de prueba en ThingsBoard, para la prueba de banco
// hil_mqtt: publica datos inventados y no tiene que ensuciar el dispositivo real.
#define TB_TEST_ACCESS_TOKEN "token-del-dispositivo-de-prueba"
