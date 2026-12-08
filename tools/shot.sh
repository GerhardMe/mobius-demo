#!/usr/bin/env bash
# A picture of the demo from headless Chromium on the real GPU (no window):
#
#   tools/shot.sh OUT.png [scene] [seconds] [turn] [tilt] [debug] [WxH] [close]
#
# The page after that much simulated time, from that angle (Saddle's
# --view-save shots: turn 0, 1.5708, 3.1416, 4.7124 at tilt 0.6; 0 at 1.55
# with debug 1; close: zoomed in that much on the first body). Inside nix
# develop, after make. (BODY=K: close on made body K, not the first.
# GPU=intel, the default, or nvidia: the card Chromium's whole GPU process
# uses; SOFTWARE=1: none, SwiftShader.)
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
out=$1 scene=${2:-break} seconds=${3:-0} turn=${4:-0} tilt=${5:-0.6} debug=${6:-0} size=${7:-960x600} close=${8:-0}
port=${PORT:-8001}
data=$(mktemp)
profile=$(mktemp -d)
node tools/serve.mjs build/site "$port" "$data" >/dev/null &
server=$!
gpu=(--enable-features=Vulkan --use-angle=vulkan --ignore-gpu-blocklist)
[ -n "${SOFTWARE:-}" ] && gpu=()
icd=/run/opengl-driver/share/vulkan/icd.d/intel_icd.x86_64.json
card=()
if [ "${GPU:-intel}" = nvidia ]; then
    card=(__NV_PRIME_RENDER_OFFLOAD=1 __VK_LAYER_NV_optimus=NVIDIA_only __GLX_VENDOR_LIBRARY_NAME=nvidia)
elif [ -e "$icd" ]; then
    card=(VK_ICD_FILENAMES="$icd")
else
    echo "no $icd: the card left to Chromium" >&2
fi
url="http://localhost:$port/?scene=$scene&shot=$seconds&turn=$turn&tilt=$tilt&debug=$debug&close=$close${BODY:+&body=$BODY}"
env "${card[@]}" chromium --headless=new --no-sandbox --user-data-dir="$profile" "${gpu[@]}" --window-size="${size/x/,}" \
    "$url" >/dev/null 2>&1 &
browser=$!
for _ in $(seq 1 "${TIMEOUT:-120}"); do
    kill -0 "$server" 2>/dev/null || break
    sleep 1
done
kill "$browser" "$server" 2>/dev/null || true
wait "$browser" 2>/dev/null || true
if [ ! -s "$data" ]; then
    echo "no picture" >&2
    exit 1
fi
sed 's/^data:image\/png;base64,//' "$data" | base64 -d > "$out"
rm -f "$data"
rm -rf "$profile" 2>/dev/null || true
echo "Saved $out"
