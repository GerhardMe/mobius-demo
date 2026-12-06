#!/usr/bin/env bash
# A picture of the demo from headless Chromium on the real GPU (no window):
#
#   tools/shot.sh OUT.png [scene] [seconds] [turn] [tilt] [debug] [WxH] [close]
#
# The page after that much simulated time, from that angle (Saddle's
# --view-save shots: turn 0, 1.5708, 3.1416, 4.7124 at tilt 0.6; 0 at 1.55
# with debug 1; close: zoomed in that much on the first body). Inside nix
# develop, after make. (SOLID=1 or 0: the bodies drawn solid always or
# never, not by the zoom. GPU=intel, the default, or nvidia: the card
# Chromium's whole GPU process uses; WebGPU on the eGPU with the compositor
# on the Intel draws nothing; on the NVIDIA, Chromium first warmed up
# through DevTools.)
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
out=$1 scene=${2:-break} seconds=${3:-0} turn=${4:-0} tilt=${5:-0.6} debug=${6:-0} size=${7:-960x600} close=${8:-0}
port=${PORT:-8001}
data=$(mktemp)
profile=$(mktemp -d)
node tools/serve.mjs build/site "$port" "$data" >/dev/null &
server=$!
# (NOWEBGPU=1: Chromium as it comes on Linux, no WebGPU: the fallback.)
gpu=(--enable-unsafe-webgpu --enable-features=Vulkan --use-angle=vulkan --ignore-gpu-blocklist)
[ -n "${NOWEBGPU:-}" ] && gpu=()
icd=/run/opengl-driver/share/vulkan/icd.d/intel_icd.x86_64.json
card=()
if [ "${GPU:-intel}" = nvidia ]; then
    card=(__NV_PRIME_RENDER_OFFLOAD=1 __VK_LAYER_NV_optimus=NVIDIA_only __GLX_VENDOR_LIBRARY_NAME=nvidia)
elif [ -e "$icd" ]; then
    card=(VK_ICD_FILENAMES="$icd")
else
    echo "no $icd: the card left to Chromium" >&2
fi
url="http://localhost:$port/?scene=$scene&shot=$seconds&turn=$turn&tilt=$tilt&debug=$debug&close=$close&physics=${PHYSICS:-gpu}${SOLID:+&solid=$SOLID}"
# On the NVIDIA card a page's first requestAdapter returns null (the GPU
# process not ready: "Failed to initialize vulkan surface"), and the page
# would fall back to WebGL2: Chromium opened blank, an adapter asked for on
# the page's origin until one comes (through DevTools), then the page.
warm=
[ "${GPU:-intel}" = nvidia ] && [ ${#gpu[@]} -gt 0 ] && warm=1
debugPort=$((9300 + RANDOM % 500))
env "${card[@]}" chromium --headless=new --no-sandbox --user-data-dir="$profile" "${gpu[@]}" --window-size="${size/x/,}" \
    ${warm:+--remote-debugging-port=$debugPort} "${warm:+about:blank}${warm:-$url}" >/dev/null 2>&1 &
browser=$!
if [ -n "$warm" ]; then
    node --input-type=module -e '
const [port, url] = process.argv.slice(1), later = ms => new Promise(r => setTimeout(r, ms));
let target;
for (let k = 0; k < 50 && !target; k++) {
    await later(200);
    try { target = (await (await fetch(`http://127.0.0.1:${port}/json`)).json()).find(t => t.type === "page"); } catch (e) {}
}
if (!target) { console.error("Chromium did not start"); process.exit(1); }
const socket = new WebSocket(target.webSocketDebuggerUrl);
await new Promise(r => socket.addEventListener("open", r));
let id = 0;
const waiting = new Map();
socket.addEventListener("message", e => { const m = JSON.parse(e.data); if (m.id && waiting.has(m.id)) { waiting.get(m.id)(m.result); waiting.delete(m.id); } });
const send = (method, params = {}) => new Promise(r => { waiting.set(++id, r); socket.send(JSON.stringify({ id, method, params })); });
await send("Page.enable");
await send("Page.navigate", { url: new URL("/version.txt", url).href });
await later(500);
await send("Runtime.evaluate", { awaitPromise: true, expression: `(async () => { for (let k = 0; k < 50; k++) {
    if (navigator.gpu && await navigator.gpu.requestAdapter()) return; await new Promise(r => setTimeout(r, 100)); } })()` });
await send("Page.navigate", { url });
socket.close();
process.exit(0);' "$debugPort" "$url"
fi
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
