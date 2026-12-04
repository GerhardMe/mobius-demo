// The page around the demo (index.html): the status bar (what runs, and the
// toggles), the windows (dragged by their header, closed with ─, toggled
// from the bar), the loading bar, the keys, and live reload on localhost.
// The demo (demo.js, Mobius) calls in: mobiusLoading with what it is doing
// while it starts or loads a scene, mobiusScene when a scene has loaded,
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
    ["ruins", "ruins laid over flat ground, the hump and the throat"],
];

const state = { scene: "", bodies: 0, particles: 0, surface: "", onGpu: true, noGpu: "", paused: false,
                fps: 0, stepMs: 0, gpuMs: -1, said: "", picked: "" };

// ------------------ loading bar ------------------

// What is loading, and how much of it has come (0 to 1; null: unknown, a
// stripe going across); loading(null) hides it.
function loading(what, part = null) {
    $("loading").classList.toggle("hidden", what === null);
    if (what === null) return;
    $("loadingWhat").textContent = what;
    $("loadingTrack").classList.toggle("busy", part === null);
    $("loadingBar").style.transform = part === null ? "" : `scaleX(${part})`;
}

window.mobiusLoading = what => loading(what || null);

// ------------------ status bar ------------------

function showStatus() {
    const parts = [];
    if (state.scene) parts.push(`${state.scene}: ${state.bodies} bodies, ${state.particles} particles on ${state.surface.replace(/\.obj$/, "")}`);
    if (state.fps) {
        let speed = `${Math.round(state.fps)} fps, step ${state.stepMs.toFixed(2)} ms`;
        if (state.onGpu && state.gpuMs >= 0) speed += ` (GPU ${state.gpuMs.toFixed(2)} ms)`;
        parts.push(speed);
    }
    if (state.picked) parts.push(state.picked);
    if (state.paused) parts.push("paused");
    if (state.noGpu) parts.push(`${state.noGpu}: CPU and WebGL2`);
    if (state.said) parts.push(state.said);
    $("status").textContent = parts.join(" | ");
    const physics = $("physicsToggle");
    physics.textContent = "Physics: " + (state.onGpu ? "GPU" : "CPU");
    physics.classList.toggle("off", !!state.noGpu);
    physics.title = state.noGpu ? `GPU off: ${state.noGpu}` : "P";
    $("pause").textContent = state.paused ? "play" : "pause";
    $("pause").classList.toggle("on", state.paused);
    for (const li of $("scenes").children) li.classList.toggle("on", li.dataset.name === state.scene);
}

window.mobiusScene = (name, bodies, particles, surface) => {
    loading(null);
    Object.assign(state, { scene: name, bodies, particles, surface, said: "" });
    pick.start();
    showStatus();
};
window.mobiusStatus = (onGpu, fps, stepMs, gpuMs, paused) => {
    Object.assign(state, { onGpu: onGpu === 1, fps, stepMs, gpuMs, paused: paused === 1 });
    pick.measured(fps);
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
    loading(`loading ${name}`);
    if (!(await Module.ccall("demo_load", "number", ["string"], [name], { async: true }))) loading(null);
}

async function switchPhysics() {
    if (!ready() || window.mobiusNoGpu) return;
    try {
        state.onGpu = (await Module._demo_physics(state.onGpu ? 0 : 1)) === 1;
    } catch (e) {
        console.warn("switching the physics: " + e);
    }
    showStatus();
}

// Switched by hand (the button, P): the choice is the user's from then on.
async function togglePhysics() {
    pick.off();
    await switchPhysics();
}

// The physics where it is fastest, chosen anew for each scene: the GPU as
// it starts, and if it falls short of the display's rate, the CPU tried;
// the one with the more frames a second (by a tenth) kept. Each measured
// over a second after two to settle (a switch, a load). Off once the user
// switches by hand, or chose in the address (?physics=), or without WebGPU.
const pick = {
    on: !new URLSearchParams(location.search).has("physics"),
    refresh: 60, // the display's frames a second (measured while the page loads)
    phase: "", wait: 0, first: 0,
    start() {
        this.phase = this.on && !window.mobiusNoGpu ? "first" : "";
        this.wait = 2;
        state.picked = "";
    },
    off() {
        this.on = false;
        this.phase = "";
        state.picked = "";
    },
    async measured(fps) {
        if (!this.phase || state.paused || this.wait-- > 0) return;
        const here = state.onGpu ? "GPU" : "CPU", there = state.onGpu ? "CPU" : "GPU";
        if (this.phase === "first") {
            if (fps >= 0.9 * this.refresh) {
                state.picked = `auto: ${here}, full speed`;
                this.phase = "";
                return;
            }
            this.first = fps;
            this.phase = "second";
            this.wait = 2;
            await switchPhysics();
            return;
        }
        this.phase = "";
        const kept = fps > 1.1 * this.first;
        state.picked = kept ? `auto: ${here}, ${Math.round(fps)} fps against ${Math.round(this.first)} on the ${there}`
                            : `auto: ${there}, ${Math.round(this.first)} fps against ${Math.round(fps)} on the ${here}`;
        if (!kept) await switchPhysics();
        showStatus();
    },
};
{
    // The display's rate: a second of frames while the demo downloads.
    let frames = 0;
    const from = performance.now();
    const count = now => {
        frames++;
        if (now - from < 1000) requestAnimationFrame(count);
        else pick.refresh = Math.max(30, frames * 1000 / (now - from));
    };
    requestAnimationFrame(count);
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
$("restart").addEventListener("click", () => state.scene && loadScene(state.scene));
$("pause").addEventListener("click", () => { state.paused = toggle(0) === 1; showStatus(); });
$("mesh").addEventListener("change", () => { $("mesh").checked = toggle(1) === 1; });
window.addEventListener("keydown", e => {
    if (e.target.closest("input")) return;
    if (e.code === "KeyP") togglePhysics();
    else if (e.code === "Space") { state.paused = toggle(0) === 1; showStatus(); e.preventDefault(); }
    else if (e.code === "KeyG") $("mesh").checked = toggle(1) === 1;
});
// (The demo says when it runs, and whether it found WebGPU.)
const started = setInterval(() => {
    if (!ready()) return;
    clearInterval(started);
    state.noGpu = window.mobiusNoGpu || "";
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

// (Emscripten says how much of the data has come: "Downloading data...
// (loaded/total)"; the code then starts, and says what it does itself.)
var Module = {
    canvas: $("canvas"), print: t => console.log(t), printErr: t => console.warn(t),
    setStatus: text => {
        const got = /^Downloading data\.\.\. \((\d+)\/(\d+)\)/.exec(text);
        if (got) loading(`downloading ${(got[2] / 1e6).toFixed(1)} MB`, got[1] / got[2]);
        else if (text.startsWith("Downloading")) loading("downloading");
        else if (text) loading("starting");
    },
};
loading("downloading");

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
