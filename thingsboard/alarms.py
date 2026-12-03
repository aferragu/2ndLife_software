#!/usr/bin/env python3
"""Alarm rules of the 2ndLife device profile (docs/thingsboard.md, R7).

Reads a ThingsBoard device profile (JSON, as GET /api/deviceProfile/{id}
returns it) on stdin and writes it on stdout with these alarm rules in
profileData.alarms. Rules with one of these alarm types are replaced; any
other rule of the profile is kept. A summary goes to stderr.

ESP32 inactivo is not here: it comes from the inactivity event, in the rule
chain (R1).
"""
import json
import sys
import unicodedata

ATTR, TS = "ATTRIBUTE", "TIME_SERIES"


def eq(key, value, kind=ATTR):
    return (kind, key, "EQUAL", value)


def ne(key, value, kind=ATTR):
    return (kind, key, "NOT_EQUAL", value)


def contains(key, value, kind=ATTR):
    return (kind, key, "CONTAINS", value)


def not_contains(key, value, kind=ATTR):
    return (kind, key, "NOT_CONTAINS", value)


# (alarm type, severity, create conditions, clear conditions).
# Conditions in one list are combined with AND.
ALARMS = [
    ("Gas", "CRITICAL", [eq("prot_gas", True)], [eq("prot_gas", False)]),
    ("Temperatura crítica", "CRITICAL",
     [eq("prot_temp_critical", True)], [eq("prot_temp_critical", False)]),
    ("SOC bajo en isla", "MAJOR",
     [eq("prot_soc_min_offgrid", True)], [eq("prot_soc_min_offgrid", False)]),
    ("Temperatura alta", "MAJOR",
     [eq("prot_temp_high", True)], [eq("prot_temp_high", False)]),
    ("Sistema en isla", "MAJOR", [eq("off_grid", True)], [eq("off_grid", False)]),
    ("Falla del inversor", "MAJOR", [eq("inv_fault", 1, TS)], [eq("inv_fault", 0, TS)]),
    ("Falla del BMS", "MAJOR", [ne("bms_fault", 0, TS)], [eq("bms_fault", 0, TS)]),
    ("Protección del BMS", "MAJOR",
     [ne("bms_protection", 0, TS)], [eq("bms_protection", 0, TS)]),
    ("Sin comunicación con el inversor", "MAJOR",
     [eq("inv_comm_ok", False)], [eq("inv_comm_ok", True)]),
    ("Dato del BMS inválido", "MAJOR",
     [eq("bms_data_ok", False)], [eq("bms_data_ok", True)]),
    ("SOC mínimo", "MINOR", [eq("prot_soc_min", True)], [eq("prot_soc_min", False)]),
    # active is the server attribute ThingsBoard keeps: avoids firing
    # together with "ESP32 inactivo".
    ("Modo seguro del ESP32", "MINOR",
     [eq("sys_safe_mode", True), eq("active", True)], [eq("sys_safe_mode", False)]),
    ("Sensor ambiente caído", "MINOR",
     [eq("env_sensor_ok", False)], [eq("env_sensor_ok", True)]),
    ("Detector de gas sin respuesta", "MINOR",
     [eq("gas_sensor_ok", False)], [eq("gas_sensor_ok", True)]),
    # sys_config_rejected is "key=value (reason)" or empty.
    ("Configuración rechazada", "WARNING",
     [contains("sys_config_rejected", "=")], [not_contains("sys_config_rejected", "=")]),
    ("Alarma del inversor", "WARNING", [eq("inv_alarm", 1, TS)], [eq("inv_alarm", 0, TS)]),
    ("Alarma del BMS", "WARNING", [ne("bms_alarm", 0, TS)], [eq("bms_alarm", 0, TS)]),
]


def condition(kind, key, operation, value):
    if isinstance(value, bool):
        value_type, predicate = "BOOLEAN", {"type": "BOOLEAN"}
    elif isinstance(value, (int, float)):
        value_type, predicate = "NUMERIC", {"type": "NUMERIC"}
    else:
        value_type, predicate = "STRING", {"type": "STRING", "ignoreCase": False}
    predicate.update({
        "operation": operation,
        "value": {"defaultValue": value, "userValue": None, "dynamicValue": None},
    })
    return {"key": {"type": kind, "key": key}, "valueType": value_type,
            "value": None, "predicate": predicate}


def rule(conditions):
    return {
        "condition": {"condition": [condition(*c) for c in conditions],
                      "spec": {"type": "SIMPLE"}},
        "schedule": None,
        "alarmDetails": None,
        "dashboardId": None,
    }


def slug(text):
    ascii_text = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode()
    return "".join(c if c.isalnum() else "-" for c in ascii_text.lower())


def alarm(alarm_type, severity, create, clear):
    return {
        "id": "2ndlife-" + slug(alarm_type),
        "alarmType": alarm_type,
        "createRules": {severity: rule(create)},
        "clearRule": rule(clear),
        "propagate": False,
        "propagateToOwner": False,
        "propagateToTenant": False,
        "propagateRelationTypes": None,
    }


def main():
    profile = json.load(sys.stdin)
    data = profile.setdefault("profileData", {}) or {}
    profile["profileData"] = data
    current = data.get("alarms") or []
    ours = {a[0] for a in ALARMS}
    kept = [a for a in current if a.get("alarmType") not in ours]
    replaced = len(current) - len(kept)
    data["alarms"] = kept + [alarm(*a) for a in ALARMS]
    sys.stderr.write("perfil %s: %d reglas de alarma nuestras (%d reemplazadas, %d nuevas), "
                     "%d de otras se conservan\n"
                     % (profile.get("name"), len(ALARMS), replaced, len(ALARMS) - replaced,
                        len(kept)))
    json.dump(profile, sys.stdout, ensure_ascii=False)


if __name__ == "__main__":
    main()
