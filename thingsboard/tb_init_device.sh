#!/usr/bin/env bash
# Loads a 2ndLife device in ThingsBoard with its configuration
# (docs/thingsboard.md, section 2):
#   - shared attributes: every firmware parameter with its default, taken
#     from src/app/params.cpp, and grid_import_kw at its operating value;
#   - server attributes for the rules (inactivityTimeout, charge ramp,
#     charger maximum);
#   - optionally the EveMove URLs (POST of the limit, charger status) and
#     the credentials, the credentials asked for
#     without echo so they do not end up in the shell history;
#   - optionally the PowerLimitProxy relation to the EveMove proxy device.
#
# Existing keys are overwritten; other keys are left as they are, and the
# shared ones the firmware does not know are reported at the end.
#
# Usage: tb_init_device.sh DEVICE_ID [PROXY_DEVICE_ID]
# Device ids: in the device details, "Copy device Id".
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/tb_common.sh"

[ $# -ge 1 ] && [ $# -le 2 ] || die "uso: $0 DEVICE_ID [PROXY_DEVICE_ID]"
DEV=$1
PROXY=${2:-}

# Operating value of the grid import target (docs/arquitectura.md, 3.1).
# The firmware default is the safe value, used until ThingsBoard answers.
GRID_IMPORT_KW=40.0

SERVER_ATTRIBUTES='{
  "inactivityTimeout": 60000,
  "V1": 4.0,
  "V2": 4.1,
  "I_MAX": 25.0,
  "I_MIN": 1.0,
  "charge_current_deadband_a": 1.0,
  "evse_max_kw": 60.0
}'

SHARED=$(python3 "$TB_DIR/params_json.py" "grid_import_kw=$GRID_IMPORT_KW") ||
    die "no se pudieron leer los parámetros del firmware"

tb_need_jwt
NAME=$(tb_device_name "$DEV")
echo "Device: $NAME ($DEV)"

tb_api POST "/api/plugins/telemetry/DEVICE/$DEV/attributes/SHARED_SCOPE" "$SHARED" >/dev/null
echo "  atributos compartidos: $(python3 -c 'import json,sys; print(len(json.loads(sys.argv[1])))' "$SHARED")"

tb_api POST "/api/plugins/telemetry/DEVICE/$DEV/attributes/SERVER_SCOPE" "$SERVER_ATTRIBUTES" >/dev/null
echo "  atributos de servidor: inactivityTimeout, V1, V2, I_MAX, I_MIN, charge_current_deadband_a, evse_max_kw"

read -r -p "URL de la API de EveMove, evemove_api_url (Enter para no cambiarla): " URL
read -r -p "URL del estado del cargador, evemove_status_url (Enter para no cambiarla): " STATUS_URL
read -r -s -p "evemove_charge_box_id (Enter para no cambiarlo): " BOX; echo
read -r -s -p "evemove_charge_box_token (Enter para no cambiarlo): " TOKEN; echo
EVEMOVE=$(URL=$URL STATUS_URL=$STATUS_URL BOX=$BOX TOKEN=$TOKEN python3 -c '
import json, os
d = {}
if os.environ["URL"]: d["evemove_api_url"] = os.environ["URL"]
if os.environ["STATUS_URL"]: d["evemove_status_url"] = os.environ["STATUS_URL"]
if os.environ["BOX"]: d["evemove_charge_box_id"] = os.environ["BOX"]
if os.environ["TOKEN"]: d["evemove_charge_box_token"] = os.environ["TOKEN"]
print(json.dumps(d))')
if [ "$EVEMOVE" != "{}" ]; then
    tb_api POST "/api/plugins/telemetry/DEVICE/$DEV/attributes/SERVER_SCOPE" "$EVEMOVE" >/dev/null
    echo "  EveMove: $(printf '%s' "$EVEMOVE" | python3 -c 'import json,sys; print(", ".join(json.load(sys.stdin)))')"
fi

if [ -n "$PROXY" ]; then
    PROXY_NAME=$(tb_device_name "$PROXY")
    tb_api POST "/api/relation" "{\"from\":{\"entityType\":\"DEVICE\",\"id\":\"$DEV\"},\"to\":{\"entityType\":\"DEVICE\",\"id\":\"$PROXY\"},\"type\":\"PowerLimitProxy\",\"typeGroup\":\"COMMON\"}" >/dev/null
    echo "  relación PowerLimitProxy -> $PROXY_NAME"
fi

# Shared keys the firmware does not know (old names, typos): the ESP32
# ignores them, so they are only reported. tb_clear_device.sh removes them.
UNKNOWN=$(tb_keys "$DEV" attributes/SHARED_SCOPE | python3 -c '
import json, sys
known = set(json.loads(sys.argv[1]))
print(",".join(k for k in sys.stdin.read().strip().split(",") if k and k not in known))' "$SHARED")
if [ -n "$UNKNOWN" ]; then
    echo "  aviso: atributos compartidos que el firmware no usa: $UNKNOWN"
fi

echo "Listo."
