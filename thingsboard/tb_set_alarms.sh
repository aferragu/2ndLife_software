#!/usr/bin/env bash
# Loads the alarm rules of docs/thingsboard.md, R7, for the device profile
# of a 2ndLife device. The rules are defined in alarms.py.
#
# They are ThingsBoard 4.3 alarm rules (Alarms -> Alarm rules), saved with
# POST /api/alarm/rule. Running it again updates them instead of creating
# duplicates. The legacy profile alarm rules ("Old" in the UI) are not
# touched.
#
# Usage: tb_set_alarms.sh [--dry-run] DEVICE_ID
#   --dry-run  writes what it would send to thingsboard/.backup/ (ignored by
#              git), without sending it
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/tb_common.sh"

DRY=0
if [ "${1:-}" = "--dry-run" ]; then DRY=1; shift; fi
[ $# -eq 1 ] || die "uso: $0 [--dry-run] DEVICE_ID"
DEV=$1

tb_need_jwt
DEVICE=$(tb_api GET "/api/device/$DEV")
PROFILE_ID=$(printf '%s' "$DEVICE" | python3 -c 'import json,sys; print(json.load(sys.stdin)["deviceProfileId"]["id"])')
NAME=$(printf '%s' "$DEVICE" | python3 -c 'import json,sys; print(json.load(sys.stdin)["name"])')
PROFILE=$(tb_api GET "/api/deviceProfile/$PROFILE_ID")
PROFILE_NAME=$(printf '%s' "$PROFILE" | python3 -c 'import json,sys; print(json.load(sys.stdin)["name"])')
echo "Device: $NAME ($DEV), perfil: $PROFILE_NAME"
case $PROFILE_NAME in
    default|Default) die "el device está en el perfil por defecto; asignale su perfil propio antes" ;;
esac

EXISTING=$(tb_api GET "/api/alarm/rules/DEVICE_PROFILE/$PROFILE_ID?pageSize=100&page=0")
RULES=$(printf '%s' "$EXISTING" | python3 "$TB_DIR/alarms.py" "$PROFILE_ID")
if [ $DRY -eq 1 ]; then
    mkdir -p "$TB_DIR/.backup"
    OUT="$TB_DIR/.backup/alarm-rules-$(date +%Y%m%d-%H%M%S).jsonl"
    printf '%s\n' "$RULES" > "$OUT"
    echo "  --dry-run: reglas en $OUT, no se enviaron"
    exit 0
fi
while IFS= read -r RULE; do
    tb_api POST /api/alarm/rule "$RULE" >/dev/null
    echo "    $(printf '%s' "$RULE" | python3 -c 'import json,sys; print(json.load(sys.stdin)["name"])')"
done <<< "$RULES"

echo "Listo. Revisalas en Alarms -> Alarm rules."
