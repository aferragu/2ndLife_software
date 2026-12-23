#!/usr/bin/env bash
# Restarts the energy counters of a 2ndLife device from 0 (docs/thingsboard.md,
# 4.3): sets the server attribute energy_reset_ts to the current time. The
# calculated field "Energías acumuladas" starts the four totals from 0 at the
# next inverter message. The history of the counters is kept.
#
# Usage: tb_reset_energy.sh DEVICE_ID
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/tb_common.sh"

[ $# -eq 1 ] || die "uso: $0 DEVICE_ID"
DEV=$1

tb_need_jwt
NOW_MS=$(python3 -c 'import time; print(int(time.time() * 1000))')
tb_api POST "/api/plugins/telemetry/DEVICE/$DEV/attributes/SERVER_SCOPE" \
    "{\"energy_reset_ts\": $NOW_MS}" >/dev/null
echo "Contadores de energía de $(tb_device_name "$DEV") en 0 desde el próximo mensaje del inversor."
