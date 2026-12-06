// The pointer checked in headless Chromium through its DevTools protocol:
// bodies grabbed and dragged, selected by a click and by a box, deleted,
// the camera turned, moved and zoomed, with the mouse or (--touch) with
// fingers (a drag, a tap, a long press and a drag, a pinch), each step
// printed (where the body went, how many are selected, how many bodies
// there are) and pictured into OUTDIR:
//
//   node tools/input-check.mjs URL OUTDIR [--touch] [--no-webgpu] [--flip] [WxH]
//
// URL: the page with its scene and physics (?scene=break&physics=cpu).
// Chromium gets the real GPU through Vulkan unless --no-webgpu (the WebGL2
// fallback; GPU=intel, the default, or nvidia: the card its whole GPU
// process uses). --flip: the physics switched while a body is held. The page's
// console and its errors are printed. Inside nix develop, the page served
// (tools/serve.mjs).
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

const args = process.argv.slice(2);
const flags = args.filter(a => a.startsWith('--'));
const [url, outDir, size = '1100x700'] = args.filter(a => !a.startsWith('--'));
const touch = flags.includes('--touch');
const [width, height] = size.split('x').map(Number);
fs.mkdirSync(outDir, { recursive: true });
const port = 9300 + Math.floor(Math.random() * 500);
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'input-check-'));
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
let errors = 0;
socket.addEventListener('message', e => {
    const m = JSON.parse(e.data);
    if (m.id && waiting.has(m.id)) { waiting.get(m.id)(m.result ?? m.error); waiting.delete(m.id); }
    if (m.method === 'Runtime.exceptionThrown') {
        errors++;
        console.log('error:', m.params.exceptionDetails.exception?.description ?? m.params.exceptionDetails.text);
    }
    if (m.method === 'Runtime.consoleAPICalled') {
        const text = m.params.args.map(a => a.value).join(' ');
        if (/error|warn|abort/i.test(text) || m.params.type !== 'log') console.log('console:', text);
    }
});
const send = (method, params = {}) => new Promise(r => { waiting.set(++id, r); socket.send(JSON.stringify({ id, method, params })); });
const run = async expression => (await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true }))?.result?.value;
const say = (...a) => console.log(...a);

await send('Runtime.enable');
await send('Page.enable');
await send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: touch });
if (touch) await send('Emulation.setTouchEmulationEnabled', { enabled: true, maxTouchPoints: 5 });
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
for (let k = 0; k < 600 && !(await run('window.mobiusReady === true && !!state.scene')); k++) await later(100);
await later(800);
await run(`document.getElementById('sceneWindow').classList.add('hidden')`);
// The selection's count as the demo tells it.
await run(`window.selectedNow = 0; { const f = window.mobiusSelected; window.mobiusSelected = n => { window.selectedNow = n; f(n); }; }`);
const canvasTop = await run(`document.getElementById('canvas').getBoundingClientRect().top`);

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
let shots = 0;
const shot = async name => {
    const s = await capture();
    const file = path.join(outDir, `${String(++shots).padStart(2, '0')}-${name}.png`);
    fs.writeFileSync(file, Buffer.from(s.data, 'base64'));
    say('  picture', file);
};
// Where a body is (canvas CSS pixels, its middle in level units) and the page's counts.
const where = async body => run(`Module._demo_where(${body}), window.mobiusWhere`);
const status = async () => run(`({ bodies: state.bodies, particles: state.particles, selected: window.selectedNow, onGpu: state.onGpu, paused: state.paused })`);
const distance = (a, b) => Math.hypot(a.middle[0] - b.middle[0], a.middle[1] - b.middle[1], a.middle[2] - b.middle[2]);

// Input, in canvas CSS pixels (the page's y less the status bar).
const SHIFT = 8;
const mouse = (type, x, y, { button = 'left', modifiers = 0, buttons } = {}) =>
    send('Input.dispatchMouseEvent', { type, x, y: y + canvasTop, button, modifiers, clickCount: 1,
        buttons: buttons ?? (type === 'mouseReleased' ? 0 : button === 'left' ? 1 : button === 'right' ? 2 : 0) });
const fingers = (type, points) =>
    send('Input.dispatchTouchEvent', { type, touchPoints: points.map(([x, y], k) => ({ x, y: y + canvasTop, id: k })) });
const key = (code, keyName, vk) => send('Input.dispatchKeyEvent', { type: 'keyDown', code, key: keyName, windowsVirtualKeyCode: vk })
    .then(() => send('Input.dispatchKeyEvent', { type: 'keyUp', code, key: keyName, windowsVirtualKeyCode: vk }));

// A drag from a to b in steps a frame apart; held: called before letting go.
async function drag(a, b, { steps = 40, modifiers = 0, button = 'left', held, midway } = {}) {
    if (touch) await fingers('touchStart', [a]); else await mouse('mousePressed', a[0], a[1], { button, modifiers });
    await later(30);
    for (let k = 1; k <= steps; k++) {
        const p = [a[0] + (b[0] - a[0]) * k / steps, a[1] + (b[1] - a[1]) * k / steps];
        if (touch) await fingers('touchMove', [p]); else await mouse('mouseMoved', p[0], p[1], { button, modifiers });
        await later(17);
        if (midway && k === Math.round(steps / 3)) await midway();
    }
    if (held) await held();
    if (touch) await fingers('touchEnd', []); else await mouse('mouseReleased', b[0], b[1], { button, modifiers });
    await later(100);
}
async function click(p, modifiers = 0) {
    if (touch) { await fingers('touchStart', [p]); await later(60); await fingers('touchEnd', []); }
    else { await mouse('mousePressed', p[0], p[1], { modifiers }); await later(30); await mouse('mouseReleased', p[0], p[1], { modifiers }); }
    await later(150);
}
// A box: shift + drag (mouse) or a long press then a drag (touch).
async function boxSelect(a, b, held) {
    if (!touch) return drag(a, b, { modifiers: SHIFT, held });
    await fingers('touchStart', [a]);
    await later(700);
    for (let k = 1; k <= 20; k++) {
        await fingers('touchMove', [[a[0] + (b[0] - a[0]) * k / 20, a[1] + (b[1] - a[1]) * k / 20]]);
        await later(17);
    }
    if (held) await held();
    await fingers('touchEnd', []);
    await later(150);
}

// The bodies on screen, by id (made ones: 0 .. bodies - 1).
const visible = async () => {
    const list = [];
    const s = await status();
    for (let b = 0; b < s.bodies; b++) {
        const w = await where(b);
        if (w.particles > 0 && w.x > 60 && w.x < width - 60 && w.y > 60 && w.y < height - canvasTop - 60 &&
            (await run(`Module._demo_body_at(${w.x}, ${w.y}, 12)`)) >= 0) // (not hidden by the surface)
            list.push({ body: b, ...w });
    }
    return list.sort((p, q) => q.particles - p.particles); // the biggest first (not a broken crate's crumbs)
};
// A point with no body under it (for turning the camera, a box's corner).
async function nothingNear(x, y) {
    for (let r = 0; r < 300; r += 15)
        for (const [dx, dy] of [[r, 0], [-r, 0], [0, r], [0, -r], [r, r], [-r, -r]]) {
            const p = [x + dx, y + dy];
            if ((await run(`Module._demo_body_at(${p[0]}, ${p[1]}, 30)`)) < 0) return p;
        }
    return [x, y];
}

say('page:', url, touch ? '(touch)' : '(mouse)');
say('  status', JSON.stringify(await status()));
let bodies = await visible();
say('  bodies on screen', bodies.map(b => b.body).join(' '));
if (bodies.length < 2) { say('too few bodies on screen'); process.exit(1); }

// 1. A body grabbed and dragged while paused (stepAlone moves it alone).
await key('Space', ' ', 32);
await later(300);
await where(0); // (a read: the copy owed since the last step made)
await later(300);
// (On the GPU what is read is a copy a few frames old: read until two
// reads apart agree, so what moved before the pause is not counted.)
bodies = await visible();
for (let tries = 0; tries < 20; tries++) {
    await later(200);
    const again = await visible();
    const settled = again.length === bodies.length &&
        again.every(o => { const p = bodies.find(q => q.body === o.body); return p && Math.abs(p.x - o.x) < 0.01 && Math.abs(p.y - o.y) < 0.01; });
    bodies = again;
    if (settled) break;
}
// (the nearest whole one: on the open ground, not in the throat)
let b = [...bodies].filter(o => o.particles >= 20).sort((p, q) => q.y - p.y)[0] ?? bodies[0];
await shot('paused-before');
let before = await where(b.body);
let towards = [Math.max(80, b.x - 200), Math.min(height - canvasTop - 80, b.y + 40)]; // (open ground)
await drag([b.x, b.y], towards, { steps: 60, midway: () => shot('paused-dragging'), held: async () => { await later(800); await shot('paused-holding'); } });
await later(500);
let after = await where(b.body);
say(`grab (paused): body ${b.body} moved ${distance(before, after).toFixed(1)} units; on screen ${before.x.toFixed(0)},${before.y.toFixed(0)} -> ${after.x.toFixed(0)},${after.y.toFixed(0)} (aimed at ${towards.map(Math.round)})`);
await shot('paused-after');
const others = [];
const counts = [];
const together = [];
for (const o of bodies)
    if (o.body !== b.body && await run(`Module._demo_together(${b.body}, ${o.body})`)) together.push(o.body);
if (together.length) say(`  moved with it (its parts): bodies ${together.join(' ')}`);
for (const o of bodies.filter(o => o.body !== b.body && !together.includes(o.body))) {
    const w = await where(o.body);
    if (w.particles === o.particles) others.push(distance(o, w)); // (one that broke since is measured on what is left)
    else counts.push(`body ${o.body} ${o.particles} -> ${w.particles} particles`);
}
if (counts.length) say('  broke since (bookkeeping of breaks read a frame late):', counts.join(', '));
say(`  the others moved at most ${Math.max(...others).toFixed(3)} units (paused): ${others.map(d => d.toFixed(3)).join(' ')}`);
await key('Space', ' ', 32);
await later(300);

// 2. Grabbed while running (with shift on a mouse: the whole body); the
// physics switched while held (--flip).
bodies = await visible();
b = bodies[Math.min(1, bodies.length - 1)];
before = await where(b.body);
towards = [Math.max(80, b.x - 200), Math.min(height - canvasTop - 80, b.y + 80)];
await drag([b.x, b.y], towards, { steps: 60, modifiers: touch ? 0 : SHIFT, held: async () => {
    if (flags.includes('--flip')) {
        say('  switching the physics while held:', await run('switchPhysics().then(() => state.onGpu)') ? 'GPU' : 'CPU');
        for (let k = 0; k < 30; k++) { await (touch ? fingers('touchMove', [towards]) : mouse('mouseMoved', towards[0], towards[1], { modifiers: SHIFT })); await later(17); }
    }
    await later(600);
    await shot('running-holding');
} });
after = await where(b.body);
say(`grab (running${touch ? '' : ', whole body'}): body ${b.body} moved ${distance(before, after).toFixed(1)} units; on screen -> ${after.x.toFixed(0)},${after.y.toFixed(0)} (aimed at ${towards.map(Math.round)})`);
await later(300);

// 3. Selected by a click (a tap); another added (shift, mouse); cleared.
await key('Space', ' ', 32); // (paused, so they stay put for the pictures)
await later(400);
bodies = await visible();
await click([bodies[0].x, bodies[0].y]);
say(`click on body ${bodies[0].body}: ${(await status()).selected} selected; delete button ${await run(`document.getElementById('delete').classList.contains('hidden') ? 'hidden' : 'shown'`)}`);
await shot('selected');
if (!touch) {
    await click([bodies[1].x, bodies[1].y], SHIFT);
    say(`shift + click on body ${bodies[1].body}: ${(await status()).selected} selected`);
    await key('Escape', 'Escape', 27);
    say(`Esc: ${(await status()).selected} selected`);
}
const empty = await nothingNear(40, 40);
await click([bodies[0].x, bodies[0].y]);
await click(empty);
say(`click on nothing (${empty}): ${(await status()).selected} selected`);

// 4. A box round the first two bodies on screen.
const xs = bodies.slice(0, 2).map(o => o.x), ys = bodies.slice(0, 2).map(o => o.y);
const a = await nothingNear(Math.min(...xs) - 50, Math.min(...ys) - 50);
const c = [Math.max(...xs) + 50, Math.max(...ys) + 50];
await boxSelect(a, c, () => shot('box'));
const boxed = (await status()).selected;
say(`box ${a.map(Math.round)} to ${c.map(Math.round)}: ${boxed} selected`);
await shot('boxed');

// 5. Deleted (Delete; on touch the Scene window's button).
let s0 = await status();
if (touch) await run(`document.getElementById('sceneWindow').classList.remove('hidden'), document.getElementById('delete').click()`);
else await key('Delete', 'Delete', 46);
for (let k = 0; k < 50 && (await status()).bodies === s0.bodies; k++) await later(100);
let s1 = await status();
say(`delete: bodies ${s0.bodies} -> ${s1.bodies}, particles ${s0.particles} -> ${s1.particles}, ${s1.selected} selected`);
await later(300);
await shot('deleted');
bodies = await visible();
if (!touch && bodies.length) {
    // The body under the cursor, nothing selected.
    await mouse('mouseMoved', bodies[0].x, bodies[0].y, { buttons: 0 });
    await later(100);
    say(`  the mouse over ${JSON.stringify(await run('hover'))}, a particle there: ${await run(`Module._demo_body_at(hover.x, hover.y, 12)`)}`);
    s0 = await status();
    await key('Backspace', 'Backspace', 8);
    for (let k = 0; k < 50 && (await status()).particles === s0.particles; k++) await later(100);
    s1 = await status();
    say(`Backspace over body ${bodies[0].body}: bodies ${s0.bodies} -> ${s1.bodies}, particles ${s0.particles} -> ${s1.particles}`);
}
await key('Space', ' ', 32);

// 6. The camera: turned (a drag on nothing), moved (right drag; two
// fingers together), zoomed (the wheel; a pinch).
const from = await nothingNear(width / 2, 40);
await drag(from, [from[0] + 150, from[1] + 40], { steps: 20 });
await later(200);
await shot('turned');
if (touch) {
    const m = [width / 2, (height - canvasTop) / 2];
    await fingers('touchStart', [[m[0] - 60, m[1]], [m[0] + 60, m[1]]]);
    for (let k = 1; k <= 20; k++) {
        await fingers('touchMove', [[m[0] - 60 - 6 * k, m[1] + 2 * k], [m[0] + 60 + 6 * k, m[1] + 2 * k]]);
        await later(17);
    }
    await fingers('touchEnd', []);
    await later(200);
    await shot('pinched');
} else {
    await drag(from, [from[0] - 100, from[1] + 60], { steps: 20, button: 'right' });
    for (let k = 0; k < 4; k++) {
        await send('Input.dispatchMouseEvent', { type: 'mouseWheel', x: width / 2, y: height / 2, deltaX: 0, deltaY: -100 });
        await later(50);
    }
    await later(200);
    await shot('moved-zoomed');
}

// 7. A scene loaded while a body is selected: the selection forgotten.
bodies = await visible();
if (bodies.length) await click([bodies[0].x, bodies[0].y]);
const selectedBefore = (await status()).selected;
await run(`loadScene('hump')`);
for (let k = 0; k < 100 && (await run('state.scene')) !== 'hump'; k++) await later(100);
await later(1000);
say(`scene loaded with ${selectedBefore} selected: ${(await status()).selected} selected after; ${JSON.stringify(await status())}`);
bodies = await visible();
if (bodies.length) {
    before = await where(bodies[0].body);
    await drag([bodies[0].x, bodies[0].y], [bodies[0].x + 120, bodies[0].y], { steps: 30 });
    after = await where(bodies[0].body);
    say(`grab on the new scene: body ${bodies[0].body} moved ${distance(before, after).toFixed(1)} units`);
}
await shot('new-scene');

say(`errors: ${errors}`);
socket.close();
chrome.kill();
await later(500);
fs.rmSync(profile, { recursive: true, force: true, maxRetries: 5 });
process.exit(0);
