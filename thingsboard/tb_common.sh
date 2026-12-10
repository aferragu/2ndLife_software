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
    else
        echo "Usando el JWT de la variable TB_JWT."
    fi
    # Accept it pasted with the "Bearer " prefix or with spaces around.
    TB_JWT=$(printf '%s' "$TB_JWT" | tr -d '[:space:]')
    TB_JWT=${TB_JWT#Bearer}
    [ -n "$TB_JWT" ] || die "falta el JWT"
    # Check the expiry written in the token itself, to tell an expired token
    # apart from a badly copied one.
    local check
    check=$(python3 - "$TB_JWT" <<'PY'
import base64, json, sys, time
parts = sys.argv[1].split(".")
if len(parts) != 3:
    print("Eso no es un JWT: tiene que tener tres partes separadas por puntos.")
    sys.exit()
try:
    payload = json.loads(base64.urlsafe_b64decode(parts[1] + "=" * (-len(parts[1]) % 4)))
except Exception:
    print("El JWT no se puede leer: está mal copiado o incompleto.")
    sys.exit()
exp = payload.get("exp")
if exp and exp < time.time():
    print("El JWT venció a las %s." % time.strftime("%H:%M del %d/%m", time.localtime(exp)))
PY
)
    [ -z "$check" ] || die "$check Copiá uno nuevo desde el perfil (Copy JWT token)."
}

# tb_api METHOD PATH [JSON]: prints the response body, fails on HTTP != 2xx.
tb_api() {
    local method=$1 path=$2 data=${3:-} out code
    local args=(-sS -X "$method" "$TB_URL$path"
                -H "X-Authorization: Bearer $TB_JWT"
                -H "Content-Type: application/json"
                -w $'\n%{http_code}')
    # The body goes through stdin: a dashboard is too large for an argument.
    if [ -n "$data" ]; then
        out=$(printf '%s' "$data" | curl "${args[@]}" --data-binary @-) ||
            die "$method $path: curl falló"
    else
        out=$(curl "${args[@]}") || die "$method $path: curl falló"
    fi
    code=${out##*$'\n'}
    out=${out%$'\n'*}
    case $code in
        2*) printf '%s' "$out" ;;
        401) die "$method $path: HTTP 401, ThingsBoard rechazó el JWT. Si es de otro servidor (por ejemplo eu.thingsboard.cloud), definí TB_URL con la dirección que ves en el navegador. Ahora: $TB_URL" ;;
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
