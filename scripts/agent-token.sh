#!/usr/bin/env bash
# Print a short-lived (1 hour) GitHub App installation token for the repo below.
# Needs the App's private key at $CFG/app.pem and its id at $CFG/app.json
# (written by the App creation step). Use: export GH_TOKEN=$(scripts/agent-token.sh)
set -euo pipefail
# The plugin's GitHub repo, as owner/name. Set it when the plugin has its own repo.
REPO="${REPO:-thegdyne/roostin-vampires}"
[ "$REPO" != "OWNER/REPO" ] || { echo "Set REPO in scripts/agent-token.sh (or REPO=owner/name)" >&2; exit 1; }
CFG="${CFG:-$HOME/.config/peculiar-agent-app}"
APP_ID=$(python3 -c "import json;print(json.load(open('$CFG/app.json'))['id'])")
b64url() { openssl base64 -A | tr '+/' '-_' | tr -d '='; }
now=$(date +%s)
hdr=$(printf '{"alg":"RS256","typ":"JWT"}' | b64url)
pay=$(printf '{"iat":%s,"exp":%s,"iss":"%s"}' $((now-60)) $((now+540)) "$APP_ID" | b64url)
sig=$(printf '%s.%s' "$hdr" "$pay" | openssl dgst -sha256 -sign "$CFG/app.pem" | b64url)
JWT="$hdr.$pay.$sig"
auth=(-H "Authorization: Bearer $JWT" -H "Accept: application/vnd.github+json")
INST=$(curl -sS "${auth[@]}" "https://api.github.com/repos/$REPO/installation" | python3 -c "import json,sys;print(json.load(sys.stdin)['id'])")
curl -sS -X POST "${auth[@]}" "https://api.github.com/app/installations/$INST/access_tokens" | python3 -c "import json,sys;print(json.load(sys.stdin)['token'])"
