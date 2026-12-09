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
    ["drift", "the wormhole: lattices drift into each other round still blocks; the creature into the throat"],
    ["globe", "a sphere: bodies set off side by side to the north meet at the pole"],
    ["ring", "a torus: bodies round its outside and through its hole"],
    ["strip", "a Möbius strip: bodies go round and come back on its other side, mirrored"],
    ["diamond", "a plane: a diamond bobs slowly through it, its cut a turning square that grows and shrinks, shoving the bodies round it"],
];
// The surfaces a new map can be made on (assets/surfaces; new:NAME), each a
// line of what it is.
const SURFACES = [
    ["plane", "flat ground, open at its edges"],
    ["sphere", "closed, curved alike everywhere"],
    ["torus", "a ring: curved outwards outside, saddle-shaped inside"],
    ["mobius", "a Möbius strip: one side, one edge; once round, all is mirrored"],
    ["wormhole", "two sheets joined by a wormhole's throat, a hump on one"],
];
// The toolbox. Shapes: an outline shape, rigid (a shape body), dynamic (a
// body of particles, of the stiffness and strength chosen) or static
// (walls). Models: the drawings (in assets/objects), each made as set here:
// static or a body of a material, its size, its particles across it
// (across).
const SHAPES = [
    { name: "square", shape: "square", size: 24 },
    { name: "circle", shape: "circle", size: 20 },
    { name: "triangle", shape: "triangle", size: 30 },
];
const MODELS = [
    { name: "crate", file: "crate.svg", size: 24, across: 8, stiffness: "rigid", strength: "brittle", structure: "triangle" },
    { name: "plank", file: "plank.svg", size: 40, stiffness: "rigid", strength: "strong", structure: "shape" },
    { name: "blob", file: "blob.svg", size: 28, across: 10, stiffness: "soft", strength: "tough", structure: "irregular" },
    { name: "ball", file: "ball.svg", size: 20, across: 8, stiffness: "soft", strength: "unbreakable", structure: "triangle" },
    { name: "starfish", file: "starfish.svg", size: 18, across: 24, stiffness: "soft", strength: "unbreakable", structure: "irregular" },
    { name: "creature", file: "creature.svg", size: 26, stiffness: "rigid", strength: "unbreakable", structure: "triangle" },
    { name: "ruin", file: "ruin.svg", size: 60, still: true },
    { name: "shrine", file: "cow_shrine.svg", size: 50, still: true },
];
// The shapes' choices: how one is made, and a dynamic one's material.
const CHOICES = {
    kind: ["rigid", "dynamic", "static"],
    stiffness: ["rigid", "soft", "softer"],
    strength: ["brittle", "strong", "tough", "unbreakable"],
};
const shapeChoice = { kind: "rigid", stiffness: "soft", strength: "tough" };
// The outline shapes' icons (the models' are their files).
const ICONS = {
    square: '<svg viewBox="-12 -12 24 24"><rect x="-9" y="-9" width="18" height="18" fill="#ffd65a" fill-opacity="0.5" stroke="#ffd65a"/></svg>',
    circle: '<svg viewBox="-12 -12 24 24"><circle r="9" fill="#78dcff" fill-opacity="0.5" stroke="#78dcff"/></svg>',
    triangle: '<svg viewBox="-12 -12 24 24"><polygon points="0,-10 9,8 -9,8" fill="#ff82aa" fill-opacity="0.5" stroke="#ff82aa"/></svg>',
};

// A scene's name as shown (a new map's: its surface's).
const shown = name => name.startsWith("new:") ? `new ${name.slice(4).replace("_", " ")}` : name;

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
        parts.push(`${shown(state.scene)}: ${state.bodies} bodies, ${state.particles} particles on ${state.surface.replace(/\.obj$/, "")}`);
        short.push(shown(state.scene));
    }
    if (state.fps) {
        // (speed: the world's time against real time, said when it falls
        // behind.)
        const slow = !state.paused && state.speed < 0.95 ? `, ${Math.round(100 * state.speed)}% speed` : "";
        parts.push(`${Math.round(state.fps)} fps${slow}, step ${state.stepMs.toFixed(2)} ms`);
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
    for (const card of document.querySelectorAll(".card")) card.classList.toggle("on", card.dataset.name === state.scene);
    $("levelsToggle").classList.toggle("on", !$("levelsWindow").classList.contains("hidden"));
}

window.mobiusScene = (name, bodies, particles, surface) => {
    loading(null);
    if (picked) sendTool();
    Object.assign(state, { scene: name, bodies, particles, surface, said: "" });
    showStatus();
};
window.mobiusStatus = (fps, stepMs, paused, speed) => {
    Object.assign(state, { fps, stepMs, paused: paused === 1, speed });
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
        // (Placed where it shows: a centred one's transform taken off.)
        const r = win.getBoundingClientRect();
        win.style.transform = "none";
        win.style.left = r.left + "px";
        from = { x: e.clientX - r.left, y: e.clientY - r.top };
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
    win.querySelector(".appClose").addEventListener("click", () => { win.classList.add("hidden"); showStatus(); });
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
    if (picked) return; // (the tool's: a tap puts one, a drag sizes it)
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
    if (picked && e.pointerType === "mouse" && !gesture.mode) call("demo_ghost", p.x, p.y);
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
    if (gesture.mode === "press" && picked && Math.hypot(p.x - gesture.x0, p.y - gesture.y0) >= (DRAG[gesture.type] || 4))
        gesture.mode = "stretch";
    if (gesture.mode === "stretch") {
        const got = call("demo_stretch", gesture.x0, gesture.y0, p.x, p.y);
        if (got > 0) { size = got; showTool(); }
        return;
    }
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
    if (gesture.mode === "press" && e.type === "pointerup" && picked)
        call("demo_place", p.x, p.y); // a tap with a tool: one put there
    else if (gesture.mode === "stretch" && e.type === "pointerup")
        call("demo_place", gesture.x0, gesture.y0); // as sized and turned
    else if (gesture.mode === "press" && e.type === "pointerup")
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
canvas.addEventListener("pointerleave", e => {
    if (e.pointerType === "mouse") hover = { x: -1, y: -1 };
    call("demo_ghost", -1, -1);
});

canvas.addEventListener("wheel", e => {
    e.preventDefault();
    call("demo_camera", 2, e.deltaY < 0 ? 1 : -1, 0);
}, { passive: false });

// ------------------ the toolbox ------------------

// The tool picked (its SHAPES or MODELS entry; null: none), as the demo
// makes it (toolSpec: a shape by shapeChoice), its size and turn (a pick
// starts them at its own; a drag on the surface sets them: demo_stretch).
let picked = null, size = 24, turn = 0;
function made(t) {
    if (t.file) return { across: 6, still: false, stiffness: "rigid", strength: "strong", structure: "shape", ...t };
    const k = shapeChoice.kind;
    return { ...t, across: 7, still: k === "static", stiffness: k === "dynamic" ? shapeChoice.stiffness : "rigid",
             strength: k === "dynamic" ? shapeChoice.strength : "unbreakable", structure: k === "dynamic" ? "triangle" : "shape" };
}
function sendTool() {
    if (!ready()) return;
    const t = picked ? made(picked) : {};
    Module.ccall("demo_tool", null, ["string", "string", "number", "string", "string", "string", "number", "number", "number"],
                 [t.shape || "", t.file || "", t.still ? 1 : 0, t.stiffness || "rigid", t.strength || "strong",
                  t.structure || "shape", size, turn, t.across || 6]);
    if (!picked) call("demo_ghost", -1, -1);
}
function showTool() {
    for (const el of document.querySelectorAll(".tool")) el.classList.toggle("on", !!picked && el.dataset.name === picked.name);
    for (const row of document.querySelectorAll(".choice"))
        for (const w of row.children) w.classList.toggle("on", w.textContent === shapeChoice[row.dataset.row]);
    for (const el of document.querySelectorAll(".soft")) el.classList.toggle("hidden", shapeChoice.kind !== "dynamic");
    $("toolHint").textContent = picked
        ? `${picked.name}, ${Math.round(size)} units: tap to put one there, or drag from its middle to size and turn it`
        : "drag one onto the surface, or pick one and drag on the surface";
    $("toolboxToggle").classList.toggle("on", !$("toolbox").classList.contains("hidden"));
}
// Picks a tool (again: puts it away, unless keep), at its own size, unturned.
function pick(t, keep = false) {
    picked = picked && picked.name === t.name && !keep ? null : t;
    size = t.size;
    turn = 0;
    sendTool();
    showTool();
}
// A tile: picked by a tap; dragged onto the canvas, put where it is let go
// (its outline following the pointer over the surface).
function tile(list, t) {
    const div = document.createElement("div");
    div.className = "tool";
    div.dataset.name = t.name;
    div.innerHTML = (t.file ? `<img alt="" draggable="false" src="objects/${t.file}">` : ICONS[t.shape]) + t.name;
    let from = null, dragging = false;
    div.addEventListener("pointerdown", e => {
        from = { x: e.clientX, y: e.clientY };
        dragging = false;
        div.setPointerCapture(e.pointerId);
        e.preventDefault();
    });
    div.addEventListener("pointermove", e => {
        if (!from) return;
        if (!dragging && Math.hypot(e.clientX - from.x, e.clientY - from.y) > 6) {
            dragging = true;
            pick(t, true);
        }
        if (dragging) {
            const p = at(e), over = document.elementFromPoint(e.clientX, e.clientY) === canvas;
            call("demo_ghost", over ? p.x : -1, over ? p.y : -1);
        }
    });
    const up = e => {
        if (!from) return;
        if (!dragging) pick(t);
        else if (document.elementFromPoint(e.clientX, e.clientY) === canvas) {
            const p = at(e);
            call("demo_place", p.x, p.y);
        }
        from = null;
    };
    div.addEventListener("pointerup", up);
    div.addEventListener("pointercancel", () => (from = null));
    $(list).appendChild(div);
}
for (const t of SHAPES) tile("shapes", t);
for (const t of MODELS) tile("models", t);
for (const row of document.querySelectorAll(".choice"))
    for (const word of CHOICES[row.dataset.row]) {
        const span = document.createElement("span");
        span.textContent = word;
        span.addEventListener("click", () => {
            shapeChoice[row.dataset.row] = word;
            if (picked && picked.shape) sendTool();
            showTool();
        });
        row.appendChild(span);
    }
windowed($("toolbox"));
$("toolboxToggle").addEventListener("click", () => { $("toolbox").classList.toggle("hidden"); showTool(); });
showTool();

window.mobiusSelected = n => {
    state.selected = n;
    for (const id of ["deleteToggle", "deleteBar"]) $(id).classList.toggle("hidden", n === 0);
};
$("deleteToggle").addEventListener("click", () => deleteBodies());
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

// The levels: a card per scene and per surface (a picture made by
// tools/previews.sh, the name, its line); one picked is loaded, the window
// closed.
function card(list, name, label, about) {
    const div = document.createElement("div");
    div.className = "card";
    div.dataset.name = name;
    div.innerHTML = `<img alt="" loading="lazy" src="previews/${name.replace(":", "-")}.png"><div class="name">${label}</div><div class="about">${about}</div>`;
    div.addEventListener("click", () => {
        loadScene(name);
        $("levelsWindow").classList.add("hidden");
        showStatus();
    });
    $(list).appendChild(div);
}
for (const [name, about] of SCENES) card("scenes", name, name, about);
for (const [name, about] of SURFACES) card("surfaces", "new:" + name, name.replace("_", " "), about);
windowed($("levelsWindow"));
$("levelsToggle").addEventListener("click", () => { $("levelsWindow").classList.toggle("hidden"); showStatus(); });
// Open at first unless the address names a scene.
if (!new URLSearchParams(location.search).has("scene")) $("levelsWindow").classList.remove("hidden");
window.addEventListener("keydown", e => {
    if (e.target.closest("input")) return;
    if (e.code === "Delete" || e.code === "Backspace") { deleteBodies(hover.x, hover.y); e.preventDefault(); }
    else if (e.code === "Escape") {
        if (!$("levelsWindow").classList.contains("hidden")) { $("levelsWindow").classList.add("hidden"); showStatus(); }
        else if (picked) { picked = null; sendTool(); showTool(); }
        else call("demo_clear");
    }
    else if (e.code === "KeyT") { $("toolbox").classList.toggle("hidden"); showTool(); }
    else if (e.code === "KeyL") { $("levelsWindow").classList.toggle("hidden"); showStatus(); }
    else if (e.code === "Space") { state.paused = toggle(0) === 1; showStatus(); e.preventDefault(); }
    else if (e.code === "KeyG") toggle(1);
    else if (e.code === "KeyR" && state.scene) loadScene(state.scene);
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
