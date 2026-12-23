#!/usr/bin/env bash
# Loads the calculated fields of docs/thingsboard.md (R3, the charger
# limit; R5, the charge current ramp; the charger power, the energies per
# hour and the energy counters) for the device profile of a 2ndLife device. They are defined in
# calculated_fields.py.
#
# First it runs every script test case on ThingsBoard's own TBEL engine
# (the SIMPLE and aggregation fields have no script and no tests)
# (POST /api/calculatedField/testScript) and stops if any result differs
# from the expected one. Then it saves the fields with
# POST /api/calculatedField; running it again updates them.
#
# Usage: tb_set_calculated_fields.sh [--test-only] DEVICE_ID
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/tb_common.sh"

TEST_ONLY=0
if [ "${1:-}" = "--test-only" ]; then TEST_ONLY=1; shift; fi
[ $# -eq 1 ] || die "uso: $0 [--test-only] DEVICE_ID"
DEV=$1

tb_need_jwt
DEVICE=$(tb_api GET "/api/device/$DEV")
PROFILE_ID=$(printf '%s' "$DEVICE" | python3 -c 'import json,sys; print(json.load(sys.stdin)["deviceProfileId"]["id"])')
NAME=$(printf '%s' "$DEVICE" | python3 -c 'import json,sys; print(json.load(sys.stdin)["name"])')
PROFILE_NAME=$(tb_api GET "/api/deviceProfile/$PROFILE_ID" | python3 -c 'import json,sys; print(json.load(sys.stdin)["name"])')
echo "Device: $NAME ($DEV), perfil: $PROFILE_NAME"
case $PROFILE_NAME in
    default|Default) die "el device está en el perfil por defecto; asignale su perfil propio antes" ;;
esac

# 1. Script tests on ThingsBoard's TBEL engine.
FAILED=0
COUNT=0
while IFS=$'\t' read -r BODY EXPECTED KEY FIELD; do
    RESULT=$(tb_api POST /api/calculatedField/testScript "$BODY")
    CHECK=$(RESULT="$RESULT" EXPECTED="$EXPECTED" KEY="$KEY" python3 -c '
import json, os
r = json.loads(os.environ["RESULT"])
expected = json.loads(os.environ["EXPECTED"])
def close(got, want):
    return got is not None and abs(float(got) - want) < 1e-6
if r.get("error"):
    print("error: " + r["error"])
else:
    out = json.loads(r["output"])
    # Time series output: a list of {"ts", "values"}; empty = nothing written.
    if isinstance(out, list):
        out = out[0]["values"] if out else None
    if expected is None:
        good = out is None
    elif isinstance(expected, dict):
        good = out is not None and all(close(out.get(k), v) for k, v in expected.items())
    else:
        good = out is not None and close(out.get(os.environ["KEY"]), expected)
    print("ok" if good else "esperaba %s, dio %s" % (expected, r["output"]))')
    COUNT=$((COUNT + 1))
    if [ "$CHECK" != ok ]; then
        echo "  prueba $COUNT de \"$FIELD\": $CHECK"
        FAILED=1
    fi
done < <(python3 "$TB_DIR/calculated_fields.py" tests)
[ $FAILED -eq 0 ] || die "fallaron pruebas del script, no se guardó nada"
echo "  pruebas del script en ThingsBoard: $COUNT ok"
[ $TEST_ONLY -eq 0 ] || exit 0

# 2. Save the fields.
EXISTING=$(tb_api GET "/api/DEVICE_PROFILE/$PROFILE_ID/calculatedFields?pageSize=100&page=0")
while IFS= read -r FIELD; do
    tb_api POST /api/calculatedField "$FIELD" >/dev/null
    echo "    $(printf '%s' "$FIELD" | python3 -c 'import json,sys; print(json.load(sys.stdin)["name"])')"
done < <(printf '%s' "$EXISTING" | python3 "$TB_DIR/calculated_fields.py" fields "$PROFILE_ID")

echo "Listo. Revisalos en el perfil, pestaña Calculated fields."
