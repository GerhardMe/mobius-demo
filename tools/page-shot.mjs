// A picture of the whole page (the UI and the canvas, as composed), from
// headless Chromium driven through its DevTools protocol:
//
//   node tools/page-shot.mjs URL OUT.png [SECONDS] [WxH] [--no-webgpu] [--no-jspi] [--click=SELECTOR ...]
//
// The page opened, SECONDS (default 8) of real time waited (the canvas
// drawing as it would), each --click=SELECTOR clicked in turn (a second
// apart), then captured. Chromium gets the real GPU through Vulkan, unless
// --no-webgpu (as it comes on Linux). --no-jspi: the page without JSPI
// (WebAssembly.Suspending gone, as in Safari and every browser on iOS).
// GPU=intel (default) or nvidia: the card Chromium's whole GPU process uses.
// The page's console and its uncaught errors are printed. Inside nix develop.
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

const args = process.argv.slice(2);
const flags = args.filter(a => a.startsWith('--'));
const [url, out, seconds = '8', size = '1280x800'] = args.filter(a => !a.startsWith('--'));
const [width, height] = size.split('x').map(Number);
const clicks = flags.filter(f => f.startsWith('--click=')).map(f => f.slice(8));
const port = 9300 + Math.floor(Math.random() * 500);
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'page-shot-'));
const gpu = flags.includes('--no-webgpu') ? [] :
    ['--enable-unsafe-webgpu', '--enable-features=Vulkan', '--use-angle=vulkan', '--ignore-gpu-blocklist'];
// The whole GPU process on one card (GPU=intel, the default, or nvidia):
// WebGPU on the eGPU with the compositor on the Intel draws nothing.
const icd = '/run/opengl-driver/share/vulkan/icd.d/intel_icd.x86_64.json';
const card = process.env.GPU || 'intel';
const gpuEnv = card === 'nvidia'
    ? { __NV_PRIME_RENDER_OFFLOAD: '1', __VK_LAYER_NV_optimus: 'NVIDIA_only', __GLX_VENDOR_LIBRARY_NAME: 'nvidia' }
    : fs.existsSync(icd) ? { VK_ICD_FILENAMES: icd } : (console.error(`no ${icd}: the card left to Chromium`), {});
const chrome = spawn('chromium', ['--headless=new', '--no-sandbox', `--user-data-dir=${profile}`, ...gpu,
    `--window-size=${width},${height}`, `--remote-debugging-port=${port}`, 'about:blank'], { stdio: 'ignore', env: { ...process.env, ...gpuEnv } });
const later = ms => new Promise(r => setTimeout(r, ms));

let target;
for (let k = 0; k < 50 && !target; k++) {
    await later(200);
    try { target = (await (await fetch(`http://127.0.0.1:${port}/json`)).json()).find(t => t.type === 'page'); } catch (e) {}
}
if (!target) { console.error('Chromium did not start'); chrome.kill(); process.exit(1); }
const socket = new WebSocket(target.webSocketDebuggerUrl);
await new Promise(r => socket.addEventListener('open', r));
let id = 0;
const waiting = new Map();
socket.addEventListener('message', e => {
    const m = JSON.parse(e.data);
    if (m.id && waiting.has(m.id)) { waiting.get(m.id)(m.result); waiting.delete(m.id); }
    if (m.method === 'Runtime.exceptionThrown') console.log('error:', m.params.exceptionDetails.exception?.description ?? m.params.exceptionDetails.text);
    if (m.method === 'Runtime.consoleAPICalled') console.log('console:', m.params.args.map(a => a.value).join(' '));
});
const send = (method, params = {}) => new Promise(r => { waiting.set(++id, r); socket.send(JSON.stringify({ id, method, params })); });

await send('Runtime.enable');
await send('Page.enable');
if (flags.includes('--no-jspi'))
    await send('Page.addScriptToEvaluateOnNewDocument', { source: 'delete WebAssembly.Suspending; delete WebAssembly.promising;' });
await send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: false });
// On the NVIDIA card (PRIME offload) a page's first requestAdapter returns
// null ("Failed to initialize vulkan surface": the GPU process not ready),
// so the page would fall back to WebGL2: an adapter asked for first, on the
// page's own origin (a secure context), until one comes.
if (gpu.length) {
    await send('Page.navigate', { url: new URL('/version.txt', url).href });
    await later(500);
    await send('Runtime.evaluate', { awaitPromise: true, expression: `(async () => { for (let k = 0; k < 50; k++) {
        if (navigator.gpu && await navigator.gpu.requestAdapter()) return; await new Promise(r => setTimeout(r, 100)); } })()` });
}
await send('Page.navigate', { url });
await later(Number(seconds) * 1000);
for (const selector of clicks) {
    await send('Runtime.evaluate', { expression: `document.querySelector(${JSON.stringify(selector)}).click()` });
    await later(1000);
}
// On the NVIDIA card the page as composed lacks the WebGPU canvas (its
// image is not composited, though drawn): the canvas's own picture laid over
// it for the capture.
const capture = async () => {
    const over = card === 'nvidia' && gpu.length;
    if (over) await send('Runtime.evaluate', { awaitPromise: true, expression: `new Promise(done => {
        const c = document.getElementById('canvas'), r = c.getBoundingClientRect(), img = new Image();
        img.id = 'shotCanvas'; img.onload = done; img.onerror = done;
        img.style.cssText = \`position:fixed;left:\${r.left}px;top:\${r.top}px;width:\${r.width}px;height:\${r.height}px;pointer-events:none;z-index:0\`;
        img.src = c.toDataURL('image/png'); c.after(img); })` });
    const s = await send('Page.captureScreenshot', { format: 'png' });
    if (over) await send('Runtime.evaluate', { expression: `document.getElementById('shotCanvas')?.remove()` });
    return s;
};
const shot = await capture();
fs.writeFileSync(out, Buffer.from(shot.data, 'base64'));
console.log('Saved', out);
socket.close();
chrome.kill();
await later(500);
fs.rmSync(profile, { recursive: true, force: true, maxRetries: 5 });
process.exit(0);
