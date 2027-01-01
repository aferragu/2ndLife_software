#!/usr/bin/env python3
"""Calculated fields of the 2ndLife device profile (docs/thingsboard.md).

ThingsBoard 4.3 calculated fields, saved with POST /api/calculatedField.
The JSON format follows CalculatedField and its configurations in the
ThingsBoard sources. Three types are used:

  SCRIPT              a TBEL script (R3 and the battery it counts on, R5,
                      energy per step), with test cases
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

# --- Battery offered to the charger ------------------------------------------
#
# What R3 may count on from the battery, in kW: bat_offer_kw, a server
# attribute that only feeds R3 (no notification to the rule chain). A
# separate field because R3 has no room for more arguments.
#
# battery = what the battery can deliver on the AC side right now: the
# discharge limit the ESP32 writes to the inverter (763), which already
# includes the BMS, the configured cap, the SOC floor and the island cap,
# times the pack voltage, times the inverter efficiency.
#
# Staged start: on grid, the full battery is offered only once the battery is
# delivering (inv_p_kw above BAT_ENGAGED_KW in any of the last samples);
# until then, at most BAT_START_KW. With the charger limited to
# grid_import_kw + BAT_START_KW, a car that takes it all pushes the grid above
# grid_import_kw, the inverter puts in battery to bring it back, and the next
# sample raises the limit. The inverter's grid loop is slow (30-45 s to start
# correcting a 4 kW error) and hardly corrects errors under 1 kW, so the
# margin has to push past that even for a car that takes 1 kW less than its
# limit (most take 2.5-3 kW more): 4 kW, with grid_import_kw at 36. Without it, a limit raised to 60 kW
# is carried by the grid for one or two telemetry samples until the battery
# comes in. Back to the start value only when none of the last samples is
# above the threshold (45 s with 15 s telemetry), so a battery hovering near
# the threshold does not make the limit jump. In island the battery is the
# only source: no stage.
#
# While the battery is charging, the grid already carries that power, so the
# start offer subtracts it (the latest inv_p_kw, negative when charging) and
# can be negative: R3 then gives less than grid_import_kw. A car that takes
# it makes the inverter cut the charge to hold the grid at grid_import_kw,
# the next sample offers that much more, and so on until the battery
# delivers and the full value is offered: the grid stays near
# grid_import_kw + BAT_START_KW all along, about a minute with 10 kW of
# charge.
#
# Rounded down to 0.1 kW: never more than is available, and the attribute is
# not rewritten with every small voltage change.
BAT_EFFICIENCY = 0.95  # DC -> AC, to be confirmed with Sebastian
BAT_ENGAGED_KW = 1.0
BAT_START_KW = 4.0
BAT_SAMPLES = 3
BAT_WINDOW_MS = 60000
BAT_OFFER_SCRIPT = """\
var battery_kw = inv_discharge_limit_a * bms_voltage_v / 1000 * %s;
if (battery_kw < 0) {
    battery_kw = 0.0;
}
var engaged = off_grid == true;
var latest = 0.0;
foreach (item : ctx.args.inv_p_kw.values) {
    if (item.value > %s) {
        engaged = true;
    }
    latest = item.value;
}
var offer = battery_kw;
if (!engaged) {
    offer = Math.min(battery_kw, %s) + Math.min(latest, 0.0);
}
return {"bat_offer_kw": Math.floor(offer * 10) / 10.0};
""" % (BAT_EFFICIENCY, BAT_ENGAGED_KW, BAT_START_KW)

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
# battery = bat_offer_kw, from the field above (with the staged start; it
# may be negative, see there). The final result is never below 0.
#
# The result is rounded down to a whole kW: it never promises more than is
# available, and small voltage changes do not send a new limit to EveMove
# with every telemetry message.
R3_SCRIPT = """var limit;
if (inv_shutdown == true) {
    limit = 0;
} else if (evse_mode != "NORMAL") {
    limit = off_grid == true ? safe_offgrid_kw : safe_ongrid_kw;
} else if (inv_comm_ok == false) {
    limit = off_grid == true ? 0 : safe_ongrid_kw;
} else {
    // Negative while the battery charges before a car (Batería ofrecida).
    var battery_kw = bat_offer_kw;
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
"""

TS, SERVER, SHARED, CLIENT = "TS_LATEST", "SERVER_SCOPE", "SHARED_SCOPE", "CLIENT_SCOPE"

# --- Energy per step (docs/thingsboard.md, 4.3) -------------------------------
#
# With every inverter message (grid_p_kw and inv_p_kw arrive together) the
# energy of the step since the previous message, by trapezoids: four keys
# that the dashboard adds up (SUM) over any period. The previous message comes
# from a rolling argument with the last two values of each power, so the field
# never reads its own output (ThingsBoard does not feed a field's output back
# into its own arguments).
#
# A step longer than ENERGY_GAP_MS (ESP32 off or offline) adds nothing, so a
# gap does not count the last power over the whole gap; neither does a message
# without one of the two powers (the latest values must share a timestamp).
#
# Every constant is written as a double (0.0, 2.0): with an integer 0, TBEL
# resolves Math.max(double, int) as integers and truncates 0.24 to 0.
#
# The results are rounded to 9 decimals: ThingsBoard stores a number with more
# than 16 decimals as text, and SUM and COUNT skip text (a dashboard card
# added up a fraction of the steps).
ENERGY_GAP_MS = 40000      # more than two telemetry periods (15 s)
ENERGY_WINDOW_MS = 120000  # rolling window: enough to hold the previous message
_STEP_H = 15 / 3600.0      # a 15 s step in hours, for the test cases
ENERGY_SCRIPT = """var g0 = null;
var g1 = null;
foreach (item : ctx.args.grid_p_kw.values) {
    g0 = g1;
    g1 = item;
}
var v0 = null;
var v1 = null;
foreach (item : ctx.args.inv_p_kw.values) {
    v0 = v1;
    v1 = item;
}
if (g0 == null || v0 == null || g1.ts != v1.ts) {
    return [];
}
var dt = g1.ts - g0.ts;
if (dt <= 0 || dt > %d) {
    return [];
}
var h = dt / 3600000.0;
var evse = (Math.max(g0.value + v0.value, 0.0) + Math.max(g1.value + v1.value, 0.0)) / 2.0 * h;
var grid = (Math.max(g0.value, 0.0) + Math.max(g1.value, 0.0)) / 2.0 * h;
var charge = (Math.max(-v0.value, 0.0) + Math.max(-v1.value, 0.0)) / 2.0 * h;
var discharge = (Math.max(v0.value, 0.0) + Math.max(v1.value, 0.0)) / 2.0 * h;
return [{"ts": g1.ts, "values": {
    "energy_evse_step_kwh": toFixed(evse, 9),
    "energy_grid_step_kwh": toFixed(grid, 9),
    "energy_bat_charge_step_kwh": toFixed(charge, 9),
    "energy_bat_discharge_step_kwh": toFixed(discharge, 9)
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
        "name": "Energía por tramo",
        "description": "docs/thingsboard.md 4.3: energía de cada tramo entre mensajes del inversor (kWh)",
        "script": ENERGY_SCRIPT,
        "arguments": {
            "grid_p_kw": ("TS_ROLLING", None, None),
            "inv_p_kw": ("TS_ROLLING", None, None),
        },
        "rolling": {"limit": 2, "timeWindow": ENERGY_WINDOW_MS},
        "output_key": None,  # time series, several keys
        # Rolling values: lists of (ts, value), oldest first. 15 s steps.
        "tests": [
            # charger at 30 kW: 20 from the grid, 10 from the battery
            ({"grid_p_kw": [(1000000, 20.0), (1015000, 20.0)],
              "inv_p_kw": [(1000000, 10.0), (1015000, 10.0)]},
             {"energy_evse_step_kwh": 30 * _STEP_H, "energy_grid_step_kwh": 20 * _STEP_H,
              "energy_bat_charge_step_kwh": 0.0, "energy_bat_discharge_step_kwh": 10 * _STEP_H}),
            # trapezoid: grid from 0 to 9 kW charging the battery
            ({"grid_p_kw": [(1000000, 0.0), (1015000, 9.0)],
              "inv_p_kw": [(1000000, 0.0), (1015000, -9.0)]},
             {"energy_evse_step_kwh": 0.0, "energy_grid_step_kwh": 4.5 * _STEP_H,
              "energy_bat_charge_step_kwh": 4.5 * _STEP_H, "energy_bat_discharge_step_kwh": 0.0}),
            # standby, as on 26/12: 0.24 kW from the grid, inverter -0.03
            ({"grid_p_kw": [(1000000, 0.24), (1015000, 0.24)],
              "inv_p_kw": [(1000000, -0.03), (1015000, -0.03)]},
             {"energy_evse_step_kwh": 0.21 * _STEP_H, "energy_grid_step_kwh": 0.24 * _STEP_H,
              "energy_bat_charge_step_kwh": 0.03 * _STEP_H, "energy_bat_discharge_step_kwh": 0.0}),
            # gap of 2 minutes: nothing
            ({"grid_p_kw": [(1000000, 20.0), (1120000, 20.0)],
              "inv_p_kw": [(1000000, 10.0), (1120000, 10.0)]}, None),
            # first message: no previous value, nothing
            ({"grid_p_kw": [(1015000, 20.0)], "inv_p_kw": [(1015000, 10.0)]}, None),
            # only one of the two powers arrived with this message: nothing
            ({"grid_p_kw": [(985000, 20.0), (1000000, 20.0)],
              "inv_p_kw": [(1000000, 10.0), (1015000, 10.0)]}, None),
        ],
        "test_defaults": {},
    },
    {
        "name": "Batería ofrecida",
        "description": "docs/thingsboard.md R3: bat_offer_kw, lo que R3 cuenta de la batería, con el arranque escalonado",
        "script": BAT_OFFER_SCRIPT,
        # Defaults: no battery until the telemetry arrives.
        "arguments": {
            "inv_discharge_limit_a": (TS, None, "0"),
            "bms_voltage_v": (TS, None, "0"),
            "off_grid": ("ATTRIBUTE", CLIENT, "false"),
            "inv_p_kw": ("TS_ROLLING", None, None),
        },
        "rolling": {"limit": BAT_SAMPLES, "timeWindow": BAT_WINDOW_MS},
        "output_key": "bat_offer_kw",
        "output_scope": SERVER,
        "notify_rule_chain": False,
        # battery: 90 A x 350 V x 0.95 = 29.925 -> 29.9 kW. inv_p_kw: the last
        # samples, oldest first, 15 s apart.
        "tests": [
            # no car, or a small one: the start value
            ({}, 4.0),
            # the battery came in: all of it
            ({"inv_p_kw": [(1000000, 0.0), (1015000, 0.0), (1030000, 4.0)]}, 29.9),
            # hovering near the threshold: still all of it
            ({"inv_p_kw": [(1000000, 4.0), (1015000, 0.5), (1030000, 0.5)]}, 29.9),
            # 45 s without the battery: back to the start value
            ({"inv_p_kw": [(1000000, 0.5), (1015000, 0.5), (1030000, 0.5)]}, 4.0),
            # charging at 10 kW: the grid already carries it, 4 - 10
            ({"inv_p_kw": [(1000000, -10.0), (1015000, -10.0), (1030000, -10.0)]}, -6.0),
            # a car came and the inverter cut the charge to 7 kW: 4 - 7
            ({"inv_p_kw": [(1000000, -10.0), (1015000, -8.5), (1030000, -7.0)]}, -3.0),
            # standby draw of the inverter: rounded down, 4 - 0.03
            ({"inv_p_kw": [(1000000, -0.03), (1015000, -0.03), (1030000, -0.03)]}, 3.9),
            # island: all of it, no stage
            ({"off_grid": True}, 29.9),
            # island, discharge capped by the ESP32 at 25 kW / 350 V = 71.4 A:
            # 71.4 x 350 x 0.95 = 23.74
            ({"off_grid": True, "inv_discharge_limit_a": 71.4}, 23.7),
            # 30 A x 350 V x 0.95 = 9.975 -> 9.9
            ({"inv_discharge_limit_a": 30, "inv_p_kw": [(1000000, 0.0), (1015000, 0.0),
                                                        (1030000, 4.0)]}, 9.9),
            # BMS invalid or SOC floor: the ESP32 writes 0, nothing to offer
            ({"inv_discharge_limit_a": 0}, 0.0),
            ({"inv_discharge_limit_a": 0, "off_grid": True}, 0.0),
            # SOC floor while charging at 5 kW: 0 - 5
            ({"inv_discharge_limit_a": 0,
              "inv_p_kw": [(1000000, -5.0), (1015000, -5.0), (1030000, -5.0)]}, -5.0),
        ],
        "test_defaults": {
            "inv_discharge_limit_a": 90.0, "bms_voltage_v": 350.0, "off_grid": False,
            "inv_p_kw": [(1000000, 0.0), (1015000, 0.0), (1030000, 0.0)],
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
            "grid_import_kw": ("ATTRIBUTE", SHARED, "36"),
            "safe_ongrid_kw": ("ATTRIBUTE", SHARED, "36"),
            "safe_offgrid_kw": ("ATTRIBUTE", SHARED, "25"),
            "bat_offer_kw": ("ATTRIBUTE", SERVER, "0"),
            "evse_max_kw": ("ATTRIBUTE", SERVER, "60"),
        },
        "output_key": "evse_limit_kw",
        "output_scope": SERVER,
        "notify_rule_chain": True,
        "tests": [
            # battery 29.9 kW (Batería ofrecida); 40 + 29.9 > 60
            ({}, 60.0),
            # 40 + 9.9 = 49.9 -> 49
            ({"bat_offer_kw": 9.9}, 49.0),
            # staged start: the battery is not delivering yet
            ({"bat_offer_kw": 4.0}, 44.0),
            # staged start with the battery charging at 10 kW: 40 + 4 - 10
            ({"bat_offer_kw": -6.0}, 34.0),
            # island with a stale negative offer: never below 0
            ({"off_grid": True, "bat_offer_kw": -8.0}, 0.0),
            # BMS invalid or SOC floor: grid only
            ({"bat_offer_kw": 0}, 40.0),
            ({"prot_temp_high": True}, 40.0),
            ({"evse_max_kw": 30}, 30.0),
            # island, discharge capped by the ESP32: 23.7 kW
            ({"off_grid": True, "bat_offer_kw": 23.7}, 23.0),
            ({"off_grid": True, "bat_offer_kw": 0}, 0.0),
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
            "safe_offgrid_kw": 25.0, "bat_offer_kw": 29.9, "evse_max_kw": 60.0,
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
        if kind == "TS_ROLLING":
            arg.update(f["rolling"])  # limit, timeWindow (ms)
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
    """A test value: value, or (value, ts), ts None leaving it out (no data
    yet); or a list of (ts, value), oldest first, for a rolling argument."""
    if isinstance(v, list):
        return {"type": "TS_ROLLING",
                "timeWindow": {"startTs": v[-1][0] - ENERGY_WINDOW_MS, "endTs": v[-1][0]},
                "values": [{"ts": ts, "value": value} for ts, value in v]}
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
