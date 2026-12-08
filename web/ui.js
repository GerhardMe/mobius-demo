// The page around the demo (index.html): the status bar (what runs, and the
// toggles), the windows (dragged by their header, closed with ─, toggled
// from the bar), the loading bar, the keys, and live reload on localhost.
// The demo (demo.js, Mobius) calls in: mobiusLoading with what it is doing
// while it starts or loads a scene, mobiusScene when a scene has loaded,
// mobiusStatus once a second, mobiusSay with news, mobiusReady when it
// runs, mobiusSelected when the selection changes, mobiusCounts when
// bodies were deleted; and is called: _demo_load, _demo_toggle (pause,
// mesh), _demo_delete, the pointer's (_demo_camera, _demo_body_at,
// _demo_grab, _demo_aim, _demo_let_go, _demo_select, _demo_box,
// _demo_clear).
"use strict";

const $ = id => document.getElementById(id);

// The scenes Mobius brings (assets/scenes), each a line of what it shows.
const SCENES = [
    ["break", "crates thrown at a throat and a hump"],
    ["hump", "a lattice over a hump, one into a throat"],
    ["drift", "lattices drifting into each other"],
    ["wormhole", "shapes and ruins round a wormhole"],
    ["ruins", "ruins laid over flat ground, the hump and the throat"],
    ["creatures", "Displaced's creature (a rigid head, soft limbs) and soft starfish"],
    ["shapes", "rigid shapes: corners and edges, piled, pushed, over the hump"],
];

const state = { scene: "", bodies: 0, particles: 0, surface: "", paused: false, fps: 0, stepMs: 0, said: "" };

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

// What runs, in full; and short, for a phone's width (as mandel.page: the
// scene, its speed, paused, what was said; the CSS shows one of the two).
function statusText() {
    const parts = [], short = [];
    if (state.scene) {
        parts.push(`${state.scene}: ${state.bodies} bodies, ${state.particles} particles on ${state.surface.replace(/\.obj$/, "")}`);
        short.push(state.scene);
    }
    if (state.fps) {
        parts.push(`${Math.round(state.fps)} fps, step ${state.stepMs.toFixed(2)} ms`);
        short.push(`${Math.round(state.fps)} fps`);
    }
    if (state.paused) parts.push("paused"), short.push("paused");
    if (state.said) parts.push(state.said), short.push(state.said);
    return [parts.join(" | "), short.join(" | ")];
}

function showStatus() {
    const [full, short] = statusText();
    $("statusFull").textContent = full;
    $("statusShort").textContent = short;
    $("pause").textContent = state.paused ? "play" : "pause";
    $("pause").classList.toggle("on", state.paused);
    for (const li of $("scenes").children) li.classList.toggle("on", li.dataset.name === state.scene);
}

window.mobiusScene = (name, bodies, particles, surface) => {
    loading(null);
    Object.assign(state, { scene: name, bodies, particles, surface, said: "" });
    showStatus();
};
window.mobiusStatus = (fps, stepMs, paused) => {
    Object.assign(state, { fps, stepMs, paused: paused === 1 });
    showStatus();
    console.log(statusText()[0]);
};
window.mobiusSay = text => {
    console.log(text);
    state.said = text;
    showStatus();
};

// ------------------ what the demo does ------------------

const ready = () => window.mobiusReady === true;

// A scene loaded (over the demo's next few frames: it says each stage).
function loadScene(name) {
    if (!ready()) return;
    loading(`loading ${name}`);
    Module.ccall("demo_load", null, ["string"], [name]);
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

// ------------------ the pointer: camera, grab, select ------------------

// Mouse, touch and pen alike (pointer events), as Saddle's editor does
// with the mouse: a press on a body and a drag (DRAG pixels) grabs it
// (shift: the whole body, not turning); a click selects it (shift adds; on
// nothing clears); a drag on nothing turns the camera, with shift draws a
// box selecting the bodies with a particle in it; right drag moves the
// camera, the wheel zooms. Touch: one finger as the left button; a tap
// selects; two fingers pinch to zoom and move together to pan; a long
// press on nothing (LONG_PRESS) then a drag draws the box. Points go to the
// demo in CSS pixels from the canvas's top left.
const DRAG = { mouse: 4, touch: 8, pen: 6 }, REACH = { mouse: 12, touch: 24, pen: 16 };
const LONG_PRESS = 500; // ms
const ZOOM_STEP = 1.15; // the view's, a wheel step
const canvas = $("canvas"), box = $("selectBox");
const pointers = new Map(); // pointer id → its point now
// The gesture: mode "" none, "press" (down, not yet moved far: a click, a
// grab, a turn or a box to be), "grab", "turn", "move", "box", "pinch",
// "done" (the rest of a pinch: ignored until every finger is up).
const gesture = { mode: "", id: -1, type: "mouse", x0: 0, y0: 0, particle: -1, shift: false, timer: 0,
                  distance: 0, mx: 0, my: 0 };
let hover = { x: -1, y: -1 }; // the mouse over the canvas (for Delete)

const at = e => { const r = canvas.getBoundingClientRect(); return { x: e.clientX - r.left, y: e.clientY - r.top }; };
const call = (name, ...args) => (ready() ? Module["_" + name](...args) : 0);

function showBox(x0, y0, x1, y1) {
    box.classList.remove("hidden");
    Object.assign(box.style, { left: Math.min(x0, x1) + "px", top: Math.min(y0, y1) + "px",
                               width: Math.abs(x1 - x0) + "px", height: Math.abs(y1 - y0) + "px" });
}

// Two fingers: their distance and middle.
function pinchOf() {
    const [a, b] = [...pointers.values()];
    return { distance: Math.hypot(a.x - b.x, a.y - b.y), mx: (a.x + b.x) / 2, my: (a.y + b.y) / 2 };
}

function endGesture() {
    clearTimeout(gesture.timer);
    if (gesture.mode === "grab") call("demo_let_go");
    box.classList.add("hidden");
    canvas.style.cursor = "";
    gesture.mode = pointers.size > 0 ? "done" : "";
}

canvas.addEventListener("pointerdown", e => {
    if (!ready()) return;
    const p = at(e);
    pointers.set(e.pointerId, p);
    canvas.setPointerCapture(e.pointerId);
    e.preventDefault();
    if (pointers.size === 2 && e.pointerType !== "mouse" && ["press", "turn", "box"].includes(gesture.mode)) {
        // A second finger: the first's press forgotten, a pinch.
        clearTimeout(gesture.timer);
        box.classList.add("hidden");
        Object.assign(gesture, { mode: "pinch" }, pinchOf());
        return;
    }
    if (pointers.size > 1 || gesture.mode) return; // (more fingers while grabbing or pinching)
    Object.assign(gesture, { id: e.pointerId, type: e.pointerType, x0: p.x, y0: p.y, shift: e.shiftKey, particle: -1 });
    if (e.pointerType === "mouse" && e.button !== 0) {
        gesture.mode = e.button === 2 ? "move" : "turn";
        return;
    }
    gesture.mode = "press";
    gesture.particle = call("demo_body_at", p.x, p.y, REACH[e.pointerType] || 12);
    if (e.pointerType !== "mouse" && gesture.particle < 0)
        gesture.timer = setTimeout(() => {
            if (gesture.mode !== "press") return;
            gesture.mode = "box";
            showBox(gesture.x0, gesture.y0, gesture.x0, gesture.y0);
            if (navigator.vibrate) navigator.vibrate(20);
        }, LONG_PRESS);
});

canvas.addEventListener("pointermove", e => {
    const p = at(e);
    if (e.pointerType === "mouse") hover = p;
    if (!pointers.has(e.pointerId)) return hoverOver(p, e.pointerType);
    const last = pointers.get(e.pointerId);
    pointers.set(e.pointerId, p);
    if (gesture.mode === "pinch") {
        if (pointers.size < 2) return;
        const now = pinchOf();
        if (gesture.distance > 0 && now.distance > 0) call("demo_camera", 2, Math.log(now.distance / gesture.distance) / Math.log(ZOOM_STEP), 0);
        call("demo_camera", 1, now.mx - gesture.mx, now.my - gesture.my);
        Object.assign(gesture, now);
        return;
    }
    if (e.pointerId !== gesture.id) return;
    if (gesture.mode === "press" && Math.hypot(p.x - gesture.x0, p.y - gesture.y0) >= (DRAG[gesture.type] || 4)) {
        clearTimeout(gesture.timer);
        if (gesture.particle >= 0 && call("demo_grab", gesture.particle, p.x, p.y, gesture.shift ? 1 : 0)) {
            gesture.mode = "grab";
            canvas.style.cursor = "grabbing";
        } else if (gesture.particle < 0 && gesture.shift) {
            gesture.mode = "box";
        } else {
            gesture.mode = "turn";
            call("demo_camera", 0, p.x - gesture.x0, p.y - gesture.y0);
            return;
        }
    }
    if (gesture.mode === "grab") call("demo_aim", p.x, p.y);
    else if (gesture.mode === "turn") call("demo_camera", 0, p.x - last.x, p.y - last.y);
    else if (gesture.mode === "move") call("demo_camera", 1, p.x - last.x, p.y - last.y);
    else if (gesture.mode === "box") showBox(gesture.x0, gesture.y0, p.x, p.y);
});

function pointerUp(e) {
    if (!pointers.has(e.pointerId)) return;
    const p = pointers.get(e.pointerId);
    pointers.delete(e.pointerId);
    if (gesture.mode === "pinch" || gesture.mode === "done") {
        if (pointers.size === 0) gesture.mode = "";
        else gesture.mode = "done";
        return;
    }
    if (e.pointerId !== gesture.id) return;
    if (gesture.mode === "press" && e.type === "pointerup")
        call("demo_select", gesture.particle, gesture.shift ? 1 : 0); // a click, a tap
    else if (gesture.mode === "box" && e.type === "pointerup")
        call("demo_box", gesture.x0, gesture.y0, p.x, p.y, gesture.shift ? 1 : 0);
    endGesture();
}
canvas.addEventListener("pointerup", pointerUp);
canvas.addEventListener("pointercancel", pointerUp);

// Over a body the cursor says it can be grabbed (looked for once a frame
// at most: the surface's pick costs a millisecond or two).
let hoverAsked = false;
function hoverOver(p, type) {
    if (type !== "mouse" || hoverAsked || gesture.mode) return;
    hoverAsked = true;
    requestAnimationFrame(() => {
        hoverAsked = false;
        if (!gesture.mode) canvas.style.cursor = call("demo_body_at", hover.x, hover.y, REACH.mouse) >= 0 ? "grab" : "";
    });
}
canvas.addEventListener("pointerleave", e => { if (e.pointerType === "mouse") hover = { x: -1, y: -1 }; });

canvas.addEventListener("wheel", e => {
    e.preventDefault();
    call("demo_camera", 2, e.deltaY < 0 ? 1 : -1, 0);
}, { passive: false });

window.mobiusSelected = n => {
    $("delete").classList.toggle("hidden", n === 0);
};
window.mobiusCounts = (bodies, particles) => {
    Object.assign(state, { bodies, particles });
    showStatus();
};

// Deletes what is selected (or, with nothing selected, the body under the
// mouse).
function deleteBodies(x = -1, y = -1) {
    if (!ready()) return;
    if (gesture.mode === "grab") endGesture();
    Module._demo_delete(x, y);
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
$("restart").addEventListener("click", () => state.scene && loadScene(state.scene));
$("pause").addEventListener("click", () => { state.paused = toggle(0) === 1; showStatus(); });
$("delete").addEventListener("click", () => deleteBodies());
$("mesh").addEventListener("change", () => { $("mesh").checked = toggle(1) === 1; });
window.addEventListener("keydown", e => {
    if (e.target.closest("input")) return;
    if (e.code === "Delete" || e.code === "Backspace") { deleteBodies(hover.x, hover.y); e.preventDefault(); }
    else if (e.code === "Escape") call("demo_clear");
    else if (e.code === "Space") { state.paused = toggle(0) === 1; showStatus(); e.preventDefault(); }
    else if (e.code === "KeyG") $("mesh").checked = toggle(1) === 1;
});
showStatus();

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

const demoScript = document.createElement("script");
demoScript.src = "demo.js";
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
