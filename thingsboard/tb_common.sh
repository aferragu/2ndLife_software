# shellcheck shell=bash
# Shared helpers for the ThingsBoard scripts. Sourced, not run.
#
# TB_URL  ThingsBoard base URL (default https://thingsboard.cloud)
# TB_JWT  user JWT; if unset it is asked for without echo. Get it from the
#         ThingsBoard UI: Profile -> Copy JWT token. It expires in hours.

TB_URL=${TB_URL:-https://thingsboard.cloud}
# shellcheck disable=SC2034  # used by the scripts that source this file
TB_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

die() { echo "error: $*" >&2; exit 1; }

tb_need_jwt() {
    if [ -z "${TB_JWT:-}" ]; then
        read -r -s -p "JWT de ThingsBoard: " TB_JWT; echo
    fi
    [ -n "$TB_JWT" ] || die "falta el JWT"
}

# tb_api METHOD PATH [JSON]: prints the response body, fails on HTTP != 2xx.
tb_api() {
    local method=$1 path=$2 data=${3:-} out code
    local args=(-sS -X "$method" "$TB_URL$path"
                -H "X-Authorization: Bearer $TB_JWT"
                -H "Content-Type: application/json"
                -w $'\n%{http_code}')
    if [ -n "$data" ]; then args+=(--data-binary "$data"); fi
    out=$(curl "${args[@]}") || die "$method $path: curl falló"
    code=${out##*$'\n'}
    out=${out%$'\n'*}
    case $code in
        2*) printf '%s' "$out" ;;
        401) die "$method $path: HTTP 401, el JWT venció o está mal copiado" ;;
        *) die "$method $path: HTTP $code $out" ;;
    esac
}

# tb_device_name ID: checks that the device exists and prints its name.
tb_device_name() {
    local body
    body=$(tb_api GET "/api/device/$1") || exit 1
    printf '%s' "$body" | python3 -c 'import json,sys; print(json.load(sys.stdin)["name"])'
}

# tb_keys ID KIND: comma-separated keys. KIND is attributes/CLIENT_SCOPE,
# attributes/SHARED_SCOPE, attributes/SERVER_SCOPE or timeseries.
tb_keys() {
    local body
    body=$(tb_api GET "/api/plugins/telemetry/DEVICE/$1/keys/$2") || exit 1
    printf '%s' "$body" | python3 -c 'import json,sys; print(",".join(json.load(sys.stdin)))'
}
