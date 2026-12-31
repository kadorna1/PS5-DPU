#!/usr/bin/env bash
set -euo pipefail
project_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$project_root"
fixture="$(mktemp -d)"
server_pid=""
trap 'if [[ -n "$server_pid" ]]; then kill "$server_pid" 2>/dev/null || true; wait "$server_pid" 2>/dev/null || true; fi; rm -rf -- "$fixture"' EXIT
mkdir -p "$fixture/settings" "$fixture/data"
printf 'fixture sysreg\n' > "$fixture/settings/sysreg.0"
cc -Wall -Wextra -Werror -std=c11 -D_DEFAULT_SOURCE \
    -DDPU_WEB_PORT=18149 \
    -DDPU_SYSTEM_SETTINGS="\"$fixture/settings\"" \
    -DDPU_DATA_DIR="\"$fixture/data\"" \
    -DDPU_SFLASH_DEVICE="\"$fixture/no-sflash\"" \
    "$project_root/src/web_server.c" "$project_root/src/dpu.c" \
    "$project_root/src/firmware.c" "$project_root/src/sha256.c" \
    -o "$fixture/web-server"
"$fixture/web-server" > "$fixture/server.log" 2>&1 &
server_pid=$!
url=http://127.0.0.1:18149
for _ in $(seq 1 50); do
    if curl -fsS "$url/api/state" > "$fixture/state.json" 2>/dev/null; then break; fi
    sleep 0.1
done
test -s "$fixture/state.json"
token="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["token"])' "$fixture/state.json")"
test "${#token}" -eq 32
curl -fsS "$url/" > "$fixture/page.html"
grep -q 'DRIVE PAIRING UTILITIES' "$fixture/page.html"
code="$(curl -sS -o /dev/null -w '%{http_code}' -X POST "$url/api/run/0/10" -H "X-DPU-Token: $token")"
test "$code" = 409
code="$(curl -sS -o /dev/null -w '%{http_code}' -X POST "$url/api/arm/0/10")"
test "$code" = 403
curl -fsS -X POST "$url/api/select/10" -H "X-DPU-Token: $token" > /dev/null
curl -fsS -X POST "$url/api/arm/0/10" -H "X-DPU-Token: $token" > /dev/null
curl -fsS -X POST "$url/api/run/0/10" -H "X-DPU-Token: $token" > "$fixture/backup.json"
python3 -c 'import json,sys; s=json.load(open(sys.argv[1])); assert s["ok"] and "Saved" in s["status"]' "$fixture/backup.json"
curl -fsS -X POST "$url/api/arm/2/10" -H "X-DPU-Token: $token" > /dev/null
curl -fsS -X POST "$url/api/run/2/10" -H "X-DPU-Token: $token" > "$fixture/verify.json"
python3 -c 'import json,sys; s=json.load(open(sys.argv[1])); assert s["ok"] and "Verified" in s["status"]' "$fixture/verify.json"
curl -fsS -X POST "$url/api/arm/4/10" -H "X-DPU-Token: $token" > /dev/null
curl -fsS -X POST "$url/api/run/4/10" -H "X-DPU-Token: $token" > /dev/null
wait "$server_pid"
server_pid=""
echo 'web routes, confirmation, storage, backup, and verify: OK'
