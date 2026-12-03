#!/usr/bin/env python3
"""Calculated fields of the 2ndLife device profile (docs/thingsboard.md).

ThingsBoard 4.3 calculated fields of type SCRIPT (TBEL), saved with
POST /api/calculatedField. The JSON format follows CalculatedField and
ScriptCalculatedFieldConfiguration in the ThingsBoard sources. A field is
recalculated whenever one of its arguments changes.

  calculated_fields.py tests
      Prints the script test cases, one per line: the body that
      POST /api/calculatedField/testScript expects, the expected value, the
      output key and the field name, separated by tabs.

  calculated_fields.py fields PROFILE_ID
      Reads on stdin the profile's current calculated fields (the page that
      GET /api/DEVICE_PROFILE/{id}/calculatedFields returns) and prints one
      field per line, ready to POST. A field that already exists with the
      same name keeps its id and version, so it is updated.
"""
import json
import sys

# --- R5: charge current ramp ------------------------------------------------
#
# Inputs: the highest cell voltage and the SOC (BMS telemetry), the ramp
# parameters (server attributes) and the current already sent (shared
# attribute). Output: the shared attribute charge_current_a, which
# ThingsBoard pushes to the ESP32.
#
# Within the deadband the script returns the value already sent, and the
# output only writes on value change, so nothing is sent. The plateau values
# (0, I_MIN, I_MAX) are always sent, so the current settles exactly on them.
R5_SCRIPT = """\
var v = bms_cell_v_max;
var target;
if (bms_soc_pct >= 100) {
    target = 0;
} else if (v <= V1) {
    target = I_MAX;
} else if (v >= V2 || V2 <= V1) {
    target = I_MIN;
} else {
    target = I_MAX * (V2 - v) / (V2 - V1);
    if (target < I_MIN) {
        target = I_MIN;
    }
}
target = Math.round(target * 10) / 10.0;
var plateau = target == 0 || target == I_MIN || target == I_MAX;
if (!plateau && Math.abs(target - charge_current_a) < charge_current_deadband_a) {
    return {"charge_current_a": charge_current_a};
}
return {"charge_current_a": target};
"""

# --- R3: charger power limit -------------------------------------------------
#
# How much the charger may take, in kW: evse_limit_kw, a server attribute.
# Every change is also sent to the rule chain (attributes updated), where R4
# posts it to EveMove as maxPowerKw and copies it to the proxy device.
#
# The first row that applies wins (docs/thingsboard.md, R3):
#   inverter shut down by a protection     -> 0
#   ESP32 lost or never seen (SAFE)        -> safe_offgrid_kw if the last
#                                             state was island, else safe_ongrid_kw
#   island                                 -> min(safe_offgrid_kw, battery)
#   high temperature                       -> grid_import_kw (battery rests)
#   normal                                 -> min(evse_max_kw, grid_import_kw + battery)
# battery = what the battery can deliver on the AC side right now: the
# discharge limit the ESP32 writes to the inverter (763), which already
# includes the BMS, the configured cap, the SOC floor and the island cap,
# times the pack voltage, times the inverter efficiency.
#
# The result is rounded down to a whole kW: it never promises more than is
# available, and small voltage changes do not send a new limit to EveMove
# with every telemetry message.
R3_EFFICIENCY = 0.95  # DC -> AC, to be confirmed with Sebastian
R3_SCRIPT = """var limit;
if (inv_shutdown == true) {
    limit = 0;
} else if (evse_mode != "NORMAL") {
    limit = off_grid == true ? safe_offgrid_kw : safe_ongrid_kw;
} else {
    var battery_kw = inv_discharge_limit_a * bms_voltage_v / 1000 * %s;
    if (battery_kw < 0) {
        battery_kw = 0;
    }
    if (off_grid == true) {
        limit = Math.min(safe_offgrid_kw, battery_kw);
    } else if (prot_temp_high == true) {
        limit = grid_import_kw;
    } else {
        limit = grid_import_kw + battery_kw;
    }
}
limit = Math.min(limit, evse_max_kw);
if (limit < 0) {
    limit = 0;
}
return {"evse_limit_kw": Math.floor(limit) * 1.0};
""" % R3_EFFICIENCY

TS, SERVER, SHARED, CLIENT = "TS_LATEST", "SERVER_SCOPE", "SHARED_SCOPE", "CLIENT_SCOPE"

FIELDS = [
    {
        "name": "R3 Límite del cargador",
        "description": "docs/thingsboard.md R3: evse_limit_kw, lo que puede consumir el cargador",
        "script": R3_SCRIPT,
        # Defaults: with the ESP32 never seen, the limit is the safe one.
        "arguments": {
            "evse_mode": ("ATTRIBUTE", SERVER, "SAFE"),
            "inv_shutdown": ("ATTRIBUTE", CLIENT, "false"),
            "off_grid": ("ATTRIBUTE", CLIENT, "false"),
            "prot_temp_high": ("ATTRIBUTE", CLIENT, "false"),
            "grid_import_kw": ("ATTRIBUTE", SHARED, "35"),
            "safe_ongrid_kw": ("ATTRIBUTE", SHARED, "35"),
            "safe_offgrid_kw": ("ATTRIBUTE", SHARED, "25"),
            "inv_discharge_limit_a": (TS, None, "0"),
            "bms_voltage_v": (TS, None, "0"),
            "evse_max_kw": ("ATTRIBUTE", SERVER, "60"),
        },
        "output_key": "evse_limit_kw",
        "output_scope": SERVER,
        "notify_rule_chain": True,
        "tests": [
            # battery: 90 A x 350 V x 0.95 = 29.9 kW; 40 + 29.9 > 60
            ({}, 60.0),
            # 30 A x 350 V x 0.95 = 9.98 kW; 40 + 9.98 = 49.98 -> 49
            ({"inv_discharge_limit_a": 30}, 49.0),
            # BMS invalid or SOC floor: the ESP32 writes 0, grid only
            ({"inv_discharge_limit_a": 0}, 40.0),
            ({"prot_temp_high": True}, 40.0),
            ({"evse_max_kw": 30}, 30.0),
            # island, discharge capped by the ESP32 at 25 kW / 350 V = 71.4 A:
            # 71.4 x 350 x 0.95 = 23.7 kW
            ({"off_grid": True, "inv_discharge_limit_a": 71.4}, 23.0),
            ({"off_grid": True, "inv_discharge_limit_a": 0}, 0.0),
            ({"inv_shutdown": True}, 0.0),
            ({"evse_mode": "SAFE"}, 35.0),
            ({"evse_mode": "SAFE", "off_grid": True}, 25.0),
            ({"evse_mode": "SAFE", "inv_shutdown": True}, 0.0),
        ],
        "test_defaults": {
            "evse_mode": "NORMAL", "inv_shutdown": False, "off_grid": False,
            "prot_temp_high": False, "grid_import_kw": 40.0, "safe_ongrid_kw": 35.0,
            "safe_offgrid_kw": 25.0, "inv_discharge_limit_a": 90.0, "bms_voltage_v": 350.0,
            "evse_max_kw": 60.0,
        },
    },
    {
        "name": "R5 Rampa de corriente de carga",
        "description": "docs/thingsboard.md R5: charge_current_a según la celda más alta",
        "script": R5_SCRIPT,
        # name: (key type, scope, default value)
        "arguments": {
            "bms_cell_v_max": (TS, None, None),
            "bms_soc_pct": (TS, None, None),
            "V1": ("ATTRIBUTE", SERVER, "4.0"),
            "V2": ("ATTRIBUTE", SERVER, "4.1"),
            "I_MAX": ("ATTRIBUTE", SERVER, "25"),
            "I_MIN": ("ATTRIBUTE", SERVER, "1"),
            "charge_current_deadband_a": ("ATTRIBUTE", SERVER, "1"),
            "charge_current_a": ("ATTRIBUTE", SHARED, "25"),
        },
        "output_key": "charge_current_a",
        "output_scope": SHARED,
        "notify_rule_chain": False,
        # (argument values, expected output)
        "tests": [
            ({"bms_cell_v_max": 3.90, "bms_soc_pct": 50, "charge_current_a": 25.0}, 25.0),
            ({"bms_cell_v_max": 4.05, "bms_soc_pct": 80, "charge_current_a": 25.0}, 12.5),
            ({"bms_cell_v_max": 4.05, "bms_soc_pct": 80, "charge_current_a": 12.9}, 12.9),
            ({"bms_cell_v_max": 4.05, "bms_soc_pct": 80, "charge_current_a": 11.0}, 12.5),
            ({"bms_cell_v_max": 4.099, "bms_soc_pct": 95, "charge_current_a": 1.4}, 1.0),
            ({"bms_cell_v_max": 4.12, "bms_soc_pct": 98, "charge_current_a": 3.0}, 1.0),
            ({"bms_cell_v_max": 4.12, "bms_soc_pct": 100, "charge_current_a": 1.0}, 0.0),
        ],
        "test_defaults": {"V1": 4.0, "V2": 4.1, "I_MAX": 25.0, "I_MIN": 1.0,
                          "charge_current_deadband_a": 1.0},
    },
]


def argument(kind, scope, default):
    key = {"type": kind}
    if scope:
        key["scope"] = scope
    return key, default


def definition(profile_id, f):
    arguments = {}
    for name, (kind, scope, default) in f["arguments"].items():
        ref, default = argument(kind, scope, default)
        ref["key"] = name
        arg = {"refEntityKey": ref}
        if default is not None:
            arg["defaultValue"] = default
        arguments[name] = arg
    return {
        "entityId": {"entityType": "DEVICE_PROFILE", "id": profile_id},
        "type": "SCRIPT",
        "name": f["name"],
        "configurationVersion": 0,
        "configuration": {
            "type": "SCRIPT",
            "arguments": arguments,
            "expression": f["script"],
            "output": {
                "type": "ATTRIBUTES",
                "scope": f["output_scope"],
                "strategy": {
                    "type": "IMMEDIATE",
                    "saveAttribute": True,
                    "sendWsUpdate": True,
                    "processCfs": True,
                    "updateAttributesOnlyOnValueChange": True,
                    "sendAttributesUpdatedNotification": f["notify_rule_chain"],
                },
            },
        },
        "additionalInfo": {"description": f["description"]},
    }


def cmd_tests():
    for f in FIELDS:
        for values, expected in f["tests"]:
            args = dict(f["test_defaults"])
            args.update(values)
            body = {
                "expression": f["script"],
                "arguments": {k: {"type": "SINGLE_VALUE", "ts": 0, "value": v}
                              for k, v in args.items()},
            }
            print("\t".join([json.dumps(body), json.dumps(expected), f["output_key"], f["name"]]))


def cmd_fields(profile_id):
    page = json.load(sys.stdin)
    existing = {r["name"]: r for r in page.get("data", [])}
    for f in FIELDS:
        d = definition(profile_id, f)
        old = existing.get(d["name"])
        if old:
            d["id"] = old["id"]
            d["version"] = old.get("version")
            d["debugSettings"] = old.get("debugSettings")
        print(json.dumps(d, ensure_ascii=False))


def main():
    if sys.argv[1:] == ["tests"]:
        cmd_tests()
    elif len(sys.argv) == 3 and sys.argv[1] == "fields":
        cmd_fields(sys.argv[2])
    else:
        sys.exit("uso: calculated_fields.py tests | calculated_fields.py fields PROFILE_ID")


if __name__ == "__main__":
    main()
