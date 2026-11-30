// The page around the demo (index.html): the status bar (what runs, and the
// toggles), the windows (dragged by their header, closed with ─, toggled
// from the bar), the about page, the keys, and live reload on localhost.
// The demo (demo.js, Mobius) calls in: mobiusScene when a scene has loaded,
// mobiusStatus once a second, mobiusSay with news, mobiusReady when it
// runs; and is called: _demo_load and _demo_physics (they may wait for the
// GPU), _demo_toggle (pause, mesh).
"use strict";

const $ = id => document.getElementById(id);

// The scenes Mobius brings (assets/scenes), each a line of what it shows.
const SCENES = [
    ["break", "crates thrown at a throat and a hump"],
    ["hump", "a lattice over a hump, one into a throat"],
    ["drift", "lattices drifting into each other"],
    ["wormhole", "shapes and ruins round a wormhole"],
];

const state = { scene: "", bodies: 0, particles: 0, surface: "", onGpu: true, noGpu: false, paused: false,
                fps: 0, stepMs: 0, gpuMs: -1, said: "" };

// ------------------ status bar ------------------

function showStatus() {
    const parts = [];
    if (state.scene) parts.push(`${state.scene}: ${state.bodies} bodies, ${state.particles} particles on ${state.surface.replace(/\.obj$/, "")}`);
    if (state.fps) {
        let speed = `${Math.round(state.fps)} fps, step ${state.stepMs.toFixed(2)} ms`;
        if (state.onGpu && state.gpuMs >= 0) speed += ` (GPU ${state.gpuMs.toFixed(2)} ms)`;
        parts.push(speed);
    }
    if (state.paused) parts.push("paused");
    if (state.noGpu) parts.push("no WebGPU here: CPU and WebGL2");
    if (state.said) parts.push(state.said);
    $("status").textContent = parts.join(" | ");
    const physics = $("physicsToggle");
    physics.textContent = "Physics: " + (state.onGpu ? "GPU" : "CPU");
    physics.classList.toggle("off", state.noGpu);
    physics.title = state.noGpu ? "This browser has no WebGPU" : "P";
    $("pause").textContent = state.paused ? "play" : "pause";
    $("pause").classList.toggle("on", state.paused);
    for (const li of $("scenes").children) li.classList.toggle("on", li.dataset.name === state.scene);
}

window.mobiusScene = (name, bodies, particles, surface) => {
    Object.assign(state, { scene: name, bodies, particles, surface, said: "" });
    showStatus();
};
window.mobiusStatus = (onGpu, fps, stepMs, gpuMs, paused) => {
    Object.assign(state, { onGpu: onGpu === 1, fps, stepMs, gpuMs, paused: paused === 1 });
    showStatus();
    console.log($("status").textContent);
};
window.mobiusSay = text => {
    console.log(text);
    state.said = text;
    showStatus();
};

// ------------------ what the demo does ------------------

const ready = () => window.mobiusReady === true;

async function loadScene(name) {
    if (!ready()) return;
    state.said = `loading ${name}…`;
    showStatus();
    await Module.ccall("demo_load", "number", ["string"], [name], { async: true });
}

async function togglePhysics() {
    if (!ready() || window.mobiusNoGpu) return;
    try {
        state.onGpu = (await Module._demo_physics(state.onGpu ? 0 : 1)) === 1;
    } catch (e) {
        console.warn("switching the physics: " + e);
    }
    showStatus();
}

function toggle(what) {
    if (!ready()) return 0;
    return Module._demo_toggle(what);
}

// ------------------ windows ------------------

// A window dragged by its header; ─ hides it (its toggle in the bar shows
// it again).
function windowed(win) {
    const header = win.querySelector(".appHeader");
    let from = null;
    header.addEventListener("pointerdown", e => {
        if (e.target.closest(".appClose")) return;
        from = { x: e.clientX - win.offsetLeft, y: e.clientY - win.offsetTop };
        header.setPointerCapture(e.pointerId);
    });
    header.addEventListener("pointermove", e => {
        if (!from) return;
        const x = Math.max(0, Math.min(window.innerWidth - win.offsetWidth, e.clientX - from.x));
        const y = Math.max(0, Math.min(window.innerHeight - win.offsetHeight, e.clientY - from.y));
        win.style.left = x + "px";
        win.style.top = y + "px";
        win.style.right = "auto";
    });
    header.addEventListener("pointerup", () => (from = null));
    win.querySelector(".appClose").addEventListener("click", () => win.classList.add("hidden"));
}

// ------------------ wiring ------------------

for (const [name, about] of SCENES) {
    const li = document.createElement("li");
    li.dataset.name = name;
    li.innerHTML = `<span>${name}</span><span class="about">${about}</span>`;
    li.addEventListener("click", () => loadScene(name));
    $("scenes").appendChild(li);
}
windowed($("sceneWindow"));
if (window.innerWidth <= 768) $("sceneWindow").classList.add("hidden");
$("sceneToggle").addEventListener("click", () => $("sceneWindow").classList.toggle("hidden"));
$("physicsToggle").addEventListener("click", togglePhysics);
$("infoToggle").addEventListener("click", () => $("info").classList.toggle("hidden"));
$("infoClose").addEventListener("click", () => $("info").classList.add("hidden"));
$("restart").addEventListener("click", () => state.scene && loadScene(state.scene));
$("pause").addEventListener("click", () => { state.paused = toggle(0) === 1; showStatus(); });
$("mesh").addEventListener("change", () => { $("mesh").checked = toggle(1) === 1; });
window.addEventListener("keydown", e => {
    if (e.target.closest("input")) return;
    if (e.code === "KeyP") togglePhysics();
    else if (e.code === "Space") { state.paused = toggle(0) === 1; showStatus(); e.preventDefault(); }
    else if (e.code === "KeyG") $("mesh").checked = toggle(1) === 1;
    else if (e.code === "Escape") $("info").classList.add("hidden");
});
// (The demo says when it runs, and whether it found WebGPU.)
const started = setInterval(() => {
    if (!ready()) return;
    clearInterval(started);
    state.noGpu = window.mobiusNoGpu === true;
    if (state.noGpu) state.onGpu = false;
    showStatus();
}, 100);
state.onGpu = new URLSearchParams(location.search).get("physics") !== "cpu";
showStatus();

// ?flip=SECONDS: the physics switched after that long, and back after as
// long again (a check of the switch both ways).
const flip = Number(new URLSearchParams(location.search).get("flip"));
if (flip > 0) {
    const later = s => new Promise(r => setTimeout(r, s * 1000));
    (async () => {
        while (!ready()) await later(0.2);
        for (let k = 0; k < 2; k++) {
            await later(flip);
            await togglePhysics();
            console.log("switched: " + (state.onGpu ? "GPU" : "CPU"));
        }
    })();
}

var Module = { canvas: $("canvas"), print: t => console.log(t), printErr: t => console.warn(t) };

// The demo, built with JSPI where the browser has it (it may then wait for
// the GPU); else (Safari, every browser on iOS) the build that never waits:
// the CPU and WebGL2. (?nojspi=1: that build anyway.)
const demoScript = document.createElement("script");
const jspi = typeof WebAssembly.Suspending === "function" && !new URLSearchParams(location.search).has("nojspi");
demoScript.src = jspi ? "demo.js" : "demo-nojspi.js";
document.body.appendChild(demoScript);

// Live reload, on localhost only: the page reloads when a new build lands.
if (location.hostname === "localhost" || location.hostname === "127.0.0.1") {
    let built = null;
    setInterval(async () => {
        try {
            const now = (await (await fetch("version.txt", { cache: "no-store" })).text()).trim();
            if (built !== null && now !== built) location.reload();
            built = now;
        } catch (e) {}
    }, 1000);
}
