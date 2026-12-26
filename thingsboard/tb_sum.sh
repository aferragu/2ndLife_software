#!/usr/bin/env bash
# Asks ThingsBoard for the sum of telemetry keys over a time range, computed
# by the server (agg=SUM, one interval): for checking the energy per step
# (docs/thingsboard.md, 4.3) against what a dashboard card shows.
#
# Usage: tb_sum.sh DEVICE_ID "FROM" [ "TO" ] [KEY ...]
#   FROM, TO   local time of Montevideo, "2026-12-26 10:00"; TO defaults to now
#   KEY ...    keys to add up; default, the four energy_*_step_kwh
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/tb_common.sh"

[ $# -ge 2 ] || die "uso: $0 DEVICE_ID \"DESDE\" [\"HASTA\"] [KEY ...]"
DEV=$1
FROM=$2
shift 2
TO=""
if [ $# -gt 0 ] && [[ $1 =~ ^[0-9]{4}-[0-9]{2}-[0-9]{2} ]]; then
    TO=$1
    shift
fi
if [ $# -gt 0 ]; then
    KEYS=$(IFS=,; echo "$*")
else
    KEYS=energy_evse_step_kwh,energy_grid_step_kwh,energy_bat_charge_step_kwh,energy_bat_discharge_step_kwh
fi

read -r START_MS END_MS < <(python3 - "$FROM" "$TO" <<'PY'
import sys, time
from datetime import datetime
from zoneinfo import ZoneInfo
tz = ZoneInfo("America/Montevideo")
def ms(text):
    for fmt in ("%Y-%m-%d %H:%M:%S", "%Y-%m-%d %H:%M"):
        try:
            return int(datetime.strptime(text, fmt).replace(tzinfo=tz).timestamp() * 1000)
        except ValueError:
            pass
    sys.exit("fecha inválida: %s (formato: 2026-12-26 10:00)" % text)
start = ms(sys.argv[1])
end = ms(sys.argv[2]) if sys.argv[2] else int(time.time() * 1000)
if end <= start:
    sys.exit("HASTA tiene que ser posterior a DESDE")
print(start, end)
PY
) || die "revisá las fechas"

tb_need_jwt >&2

INTERVAL=$((END_MS - START_MS))
SUMS=$(tb_api GET "/api/plugins/telemetry/DEVICE/$DEV/values/timeseries?keys=$KEYS&startTs=$START_MS&endTs=$END_MS&agg=SUM&interval=$INTERVAL&limit=1&useStrictDataTypes=false")
COUNTS=$(tb_api GET "/api/plugins/telemetry/DEVICE/$DEV/values/timeseries?keys=$KEYS&startTs=$START_MS&endTs=$END_MS&agg=COUNT&interval=$INTERVAL&limit=1&useStrictDataTypes=false")

SUMS="$SUMS" COUNTS="$COUNTS" KEYS="$KEYS" python3 -c '
import json, os
sums, counts = json.loads(os.environ["SUMS"]), json.loads(os.environ["COUNTS"])
def first(d, k):
    v = d.get(k) or []
    return v[0]["value"] if v else "sin datos"
for k in os.environ["KEYS"].split(","):
    print("%-32s suma %s   (%s valores)" % (k, first(sums, k), first(counts, k)))
'
