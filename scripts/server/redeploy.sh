#!/usr/bin/env bash
# Server-side redeploy hook for the Mobius demo (called by the /server
# repo's deploy/deploy.sh, the autodeploy dispatcher): pull -> nix build
# (the site and its server; on failure the old build keeps running) ->
# restart -> health check. One-time host prerequisites: Nix with flakes, the
# unit installed (scripts/server/mobiusDemo.service), the sudo rules in the
# /server repo's deploy/sudoers-autodeploy.
set -euo pipefail
REPO_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
DOMAIN=${MOBIUS_DEMO_DOMAIN:-mobius.gerhard.page}

# Nix is not always on the minimal PATH systemd gives us.
command -v nix >/dev/null 2>&1 || export PATH="$PATH:/nix/var/nix/profiles/default/bin"

cd "$REPO_DIR"
echo "[mobius-demo] pulling..."
git pull --ff-only
git submodule update --init

echo "[mobius-demo] building..."
if ! nix build .#serve -o result.new; then
    echo "[mobius-demo] build FAILED - the previous build keeps running" >&2
    rm -f result.new
    exit 1
fi
mv -T result.new result

echo "[mobius-demo] restarting service..."
sudo systemctl restart mobiusDemo
sleep 1
sudo systemctl is-active mobiusDemo

echo "[mobius-demo] health check..."
for _ in $(seq 1 15); do
    headers=$(curl -sI "https://$DOMAIN/" || true)
    if echo "$headers" | grep -q "^HTTP/[0-9.]* 200" && echo "$headers" | grep -qi "cross-origin-embedder-policy: require-corp"; then
        echo "[mobius-demo] healthy"
        exit 0
    fi
    sleep 2
done
echo "[mobius-demo] health check FAILED" >&2
exit 1
