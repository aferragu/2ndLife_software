#!/usr/bin/env python3
"""Alarm rules of the 2ndLife device profile (docs/thingsboard.md, R7).

ThingsBoard 4.3 alarm rules ("Alarm Rules 2.0"), stored as calculated
fields of type ALARM and saved with POST /api/alarm/rule. The JSON format
follows AlarmRuleDefinition in the ThingsBoard sources.

  alarms.py rules PROFILE_ID
      Reads on stdin the profile's current rules (the page that
      GET /api/alarm/rules/DEVICE_PROFILE/{id} returns) and prints one rule
      per line, ready to POST. A rule that already exists with the same name
      keeps its id and version, so it is updated instead of duplicated.

  alarms.py strip-legacy
      Reads a device profile on stdin and prints it without the legacy
      profile alarm rules ("Old" in the UI) that have one of these alarm
      types. Other legacy rules are kept.

ESP32 inactivo is not here: it comes from the inactivity event, in the rule
chain (R1).
"""
import json
import sys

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


CLIENT, SERVER = "CLIENT_SCOPE", "SERVER_SCOPE"


def argument(kind, key):
    if kind == TS:
        return {"refEntityKey": {"key": key, "type": "TS_LATEST"}}
    scope = SERVER if key == "active" else CLIENT
    return {"refEntityKey": {"key": key, "type": "ATTRIBUTE", "scope": scope}}


def condition_filter(kind, key, operation, value):
    if isinstance(value, bool):
        value_type, predicate = "BOOLEAN", {"type": "BOOLEAN"}
    elif isinstance(value, (int, float)):
        value_type, predicate = "NUMERIC", {"type": "NUMERIC"}
        value = float(value)
    else:
        value_type, predicate = "STRING", {"type": "STRING", "ignoreCase": False}
    predicate.update({"operation": operation, "value": {"staticValue": value}})
    return {"argument": key, "valueType": value_type, "operation": "AND",
            "predicates": [predicate]}


def rule(conditions):
    return {
        "condition": {
            "type": "SIMPLE",
            "expression": {
                "type": "SIMPLE",
                "operation": "AND",
                "filters": [condition_filter(*c) for c in conditions],
            },
        },
    }


def definition(profile_id, alarm_type, severity, create, clear):
    arguments = {}
    for kind, key, _, _ in create + clear:
        arguments[key] = argument(kind, key)
    return {
        "entityId": {"entityType": "DEVICE_PROFILE", "id": profile_id},
        "name": alarm_type,
        "configuration": {
            "type": "ALARM",
            "arguments": arguments,
            "createRules": {severity: rule(create)},
            "clearRule": rule(clear),
            "propagate": False,
            "propagateToOwner": False,
            "propagateToOwnerHierarchy": False,
            "propagateToTenant": False,
            "propagateRelationTypes": None,
        },
        "additionalInfo": {"description": "2ndLife, docs/thingsboard.md R7"},
    }


def cmd_rules(profile_id):
    page = json.load(sys.stdin)
    existing = {r["name"]: r for r in page.get("data", [])}
    updated = 0
    for a in ALARMS:
        d = definition(profile_id, *a)
        old = existing.get(d["name"])
        if old:
            d["id"] = old["id"]
            d["version"] = old.get("version")
            d["debugSettings"] = old.get("debugSettings")
            updated += 1
        print(json.dumps(d, ensure_ascii=False))
    sys.stderr.write("  reglas de alarma: %d (%d se actualizan, %d nuevas)\n"
                     % (len(ALARMS), updated, len(ALARMS) - updated))


def cmd_strip_legacy():
    profile = json.load(sys.stdin)
    data = profile.get("profileData") or {}
    current = data.get("alarms") or []
    ours = {a[0] for a in ALARMS}
    kept = [a for a in current if a.get("alarmType") not in ours]
    data["alarms"] = kept
    profile["profileData"] = data
    sys.stderr.write("  reglas viejas del perfil: %d de las nuestras se borran, %d se conservan\n"
                     % (len(current) - len(kept), len(kept)))
    json.dump(profile, sys.stdout, ensure_ascii=False)


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "rules":
        cmd_rules(sys.argv[2])
    elif len(sys.argv) == 2 and sys.argv[1] == "strip-legacy":
        cmd_strip_legacy()
    else:
        sys.exit("uso: alarms.py rules PROFILE_ID | alarms.py strip-legacy")


if __name__ == "__main__":
    main()
