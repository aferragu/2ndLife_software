#!/usr/bin/env bash
# Loads the alarm rules of docs/thingsboard.md, R7, into the device profile
# of a 2ndLife device. The rules are defined in alarms.py.
#
# Before changing anything it saves the current profile to
# thingsboard/.backup/ (ignored by git). To undo:
#   source tb_common.sh; tb_need_jwt
#   tb_api POST /api/deviceProfile "$(cat .backup/<file>.json)"
#
# Usage: tb_set_alarms.sh [--dry-run] DEVICE_ID
#   --dry-run  only saves the backup and the new profile, without sending it
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/tb_common.sh"

DRY=0
if [ "${1:-}" = "--dry-run" ]; then DRY=1; shift; fi
[ $# -eq 1 ] || die "uso: $0 [--dry-run] DEVICE_ID"
DEV=$1

tb_need_jwt
DEVICE=$(tb_api GET "/api/device/$DEV")
read -r NAME PROFILE_ID < <(printf '%s' "$DEVICE" |
    python3 -c 'import json,sys; d=json.load(sys.stdin); print(d["name"].replace(" ","_"), d["deviceProfileId"]["id"])')
PROFILE=$(tb_api GET "/api/deviceProfile/$PROFILE_ID")
PROFILE_NAME=$(printf '%s' "$PROFILE" | python3 -c 'import json,sys; print(json.load(sys.stdin)["name"])')
echo "Device: $NAME ($DEV), perfil: $PROFILE_NAME"
case $PROFILE_NAME in
    default|Default) die "el device está en el perfil por defecto; asignale su perfil propio antes" ;;
esac

mkdir -p "$TB_DIR/.backup"
STAMP=$(date +%Y%m%d-%H%M%S)
BACKUP="$TB_DIR/.backup/profile-$PROFILE_ID-$STAMP.json"
printf '%s' "$PROFILE" > "$BACKUP"
echo "  copia del perfil actual: $BACKUP"

NEW=$(printf '%s' "$PROFILE" | python3 "$TB_DIR/alarms.py")
if [ $DRY -eq 1 ]; then
    OUT="$TB_DIR/.backup/profile-$PROFILE_ID-$STAMP-new.json"
    printf '%s' "$NEW" > "$OUT"
    echo "  --dry-run: perfil nuevo en $OUT, no se envió"
    exit 0
fi
tb_api POST /api/deviceProfile "$NEW" >/dev/null
echo "Listo. Revisalas en Device profiles -> $PROFILE_NAME -> Alarm rules."
