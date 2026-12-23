#!/usr/bin/env python3
"""Calculated fields of the 2ndLife device profile (docs/thingsboard.md).

ThingsBoard 4.3 calculated fields, saved with POST /api/calculatedField.
The JSON format follows CalculatedField and its configurations in the
ThingsBoard sources. Three types are used:

  SCRIPT              a TBEL script (R3, R5, energy counters), with test cases
  SIMPLE              a formula over the arguments (charger power)
  ENTITY_AGGREGATION  "Time series data aggregation": a function of the
                      arguments per interval (energies per hour)

A SCRIPT or SIMPLE field is recalculated whenever one of its arguments
changes; an aggregation field produces one value per interval.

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
#   ESP32 alive, inverter not answering    -> safe_ongrid_kw; 0 in island: the
#                                             inverter drops the battery after
#                                             its BMS timeout (324, 10 s)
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
} else if (inv_comm_ok == false) {
    limit = off_grid == true ? 0 : safe_ongrid_kw;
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

# --- Energy counters (docs/thingsboard.md, 4.3) --------------------------------
#
# Four totals that only grow, like a meter, updated with every inverter
# message (grid_p_kw and inv_p_kw arrive together): the energy of the step
# since the previous message is added to the previous total.
#
# The previous totals are the field's own output, read back as arguments; the
# time of the previous message is their timestamp. A step longer than
# ENERGY_GAP_MS (ESP32 off or offline) adds nothing, so a gap does not count
# the last power over the whole gap; the totals are written anyway, so the
# next step starts from this message.
#
# Writing the totals can trigger the field again with the same power. That
# run finds no new message (grid_p_kw not newer than the totals) and returns
# an empty array: nothing is written.
#
# Reset: setting the server attribute energy_reset_ts to the current time in
# ms (tb_reset_energy.sh) restarts the four totals from 0 at the next message.
ENERGY_GAP_MS = 40000  # more than two telemetry periods (15 s)
ENERGY_SCRIPT = """var now = ctx.args.grid_p_kw.ts;
var last = ctx.args.energy_evse_total_kwh.ts;
if (last == null) {
    last = 0;
}
if (now == null || now <= last) {
    return [];
}
var evse = energy_evse_total_kwh;
var grid = energy_grid_total_kwh;
var charge = energy_bat_charge_total_kwh;
var discharge = energy_bat_discharge_total_kwh;
if (last < energy_reset_ts) {
    evse = 0;
    grid = 0;
    charge = 0;
    discharge = 0;
} else if (now - last <= %d) {
    var h = (now - last) / 3600000.0;
    evse = evse + Math.max(grid_p_kw + inv_p_kw, 0) * h;
    grid = grid + Math.max(grid_p_kw, 0) * h;
    if (inv_p_kw < 0) {
        charge = charge - inv_p_kw * h;
    } else {
        discharge = discharge + inv_p_kw * h;
    }
}
return [{"ts": now, "values": {
    "energy_evse_total_kwh": evse,
    "energy_grid_total_kwh": grid,
    "energy_bat_charge_total_kwh": charge,
    "energy_bat_discharge_total_kwh": discharge
}}];
""" % ENERGY_GAP_MS

# --- Charger power and energies (docs/thingsboard.md, 4.3) --------------------
#
# The charger is the only load of the site and is not measured: its power is
# what the grid gives plus what the inverter gives. evse_p_kw is saved as
# telemetry with every inverter message (both keys arrive in the same one).
#
# The energies come from ThingsBoard's own aggregation: the average power in
# kW over an hour is the energy of that hour in kWh. One value per hour per
# key; the dashboards add them up over the chosen period. The aggregation only
# accepts plain keys as input, which is why evse_p_kw exists as a key.
ENERGY_TZ = "America/Montevideo"
ENERGY_WATERMARK_S = 60  # late messages accepted after the hour closes

FIELDS = [
    {
        "type": "SIMPLE",
        "name": "Potencia del cargador",
        "description": "docs/thingsboard.md 4.3: evse_p_kw = grid_p_kw + inv_p_kw",
        "expression": "grid_p_kw + inv_p_kw",
        "arguments": {
            "grid_p_kw": (TS, None, None),
            "inv_p_kw": (TS, None, None),
        },
        "output_key": "evse_p_kw",
    },
    {
        "type": "ENTITY_AGGREGATION",
        "name": "Energías por hora",
        "description": "docs/thingsboard.md 4.3: kWh por hora = promedio de la potencia en la hora",
        "arguments": {
            "grid_p_kw": (TS, None, None),
            "inv_p_kw": (TS, None, None),
            "evse_p_kw": (TS, None, None),
        },
        # output key: (function, argument)
        "metrics": {
            "energy_grid_kwh": ("AVG", "grid_p_kw"),
            "energy_battery_kwh": ("AVG", "inv_p_kw"),
            "energy_evse_kwh": ("AVG", "evse_p_kw"),
        },
    },
    {
        "name": "Energías acumuladas",
        "description": "docs/thingsboard.md 4.3: contadores totales de energía (kWh)",
        "script": ENERGY_SCRIPT,
        "arguments": {
            "grid_p_kw": (TS, None, None),
            "inv_p_kw": (TS, None, None),
            "energy_evse_total_kwh": (TS, None, "0"),
            "energy_grid_total_kwh": (TS, None, "0"),
            "energy_bat_charge_total_kwh": (TS, None, "0"),
            "energy_bat_discharge_total_kwh": (TS, None, "0"),
            "energy_reset_ts": ("ATTRIBUTE", SERVER, "0"),
        },
        "output_key": None,  # time series, several keys
        # Values are value or (value, ts). Timestamps in ms; the previous
        # message at 1000000, 15 s steps. 20 kW from the grid plus 10 kW from
        # the battery for 15 s: 0.0833 + 0.0417 kWh.
        "tests": [
            ({"grid_p_kw": (20.0, 1015000), "inv_p_kw": (10.0, 1015000)},
             {"energy_evse_total_kwh": 100.125, "energy_grid_total_kwh": 80.0 + 20 * 15 / 3600.0,
              "energy_bat_charge_total_kwh": 5.0,
              "energy_bat_discharge_total_kwh": 3.0 + 10 * 15 / 3600.0}),
            # battery charging at 9 kW from the grid, charger idle
            ({"grid_p_kw": (9.0, 1015000), "inv_p_kw": (-9.0, 1015000)},
             {"energy_evse_total_kwh": 100.0, "energy_grid_total_kwh": 80.0 + 9 * 15 / 3600.0,
              "energy_bat_charge_total_kwh": 5.0 + 9 * 15 / 3600.0,
              "energy_bat_discharge_total_kwh": 3.0}),
            # gap of 2 minutes: nothing added, totals rewritten at the new time
            ({"grid_p_kw": (20.0, 1120000), "inv_p_kw": (10.0, 1120000)},
             {"energy_evse_total_kwh": 100.0, "energy_grid_total_kwh": 80.0,
              "energy_bat_charge_total_kwh": 5.0, "energy_bat_discharge_total_kwh": 3.0}),
            # triggered by its own output: no new message, nothing written
            ({"grid_p_kw": (20.0, 1000000), "inv_p_kw": (10.0, 1000000)}, None),
            # reset requested after the last message: start from 0
            ({"grid_p_kw": (20.0, 1015000), "inv_p_kw": (10.0, 1015000),
              "energy_reset_ts": 1005000},
             {"energy_evse_total_kwh": 0.0, "energy_grid_total_kwh": 0.0,
              "energy_bat_charge_total_kwh": 0.0, "energy_bat_discharge_total_kwh": 0.0}),
            # a reset older than the last message is already applied
            ({"grid_p_kw": (20.0, 1015000), "inv_p_kw": (0.0, 1015000),
              "energy_reset_ts": 900000},
             {"energy_evse_total_kwh": 100.0 + 20 * 15 / 3600.0,
              "energy_grid_total_kwh": 80.0 + 20 * 15 / 3600.0,
              "energy_bat_charge_total_kwh": 5.0, "energy_bat_discharge_total_kwh": 3.0}),
            # first message ever: totals with their default and no timestamp
            ({"grid_p_kw": (20.0, 1015000), "inv_p_kw": (10.0, 1015000),
              "energy_evse_total_kwh": (0.0, None), "energy_grid_total_kwh": (0.0, None),
              "energy_bat_charge_total_kwh": (0.0, None),
              "energy_bat_discharge_total_kwh": (0.0, None)},
             {"energy_evse_total_kwh": 0.0, "energy_grid_total_kwh": 0.0,
              "energy_bat_charge_total_kwh": 0.0, "energy_bat_discharge_total_kwh": 0.0}),
            # the charger never counts negative power (measurement noise)
            ({"grid_p_kw": (-0.2, 1015000), "inv_p_kw": (0.1, 1015000)},
             {"energy_evse_total_kwh": 100.0, "energy_grid_total_kwh": 80.0,
              "energy_bat_charge_total_kwh": 5.0,
              "energy_bat_discharge_total_kwh": 3.0 + 0.1 * 15 / 3600.0}),
        ],
        "test_defaults": {
            "energy_evse_total_kwh": (100.0, 1000000), "energy_grid_total_kwh": (80.0, 1000000),
            "energy_bat_charge_total_kwh": (5.0, 1000000),
            "energy_bat_discharge_total_kwh": (3.0, 1000000), "energy_reset_ts": 0,
        },
    },
    {
        "name": "R3 Límite del cargador",
        "description": "docs/thingsboard.md R3: evse_limit_kw, lo que puede consumir el cargador",
        "script": R3_SCRIPT,
        # Defaults: with the ESP32 never seen, the limit is the safe one.
        "arguments": {
            "evse_mode": ("ATTRIBUTE", SERVER, "SAFE"),
            "inv_shutdown": ("ATTRIBUTE", CLIENT, "false"),
            "inv_comm_ok": ("ATTRIBUTE", CLIENT, "true"),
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
            # inverter not answering: the safe value, whatever the last battery limit
            ({"inv_comm_ok": False}, 35.0),
            ({"inv_comm_ok": False, "off_grid": True}, 0.0),
            ({"inv_comm_ok": False, "inv_shutdown": True}, 0.0),
        ],
        "test_defaults": {
            "evse_mode": "NORMAL", "inv_shutdown": False, "inv_comm_ok": True, "off_grid": False,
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


def time_series_output(name=None):
    out = {
        "type": "TIME_SERIES",
        "strategy": {
            "type": "IMMEDIATE",
            "ttl": 0,
            "saveTimeSeries": True,
            "saveLatest": True,
            "sendWsUpdate": True,
            "processCfs": True,
        },
    }
    if name:
        out["name"] = name
        out["decimalsByDefault"] = 2
    return out


def configuration(f, arguments):
    kind = f.get("type", "SCRIPT")
    if kind == "SIMPLE":
        return {
            "type": "SIMPLE",
            "arguments": arguments,
            "expression": f["expression"],
            "useLatestTs": True,
            "output": time_series_output(f["output_key"]),
        }
    if kind == "ENTITY_AGGREGATION":
        return {
            "type": "ENTITY_AGGREGATION",
            "arguments": arguments,
            "metrics": {key: {"function": function, "input": {"type": "key", "key": arg}}
                        for key, (function, arg) in f["metrics"].items()},
            "interval": {"type": "HOUR", "tz": ENERGY_TZ},
            "watermark": {"duration": ENERGY_WATERMARK_S},
            "produceIntermediateResult": False,
            "output": time_series_output(),
        }
    if f["output_key"] is None:
        return {
            "type": "SCRIPT",
            "arguments": arguments,
            "expression": f["script"],
            "output": time_series_output(),
        }
    return {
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
    }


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
        "type": f.get("type", "SCRIPT"),
        "name": f["name"],
        "configurationVersion": 0,
        "configuration": configuration(f, arguments),
        "additionalInfo": {"description": f["description"]},
    }


def test_argument(v):
    """A test value: value, or (value, ts); ts None leaves it out (no data yet)."""
    value, ts = v if isinstance(v, tuple) else (v, 0)
    arg = {"type": "SINGLE_VALUE", "value": value}
    if ts is not None:
        arg["ts"] = ts
    return arg


def cmd_tests():
    # Expected: a number for the output key, a dict of key: value for a
    # time series output, or None for an empty result (nothing written).
    for f in FIELDS:
        for values, expected in f.get("tests", []):
            args = dict(f["test_defaults"])
            args.update(values)
            body = {
                "expression": f["script"],
                "arguments": {k: test_argument(v) for k, v in args.items()},
            }
            print("\t".join([json.dumps(body), json.dumps(expected), f["output_key"] or "-",
                              f["name"]]))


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
