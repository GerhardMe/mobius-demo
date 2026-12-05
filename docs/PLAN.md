# Plan

## B1. One scene running and drawn in the browser — done (2026-11-29)

The scene (`?scene=`) stepped on the GPU through the browser's WebGPU,
drawn as Saddle draws it (its MapView and GlMap ported: the surface lit per
corner, its mesh's edges in debug, the level's edge, the bodies drawn by
the physics on the GPU, supersampled 2 × 2), the camera Saddle's (turn,
move, zoom). Mobius gained the bodies' drawing on WebGPU (the GLSL draw
program in WGSL). Checked against `saddle --view-save` (break.json from the
front at t 0, from above with the mesh at t 2, close on a body at t 2): the
same look. Headless Chromium, Intel UHD 620: 59 frames a second on hump
(the display's), 42–44 on break and wormhole; the CPU's part 0.8 ms.

## B1.5. Fallbacks — done (2026-11-29)

- The physics switched between the GPU and the CPU while it runs (a button,
  P; Mobius's `ParticleWorld::setGpu`, called through a JSPI export since
  going to the CPU waits for the GPU's world). Checked: GPU → CPU → GPU in
  one run.
- The bodies made on the CPU for a world stepped there (Mobius's
  `meshBodies`, the GPU's look, layers and order): 6 of 439,000 pixels
  differ from the GPU's drawing.
- No WebGPU (no `navigator.gpu`, or no adapter: Firefox, and Chromium on
  Linux without flags): the physics on the CPU, drawn with WebGL2 (Saddle's
  GlMap in GLSL ES 3.00). Checked in headless Chromium without WebGPU: 11
  of 439,000 pixels differ from WebGPU's picture.
- Found: on this laptop the CPU (threaded WebAssembly) steps break.json at
  60 frames a second, 4.6 ms a step; the Intel GPU 42–44. Small scenes are
  the CPU's.

## B2a. The page's frame, in mandel.page's manner — done (2026-11-29)

mandel.page's design language (the user's own site): black, a thin status
bar (what runs on the left; Scene | Physics | Built by Gerhard | ? on the
right, underlined on hover), floating translucent windows with a hairline
border in the accent (the bodies' gold here) and an uppercase draggable
header, an about page in a book face. The Scene window: the scenes (loaded
while running: `demo_load`, a JSPI export, the physics rebuilt on the new
surface), restart, pause, the mesh, the camera back. The keys as before.
Checked: a picture of the whole page (tools/page-shot.mjs).

## Live — mobius.gerhard.page (2026-11-29)

On the VPS as its other sites are: the site built by Nix (packages.site:
make in the sandbox, Mobius from the flake's input; packages.serve: the
static server with the two headers), `scripts/server/redeploy.sh` (pull,
build, restart, health check), `mobiusDemo.service` (127.0.0.1:4323,
hardened); in the `server` repo a Caddy block, the autodeploy line and the
sudo rules.

## Phones: iPhone (2026-11-30)

The page did not start on an iPhone (Firefox there, WebKit as every iOS
browser): the build needs JSPI, WebKit has none, and Emscripten aborts
before main. Reproduced in Chromium with WebAssembly.Suspending removed
(`page-shot.mjs --no-jspi`).

- A second link of the same objects without JSPI (`demo-nojspi.js`),
  loaded by ui.js where there is no JSPI (`?nojspi=1` anywhere): it never
  waits, so the CPU's physics and WebGL2 (main.cpp skips WebGPU without
  JSPI). Its memory capped at 1 GB (iOS's shared memory).
- Mobius's ThreadPool runs on the caller alone where the browser cannot
  start threads (found in WebKitGTK: no SharedArrayBuffer; it aborted).
- Linked at -O2 (it was not: assertions on, no wasm-opt): demo.js 348 → 176
  kB, demo.wasm 1.49 → 1.14 MB. The objects now rebuilt when Mobius's
  headers change.
- Checked: WebKitGTK 2.54 (MiniBrowser on Xvfb, a temporary `nix shell`, not
  a dependency): break and wormhole run, 60 fps, step 5–9 ms on one thread;
  Chromium with and without JSPI as before. Not yet checked on the phone
  itself (it is live after the push).
- Benchmarks now have the eGPU (RTX 2080): break on the GPU 0.6 ms of CPU a
  step, on the CPU 4.5–5.5 ms; all scenes are vsync-bound at 60 fps, so a
  bigger scene is needed to compare.

## Flicker, loading, the physics chosen (2026-12-04)

- Firefox (158, Linux) flashed the canvas black for a frame or a few, 1–2.5%
  of frames. Reproduced headless: sway (headless backend, drawn on the
  Intel GPU), Firefox driven by sway's pointer, recorded by wf-recorder,
  each frame's brightness measured (ffmpeg signalstats). Firefox's own
  bug: it hands WebGPU's frames to its compositor as dma-bufs, now and then
  shown before they are drawn. `dom.webgpu.allow-present-without-readback`
  false: 0 of 1422; a 20-line WebGPU page with a translucent box over it
  flashes too; Chromium on the same screen, same page: 0 of 1733. (Xvfb
  will not do: software compositing refuses the dma-buf, always black.)
  So Firefox on Linux is given WebGL2 and the CPU (`?webgpu=1`: WebGPU
  anyway), the status bar saying why.
- A loading bar over the canvas: the data's download as it comes (6.3 MB:
  Emscripten's setStatus), then what main does (finding the GPU, the
  shaders, loading the scene, its physics, placing the bodies), a scene
  picked in the window likewise. While the page is blocked (laying out
  wormhole's shapes) nothing moves.
- The physics where it is faster: the GPU first; after two seconds a
  second measured, and if short of the display's rate (measured while the
  page loads) the CPU tried as long, the faster by a tenth kept; per
  scene; off once switched by hand or `?physics=`; the status bar says
  what it chose and the numbers.
- Found: the submodule and the Nix build have no laid-shape cache
  (`.cache/wormhole.json.laid`, ignored in Mobius), so wormhole lays its
  shapes in the browser: 10.5 s here, the page frozen.

## The demo's own scenes; the ruins (2026-12-04)

- Mobius is an engine with no content now (its plan, 7): the scenes, the
  surface (hump.obj) and the drawings are the demo's (`assets/`), and
  their objects laid out once, natively (`make cache`: Mobius's
  mobius-check runs each scene), kept in `cache/` and packed in, so the
  browser reads them (wormhole: 10.5 s of laying gone). The page's data
  4.1 MB (was 6.3: only the surface the scenes use).
- `ruins`: 25 ruins over flat ground, the hump and the throat, to look for
  the warping seen in Saddle. Measured (each pair of an object's corners,
  3D against drawn): flat ground under 0.05%, over the hump and round the
  throat 1–3% (a flat drawing cannot lie on a curve unstretched), cut
  where one runs off the sheet's edge. The corners are true; the view did
  not draw laid objects at all until now.
- The laid objects drawn (they were not): Saddle's two passes (which
  piece covers each sample; then fill or outline, lit) on WebGPU (WGSL,
  the pieces in storage buffers) and WebGL2 (GLSL ES, a data texture).
  Beside Saddle's --view-save of wormhole: the same look. WebGPU against
  WebGL2: 51 of 1.26 M pixels differ (ruins), 32 (wormhole).
- Found with it, in Mobius: `fillRegion` filled some outlines wrongly on
  flat ground (a ruin's wall drawn as a spike; in wormhole slivers 25
  units past a wall). Fixed there (its plan, 7); the cache laid anew.

## B2b. Grabbing and selecting bodies, mouse and touch — done (2026-12-05)

Saddle's editor, for the pointer (ui.js: pointer events, so mouse, touch
and pen alike; the emscripten mouse callbacks gone): a drag from a body
grabs it after a few pixels (shift: the whole body, not turning), a
click selects (shift adds; on nothing clears), a drag from nothing turns
the camera, shift + drag from nothing draws a box selecting the bodies
with a particle in it, right drag and the wheel move and zoom; Delete or
Backspace deletes (nothing selected: the body under the cursor), Esc
clears. Touch: one finger as the left button, a tap selects, two fingers
pinch and pan, a long press (0.5 s) on nothing then a drag draws the box;
the Scene window's delete button (shown while something is selected).
The selection drawn as Saddle draws it (Look's white outline and filled
triangles: on WebGPU and WebGL2), the grab's pull as a line to a dot.

- Mobius gained what it lacked (its plan, 8): Saddle's Grab as an engine
  class, `Surface::pick`, and ways to change velocities and masses on the
  GPU without fetching its world (a grab let go, a body stepped alone
  while paused); and the step before's copy, which the demo now reads
  (`lateReads`) for the body under the pointer and the grab's strain,
  read in the browser without waiting (it waited, and was never back).
  Found there: emdawnwebgpu's unmapping of a pending map broke the
  buffer's mapping for good (WebGPU errors every frame).
- Nothing in a frame waits: the pointer's exports read the copy and
  patch; deleting fetches the GPU's world (`removeBody`), so `demo_delete`
  is a JSPI export, as `demo_load` and `demo_physics`.
- Bodies removed while paused drew nothing on the GPU's path (its world
  not current until the next step): drawn from the CPU's then.
- Checked (`tools/input-check.mjs`, headless Chromium; pictures and
  numbers): on the GPU's physics, the CPU's, the WebGL2 fallback, and
  without JSPI, with the mouse and with touch: a paused grab dragged a
  crate 227 units to the point aimed at, the others still (0.000); a
  running grab (whole body) likewise, the physics switched while held;
  click and tap select (the delete button shows), shift adds, Esc and a
  click on nothing clear; a box (shift + drag, long press + drag) selects
  what is in it; Delete and the button remove them (bodies 7 → 4, 291 →
  152 particles); a pinch zooms; a scene loaded forgets the selection,
  and grabbing works on it. No page errors, no WebGPU errors.

## Bodies drawn solid from far (2026-12-05)

Mobius's plan, 9a and 9b. A body whose particles lie nearer than
`SOLID_PIXELS` (6) on the window is drawn as its skin (its drawing, or a
lattice's own outline, moved where its particles are: `Skin`), one shape:
`BodyDrawer` writes its triangles as shape samples (its number after the
laid shapes', its light), drawn with the surface, so the resolve pass fills
and outlines it as the ruins are (`FILL_SHADE`, `OUTLINE_SHADE`), the
bodies' colours after the laid shapes' in the palette; its halos, joins and
cores are not drawn. Closer, the network as before. Where it breaks, the
skin tears (a skin triangle bound to a cracked or parted one is not drawn).
`?solid=1` / `0` (and `SOLID=` for `tools/shot.sh`) force it. Broken
bodies (redone the same day): the skin and a disc at each particle by a
crack or loose, one shape with the body (its node colour carries the
shape's number to its pieces), so nothing vanishes as a body goes solid.

Checked: break.json from far on WebGPU (GPU and CPU physics) and WebGL2:
under 20 pixels apart of 960 × 600; forced solid up close, the crates and
the plank as drawn, a lattice its zigzag sides; zoomed in, the network as
before; tools/input-check (touch, forced solid, WebGL2): grab, select, box,
delete, no errors. Not moved into Mobius yet: the resolve pass (the fill
and outline from the shape samples) is still the demo's.

## Jointed bodies: the creature and starfish (2026-12-05)

Mobius's plan, 9e. The `creatures` scene: Displaced's creature
(`player.svg` as it is, three times its size) and two starfish
(`tools/gen_starfish.py`: a rigid middle, five soft arms), Mobius's
`JointedBody` each. Far, each one shape, its limbs on their curves (the
skin's chain corners, on the GPU too); near, the network. A click selects
the whole of one (its rigid part and its limbs: `wholeOf`), deletes it
whole, and a grab moves it whole while paused (Grab's `together`). Their
limbs sway (`sway`: Mobius's `bendLimb` each frame, a slow wave; nothing
fetched from the GPU: `setAngles`). Checked: far, solid on WebGPU, the CPU
and WebGL2 the same to 9 pixels; tools/input-check on it (GPU, CPU,
touch): grab, select, box, delete, no errors. Then: a skin in pieces,
coloured per element of the drawing (`TEXTURE_COLOURS` in look.hpp for
the textures the creature names: Displaced's skin and eye base colours),
one shape per colour (green, black eyes), in debug (G) one per piece so
every outline of a drawing shows. tools/input-check: what a grab moves
with the held body (`demo_together`) is not counted as moved by others,
and the positions before are read once they agree (on the GPU what is
read is a few frames old: what moved before the pause read as moved).

## Next

- Phones: the status bar at narrow widths (touch is done: B2b); WebGPU on iOS (Safari 26 has it) needs the
  waits gone: Mobius's setup and readbacks made asynchronous (callbacks)
  rather than waiting through JSPI, then one build for all.

- B2c: a Shapes window: drop shapes (picker, material, size); copy and paste
  (selecting and deleting are done: B2b).
- Mobius: choose the CPU or GPU by the world's size; the physics in a worker (the main thread waits on the thread pool now).
