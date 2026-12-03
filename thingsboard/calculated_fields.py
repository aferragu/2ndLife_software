#!/usr/bin/env python3
"""Calculated fields of the 2ndLife device profile (docs/thingsboard.md).

ThingsBoard 4.3 calculated fields of type SCRIPT (TBEL), saved with
POST /api/calculatedField. The JSON format follows CalculatedField and
ScriptCalculatedFieldConfiguration in the ThingsBoard sources. A field is
recalculated whenever one of its arguments changes.

  calculated_fields.py tests
      Prints the script test cases, one per line, as the body that
      POST /api/calculatedField/testScript expects, followed by a tab and
      the expected output.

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

TS, SERVER, SHARED = "TS_LATEST", "SERVER_SCOPE", "SHARED_SCOPE"

FIELDS = [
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
        "output_scope": SHARED,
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
                    "sendAttributesUpdatedNotification": False,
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
            print("%s\t%s\t%s" % (json.dumps(body), json.dumps(expected), f["name"]))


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
