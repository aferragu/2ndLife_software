#!/usr/bin/env bash
# Loads the alarm rules of docs/thingsboard.md, R7, for the device profile
# of a 2ndLife device. The rules are defined in alarms.py.
#
# They are ThingsBoard 4.3 alarm rules (Alarms -> Alarm rules), saved with
# POST /api/alarm/rule. Running it again updates them instead of creating
# duplicates. Afterwards it deletes from the profile the legacy alarm rules
# ("Old" in the UI) with the same alarm types, so they do not fire twice;
# other legacy rules are kept.
#
# Before changing the profile it saves a copy to thingsboard/.backup/
# (ignored by git). To restore it:
#   source tb_common.sh; tb_need_jwt
#   tb_api POST /api/deviceProfile "$(cat .backup/<file>.json)"
#
# Usage: tb_set_alarms.sh [--dry-run] DEVICE_ID
#   --dry-run  writes what it would send to .backup/, without sending it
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

mkdir -p "$TB_DIR/.backup"
STAMP=$(date +%Y%m%d-%H%M%S)

# 1. Alarm rules (new format).
EXISTING=$(tb_api GET "/api/alarm/rules/DEVICE_PROFILE/$PROFILE_ID?pageSize=100&page=0")
RULES=$(printf '%s' "$EXISTING" | python3 "$TB_DIR/alarms.py" rules "$PROFILE_ID")
if [ $DRY -eq 1 ]; then
    printf '%s\n' "$RULES" > "$TB_DIR/.backup/alarm-rules-$STAMP.jsonl"
    echo "  --dry-run: reglas en .backup/alarm-rules-$STAMP.jsonl, no se enviaron"
else
    while IFS= read -r RULE; do
        tb_api POST /api/alarm/rule "$RULE" >/dev/null
        echo "    $(printf '%s' "$RULE" | python3 -c 'import json,sys; print(json.load(sys.stdin)["name"])')"
    done <<< "$RULES"
fi

# 2. Legacy profile alarm rules with the same alarm types.
BACKUP="$TB_DIR/.backup/profile-$PROFILE_ID-$STAMP.json"
printf '%s' "$PROFILE" > "$BACKUP"
echo "  copia del perfil actual: $BACKUP"
NEW_PROFILE=$(printf '%s' "$PROFILE" | python3 "$TB_DIR/alarms.py" strip-legacy)
CHANGED=$(OLD="$PROFILE" NEW="$NEW_PROFILE" python3 -c '
import json, os
old = (json.loads(os.environ["OLD"]).get("profileData") or {}).get("alarms") or []
new = (json.loads(os.environ["NEW"]).get("profileData") or {}).get("alarms") or []
print(1 if len(old) != len(new) else 0)')
if [ "$CHANGED" = 1 ]; then
    if [ $DRY -eq 1 ]; then
        printf '%s' "$NEW_PROFILE" > "$TB_DIR/.backup/profile-$PROFILE_ID-$STAMP-new.json"
        echo "  --dry-run: perfil sin las reglas viejas en .backup/, no se envió"
    else
        tb_api POST /api/deviceProfile "$NEW_PROFILE" >/dev/null
        echo "  reglas viejas borradas del perfil"
    fi
fi

echo "Listo. Revisalas en Alarms -> Alarm rules."
