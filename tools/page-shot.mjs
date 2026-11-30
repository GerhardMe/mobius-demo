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
const chrome = spawn('chromium', ['--headless=new', '--no-sandbox', `--user-data-dir=${profile}`, ...gpu,
    `--window-size=${width},${height}`, `--remote-debugging-port=${port}`, 'about:blank'], { stdio: 'ignore' });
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
await send('Page.navigate', { url });
await later(Number(seconds) * 1000);
for (const selector of clicks) {
    await send('Runtime.evaluate', { expression: `document.querySelector(${JSON.stringify(selector)}).click()` });
    await later(1000);
}
const shot = await send('Page.captureScreenshot', { format: 'png' });
fs.writeFileSync(out, Buffer.from(shot.data, 'base64'));
console.log('Saved', out);
socket.close();
chrome.kill();
await later(500);
fs.rmSync(profile, { recursive: true, force: true, maxRetries: 5 });
process.exit(0);
