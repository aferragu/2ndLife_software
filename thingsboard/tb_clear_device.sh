#!/usr/bin/env bash
# Leaves a 2ndLife device in ThingsBoard empty: deletes its client
# attributes, shared attributes and telemetry (all history). Afterwards,
# tb_init_device.sh loads the configuration again.
#
# Server attributes are kept unless --all is given: they hold the rule
# parameters and the EveMove credentials. The ones ThingsBoard maintains
# itself (active, lastActivityTime, ...) are never deleted.
#
# Asks for confirmation with the device name before deleting anything.
#
# Usage: tb_clear_device.sh [--all] DEVICE_ID
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/tb_common.sh"

ALL=0
if [ "${1:-}" = "--all" ]; then ALL=1; shift; fi
[ $# -eq 1 ] || die "uso: $0 [--all] DEVICE_ID"
DEV=$1

TB_MANAGED="active,lastActivityTime,lastConnectTime,lastDisconnectTime,inactivityAlarmTime"

tb_need_jwt
NAME=$(tb_device_name "$DEV")

CLIENT=$(tb_keys "$DEV" attributes/CLIENT_SCOPE)
SHARED=$(tb_keys "$DEV" attributes/SHARED_SCOPE)
SERIES=$(tb_keys "$DEV" timeseries)
SERVER=""
if [ $ALL -eq 1 ]; then
    SERVER=$(tb_keys "$DEV" attributes/SERVER_SCOPE |
        python3 -c 'import sys
keep = set(sys.argv[1].split(","))
print(",".join(k for k in sys.stdin.read().strip().split(",") if k and k not in keep))' "$TB_MANAGED")
fi

count() {
    if [ -z "$1" ]; then echo 0; else echo "$1" | tr ',' '\n' | wc -l | tr -d ' '; fi
}

echo "Device: $NAME ($DEV)"
echo "  atributos de cliente:    $(count "$CLIENT")"
echo "  atributos compartidos:   $(count "$SHARED")"
echo "  telemetría (keys):       $(count "$SERIES"), con todo su historial"
if [ $ALL -eq 1 ]; then
    echo "  atributos de servidor:   $(count "$SERVER") (incluye credenciales de EveMove)"
else
    echo "  atributos de servidor:   se conservan (usar --all para borrarlos)"
fi
read -r -p "Escribí el nombre del device para confirmar: " CONFIRM
[ "$CONFIRM" = "$NAME" ] || die "el nombre no coincide, no se borró nada"

delete_attributes() {  # SCOPE KEYS
    [ -n "$2" ] || return 0
    tb_api DELETE "/api/plugins/telemetry/DEVICE/$DEV/$1?keys=$2" >/dev/null
    echo "  borrados: $1"
}

delete_attributes CLIENT_SCOPE "$CLIENT"
delete_attributes SHARED_SCOPE "$SHARED"
if [ $ALL -eq 1 ]; then delete_attributes SERVER_SCOPE "$SERVER"; fi
if [ -n "$SERIES" ]; then
    tb_api DELETE "/api/plugins/telemetry/DEVICE/$DEV/timeseries/delete?keys=$SERIES&deleteAllDataForKeys=true" >/dev/null
    echo "  borrada: telemetría"
fi

echo "Listo."
