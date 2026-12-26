#!/usr/bin/env bash
# Exports the telemetry of a device in a time range to CSV, one row per
# timestamp and one column per key, for studying an event (docs/thingsboard.md,
# section 2.3). Values are the raw stored ones, without aggregation.
#
# Usage: tb_export_csv.sh DEVICE_ID "FROM" "TO" [KEY ...] > event.csv
#   FROM, TO   local time of Montevideo, "2026-12-25 14:30" or "2026-12-25 14:30:15"
#   KEY ...    keys to export; without them, every telemetry key of the device
#
# ThingsBoard returns at most 50000 values per key (its query limit): at
# 15 s that is more than 8 days, enough for an event.
#
# Rows come from different messages (inverter, BMS, events...), so each row
# has only the keys of the messages with that timestamp.
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/tb_common.sh"

[ $# -ge 3 ] || die "uso: $0 DEVICE_ID \"DESDE\" \"HASTA\" [KEY ...] > archivo.csv"
DEV=$1
FROM=$2
TO=$3
shift 3

read -r START_MS END_MS < <(python3 - "$FROM" "$TO" <<'PY'
import sys
from datetime import datetime
from zoneinfo import ZoneInfo
tz = ZoneInfo("America/Montevideo")
def ms(text):
    for fmt in ("%Y-%m-%d %H:%M:%S", "%Y-%m-%d %H:%M"):
        try:
            return int(datetime.strptime(text, fmt).replace(tzinfo=tz).timestamp() * 1000)
        except ValueError:
            pass
    sys.exit("fecha inválida: %s (formato: 2026-12-25 14:30)" % text)
start, end = ms(sys.argv[1]), ms(sys.argv[2])
if end <= start:
    sys.exit("HASTA tiene que ser posterior a DESDE")
print(start, end)
PY
) || die "revisá las fechas"

tb_need_jwt >&2

if [ $# -gt 0 ]; then
    KEYS=$(IFS=,; echo "$*")
else
    KEYS=$(tb_api GET "/api/plugins/telemetry/DEVICE/$DEV/keys/timeseries" |
        python3 -c 'import json,sys; print(",".join(sorted(json.load(sys.stdin))))')
fi
[ -n "$KEYS" ] || die "el dispositivo no tiene telemetría"

DATA=$(tb_api GET "/api/plugins/telemetry/DEVICE/$DEV/values/timeseries?keys=$KEYS&startTs=$START_MS&endTs=$END_MS&limit=50000&agg=NONE&orderBy=ASC&useStrictDataTypes=false")

printf '%s' "$DATA" | python3 -c '
import csv, json, sys
from datetime import datetime
from zoneinfo import ZoneInfo
tz = ZoneInfo("America/Montevideo")
data = json.load(sys.stdin)
keys = sorted(data)
rows = {}
for key in keys:
    for point in data[key]:
        rows.setdefault(point["ts"], {})[key] = point["value"]
out = csv.writer(sys.stdout)
out.writerow(["time_local", "ts_ms"] + keys)
for ts in sorted(rows):
    local = datetime.fromtimestamp(ts / 1000, tz).strftime("%Y-%m-%d %H:%M:%S.%f")[:-3]
    out.writerow([local, ts] + [rows[ts].get(k, "") for k in keys])
print("%d filas, %d keys" % (len(rows), len(keys)), file=sys.stderr)
'
