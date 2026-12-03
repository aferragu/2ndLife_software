#!/usr/bin/env python3
"""Print the firmware's shared attributes, with their defaults, as JSON.

The single source of truth is the parameter table in src/app/params.cpp:
this script reads it, so the keys sent to ThingsBoard are always the ones
the ESP32 expects. Integer parameters are printed as integers (ThingsBoard
stores them as Long) and the rest with a decimal point (Double).

Usage: params_json.py [KEY=VALUE ...]   overrides some defaults
"""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PARAMS_CPP = os.path.join(ROOT, "src", "app", "params.cpp")
PARAMS_H = os.path.join(ROOT, "src", "app", "params.h")

ENTRY = re.compile(
    r'\{\s*"(\w+)",\s*"\w+",\s*([-\d.]+)f?,\s*([-\d.]+)f?,\s*([-\d.]+)f?,\s*(true|false)\s*\}')


def param_count():
    with open(PARAMS_H, encoding="utf-8") as f:
        body = re.search(r"enum class ParamId[^{]*\{(.*?)\};", f.read(), re.S).group(1)
    body = re.sub(r"//[^\n]*", "", body)
    names = [n.strip() for n in body.split(",") if n.strip()]
    return len([n for n in names if n != "Count"])


def main():
    with open(PARAMS_CPP, encoding="utf-8") as f:
        entries = ENTRY.findall(f.read())
    if len(entries) != param_count():
        sys.exit("params_json.py: read %d parameters from params.cpp, expected %d"
                 % (len(entries), param_count()))

    params = {}
    for key, default, lo, hi, integer in entries:
        value = float(default)
        params[key] = (int(value), int(float(lo)), int(float(hi))) if integer == "true" \
            else (value, float(lo), float(hi))

    out = {key: v[0] for key, v in params.items()}
    for arg in sys.argv[1:]:
        key, _, text = arg.partition("=")
        if key not in params:
            sys.exit("params_json.py: unknown parameter %s" % key)
        value = type(params[key][0])(float(text))
        if not params[key][1] <= value <= params[key][2]:
            sys.exit("params_json.py: %s=%s out of range %s-%s"
                     % (key, text, params[key][1], params[key][2]))
        out[key] = value
    print(json.dumps(out))


if __name__ == "__main__":
    main()
