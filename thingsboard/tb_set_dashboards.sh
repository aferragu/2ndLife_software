#!/usr/bin/env bash
# Loads the two dashboards (dashboard_monitoreo.json, dashboard_testing.json;
# docs/thingsboard.md, section 4) into ThingsBoard. A dashboard that already
# exists with the same title is replaced, keeping its id, so links and
# permissions to it still work.
#
# The dashboards carry no device ids: they find the device by its profile
# (Battery Backed Charger) and the EveMove proxy by its name, so they load as they are
# in any account. They can also be imported by hand: Dashboards -> + ->
# Import dashboard.
#
# Usage: tb_set_dashboards.sh
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/tb_common.sh"

[ $# -eq 0 ] || die "uso: $0"
tb_need_jwt

for FILE in "$TB_DIR/dashboard_monitoreo.json" "$TB_DIR/dashboard_testing.json"; do
    TITLE=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1], encoding="utf-8"))["title"])' "$FILE")
    SEARCH=$(python3 -c 'import sys,urllib.parse; print(urllib.parse.quote(sys.argv[1]))' "$TITLE")
    FOUND=$(tb_api GET "/api/tenant/dashboards?pageSize=100&page=0&textSearch=$SEARCH")
    # Existing dashboard with the same title: its id and version, or empty.
    MATCH=$(FOUND="$FOUND" TITLE="$TITLE" python3 -c '
import json, os
for d in json.loads(os.environ["FOUND"]).get("data", []):
    if d.get("title") == os.environ["TITLE"]:
        print(json.dumps({"id": d["id"], "version": d.get("version")}))
        break')
    BODY=$(MATCH="$MATCH" python3 -c '
import json, os, sys
dash = json.load(open(sys.argv[1], encoding="utf-8"))
if os.environ["MATCH"]:
    m = json.loads(os.environ["MATCH"])
    dash["id"] = m["id"]
    if m["version"] is not None:
        dash["version"] = m["version"]
print(json.dumps(dash, ensure_ascii=False))' "$FILE")
    if [ -n "$MATCH" ]; then ACTION="actualizado"; else ACTION="creado"; fi
    tb_api POST /api/dashboard "$BODY" >/dev/null
    echo "  $TITLE: $ACTION"
done
echo "Listo."
