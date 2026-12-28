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

(Moved to the lab on 2026-12-28, see "Deploying" in the README. What follows is how it was on the VPS.)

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
one shape per colour (green, black eyes). tools/input-check: what a grab moves
with the held body (`demo_together`) is not counted as moved by others,
and the positions before are read once they agree (on the GPU what is
read is a few frames old: what moved before the pause read as moved).

## No sway; a loading bar between scenes; the status bar on phones (2026-12-05)

- No sway: the demo shows Mobius simulating, not a game moving bodies
  (Displaced moves its creature), so `sway()` is gone: the creatures'
  limbs are left to the physics, held to their drawn shape by their
  joints' springs (`bendLimb` stays Mobius's). Checked on the CPU's
  physics (each body's middle every 2 s, `demo_where`): what moves falls
  by half each 2 s, 1.44 → 0.06 units mean over 10 s (with sway 2.37 →
  0.40); a picture at 6 s on WebGL2 (the limbs at rest, as drawn).
- A loading bar when switching scenes, as at the start: `loading()` now
  lets the browser paint before going on (`nextPaint`: a frame's
  callbacks and a task after them, a tenth of a second at most), so the
  bar shows each stage (loading the scene: its file, surface and laid
  objects; starting the physics; placing the bodies) though reading and
  laying block the page. Only from main and JSPI exports (`demo_load`);
  the build without JSPI paints none (it cannot wait), as before.
  Measured (the bar's text as it changed, headless Chromium, break →
  wormhole): before, nothing until 1.1 s, after the scene was read; now
  "loading wormhole" from 12 ms, "starting the physics" at 0.87 s,
  "placing the bodies", hidden at 0.97 s; on WebGL2 likewise (before:
  never shown). Found with it: the demo asked the browser whether it has
  JSPI, not whether it is the build with JSPI, so `?nojspi=1` in Chromium
  tried WebGPU it could not wait for (no WebGL2 after); the page now says
  which build it loaded (`window.mobiusJspi`).
- The status bar at a phone's width (768 px and under), as mandel.page
  does it: the status short (the scene, its fps, paused, what was said;
  it was hidden), Built by Gerhard dropped, the toggles the bar's height
  and padded for a finger (54 × 25 and 90 × 25 px; were 34 × 15 and 70 ×
  15). Checked at 390 × 844, 360 × 740 and 320 × 640 (pictures,
  positions): no horizontal scroll, the status cut with an ellipsis
  before the toggles, each toggle the element at its middle, the Scene
  window inside the width; tools/input-check with touch at 390 × 844 and
  scene switches (GPU and CPU physics): grab, select, box, delete, no
  errors.
- Found: headless Chromium drew no WebGPU canvas (black, its reads never
  back) because its WebGPU took the NVIDIA eGPU while its compositor
  stayed on the Intel. The tools now put the whole GPU process on one
  card: `GPU=intel` (the default: Vulkan's Intel ICD, if there) or
  `GPU=nvidia` (PRIME offload) for tools/shot.sh, page-shot.mjs and
  input-check.mjs. On the Intel, WebGPU: the creatures at 6 s drawn; the
  switch's stages ("loading wormhole" from 16 ms, "starting the
  physics" at 3.6 s, hidden at 3.9 s); tools/input-check grabs move
  (52 and 248 units), select, box, delete, a scene loaded, no errors;
  the phone widths as on WebGL2. `GPU=nvidia` here gives no WebGPU
  adapter ("Failed to initialize vulkan surface"; WebGL2 on the NVIDIA
  instead): open.
- `GPU=nvidia` fixed: under PRIME offload a page's first requestAdapter
  returns null (the GPU process not ready yet; a second ask gets the
  RTX 2080), so the tools first ask for an adapter on the page's origin
  (/version.txt, through DevTools; shot.sh too, by a small node script)
  until one comes, then open the page. The page as composed still lacks
  the WebGPU canvas there (drawn, not composited), so page-shot and
  input-check lay the canvas's own picture (toDataURL) over it for each
  capture. Checked: shot.sh and page-shot on the creatures, "WebGPU on
  nvidia turing", drawn; input-check on both cards, no errors (on the
  NVIDIA at 15 fps, the card shared with a stray Chromium: the paused
  grab moved nothing there); `GPU=intel` as before.

## The CPU or the GPU, chosen by the world's size (2026-12-06)

- Each scene's physics placed by Mobius's `PhysicsChoice` (count, then
  measure): the bodies placed on the CPU, then given to the GPU if the
  count says so (nothing waits); under 500 particles the CPU first, kept
  if its step is under 10 ms and it holds the display's rate; over 2,000
  the GPU; between, or short of the rate, both measured a second each
  and the faster by a tenth kept; a CPU step over 10 ms goes to the GPU.
  main.cpp feeds it the once-a-second numbers (fps, the CPU's ms a step);
  a switch it wants goes through the page (`mobiusSwitch`, then the JSPI
  export `demo_physics`: frames never wait); `mobiusChosen` says what and
  why on the status bar. `demo_load` and main take where (-1 chosen, 0
  the CPU, 1 the GPU: `?physics=`); a switch by hand ends choosing.
- The display's rate taken from the gaps between frames while the demo
  downloads (their shorter fifth): counted over a second it read 30 for a
  60 Hz display (frames missed while the page starts).
- Checked, headless Chromium, both cards (the machine busy, load 9–13:
  the CPU's steps 2–5 times the quiet table's): every scene chosen 2.0–2.1
  s after it loaded; ruins the CPU on both (2.4 ms a step, 60 fps), the
  others the GPU (the CPU's step 11–91 ms under that load); no errors.
  The rule run on the quiet measurements (Mobius's plan, 11): on the
  Intel the CPU for ruins, hump, break, wormhole and creatures (by 44 fps
  to 41), the GPU for drift; on the NVIDIA at 60 Hz the CPU for the four
  that hold 60 fps on it, the GPU for creatures and drift; at 144 Hz the
  GPU for break and wormhole too. `?physics=cpu`, `gpu` force it (no
  choosing); the bodies placed then given to the GPU draw the same
  pictures as before (shot.sh, break on the GPU and wormhole on the CPU:
  0 pixels differ); input-check (--flip) and the fallbacks (no WebGPU, no
  JSPI) as before.

## The shapes scene (2026-12-06)

`shapes` (assets/scenes/shapes.json, its walls laid into cache/): Mobius's
shape bodies (its plan, 10b) — a triangle over the hump, a pusher and three
squares against a frozen block, a square and a circle at a lattice, a
plank at a frozen pillar, a crate struck by a lattice, and on the flat
ground a triangle into a pile of five squares against a frozen wall, a
circle glancing off. Seen with the user: the shapes jiggle, and cut
through the hump (drawn as flat chords and triangles); so Mobius's plan,
12: a shape a rigid body, a pose with its drawing walked from it, drawn
on the surface. The scene stays, to show 12 as it lands.

## The CPU only: Mobius without its GPU (2026-12-08)

Mobius took its GPU physics out (WebGPU and GL devices, GpuPhysics,
PhysicsChoice, the WebGPU body drawer) and gained shapes as rigid
poses. The demo follows it:

- One renderer, WebGL2 (view_gl.cpp), drawing `meshBodies`'s triangles
  (Mobius's `BodyLook`, was `BodyDrawer::Look`); view.cpp's WebGPU passes
  are gone (~1,100 lines). The bodies drawn solid are the mesh's last
  triangles (shape samples, alpha 128), now found by their alpha, since
  Mobius no longer counts them.
- One build, without JSPI: nothing waits now. A scene loads over three
  frames (the bar saying "loading NAME", then "placing the bodies"), painted
  between them, so the bar shows each stage as before and now in every
  browser (the build without JSPI used to paint none). demo-nojspi.*, the
  physics button, P, `?physics=`, `?webgpu=`, `?nojspi=`, `?flip=`, the
  Firefox flicker rule and the display's rate are gone. The memory cap of
  1 GB (iOS) is now on the one build.
- Shapes grabbed anywhere on them (Mobius's `shapeAt`,
  `Grab::startOnShape`), selected by a click or a box (their middle), and
  deleted; counted among the bodies (the status bar said 4 bodies for
  shapes, now 18).
- The tools: no WebGPU adapter warm-up and no canvas overlay on the
  NVIDIA, no `--no-webgpu`, `--no-jspi`, `--flip`, `PHYSICS=` or `NOWEBGPU=`
  (`SOFTWARE=1`: SwiftShader). Chromium for the checks now comes from the
  demo's flake (Mobius's shell no longer has it). Mobius's repository is
  private now: `nix flake update mobius` needs a GitHub token
  (`--option access-tokens github.com=$(gh auth token)`), and so will the
  VPS's build.
- Checked: demo.js 170 → 111 kB, demo.wasm 1.31 → 1.13 MB; `nix build
  .#site` builds; pictures of break (from the front at 2 s, close in debug),
  creatures and shapes drawn as before (solid zoomed out, the network close,
  the creature's colours, the shapes as poses); tools/input-check with
  the mouse (break) and touch at 390 × 844 (creatures): grabs move bodies
  (255 and 140 units; 66 and 33), the others still while paused, select,
  box, delete, Backspace, a scene loaded, no errors; a shape in `shapes`
  grabbed while paused and dragged 150 px (it went to 314,361 for 312,362),
  selected (its outline white), deleted (18 → 17 bodies).

## No skins: the creature one shape, the particles in debug (2026-12-08)

Asked by the user: the creature as Displaced has it (its head and two eyes
one rigid shape, only its limbs soft), the bodies drawn simply (no skins),
shapes and circles drawn as filled shapes, the particles only in debug.

- **Mobius** (its docs/DESIGN.md, "Jointed bodies", "Shapes", "Drawing the
  bodies"): joints between a particle and a point of a shape
  (`addShapeJoint`, `addShapeAngle`); overlapping loops as one outline
  (`unionLoops`); a shape keeps its drawing in pieces (`Shape::drawing`, by
  element); `JointedBody`'s rigid part one shape, the limbs held to it;
  `Skin` taken out; `meshBodies` draws solid bodies plainly (particles as
  discs and bands of their size, shapes as their drawings, a piece a shape
  number: `BodyLook::pieceShapes`); `Grab::startOnShape` takes what moves
  with it while paused. Checked: `tools/compare.sh`: every scene the same
  but creature.json and creature-edge.json (which use the creature);
  creature.json slides to rest as before (its middle 0.6 units from the
  old run's after 8 s), 84 particles for 122, 1.70 ms a frame for 2.36;
  creature-edge.json (laid half past the open edge) flies apart as it did
  before (strain in the millions of per cent in both).
- **The demo:** solid always, the networks in debug (the zoom's switch and
  `?solid=` gone); each colour of a body a shape number of its own, the
  palette two rows (fill, outline: white when selected), a texture's
  colour "quiet" (look.hpp: Displaced's eyes) never outlined and not
  outlining what it meets; the limbs in their part's colour, the head's
  skin the same number (no line between them). A whole grab (shift) of a
  jointed body by a limb holds its shape, steady, at the point grabbed.
  The scenes' rigid drawings that never break are shapes now
  (`"structure": "shape"`: the crates in creatures, wormhole and ruins, the
  plank in wormhole); the brittle ones in break stay particles (they
  break), drawn as their particles: their sides a little wavy.
- Checked: pictures of creatures (close, solid and debug; wide), shapes
  (the triangle as drawn, the circle a disc, the pile), the crate as a
  shape, break and wormhole wide; tools/input-check: creatures with the
  mouse (a limb grabbed paused moves the whole creature 203 units, the
  others still; select, box, delete, Backspace, a scene loaded), break with
  touch at 390 × 844, no errors; a limb grabbed whole (shift) dragged 150
  px: the creature 181 units (210 without shift).

## Nitpicks: limbs, debug, shading, the ruins (2026-12-08)

- **The limbs grow out of the head:** each limb's base (its drawn outline
  in front of its spine's root, along the head) is part of the head
  shape's drawing, in the limb's colour (Mobius's `JointedBody`), and the
  limbs are drawn as wide as their drawing (`BodyLook::solidScale`: 1 /
  `LIMB_THICKNESS`; they collide at 0.75 of it). Small nicks are left at
  two roots, where a base's cut meets a band.
- **Debug** shows the drawing see-through (each piece filled at 45% and
  outlined in its colour: the head under its eyes) with the particles and
  joins; the shapes' old collision look is gone.
- **Shading:** a solid body's every corner is lit by the surface's smooth
  normal at its own point (was the flat triangle's under each particle:
  patchy over a curve, jumping as particles crossed triangles); a lattice
  over the hump now shades as the surface does.
- **The ruins were slow:** the laid cache is keyed on the scene's text, and
  making the crates shapes changed ruins.json and wormhole.json, so the
  browser laid all 27 ruin objects itself (~2.4 s each). Mobius now keys
  it on the text of what is laid only (bodies can change), from the text
  and not the worked-out points (the web's maths rounds those otherwise);
  `make cache` re-laid both. Checked: ruins read the cache, 60 fps, 0.24
  ms a step; wormhole 60 fps.
- Found, not new: the shapes scene steps in 15 ms in the browser (5.8
  natively), as before today: the shapes are tested against every
  particle and shape (Mobius's plan, Speed).

## A coarser throat (2026-12-08)

hump.obj (Saddle's generator) put the same 180 points round every ring,
so at the throat's waist (radius 30) a side was a unit long, and the
rings stood 1–2 units apart: 31,000 of its 50,400 triangles within 60
units of the throat. `tools/gen_hump.py` makes the same surface with a
ring's count halved towards the throat while its sides stay under 4
units (180, 90, 45; a strip of triangles joins a ring to one twice its
count) and the rings near the throat 4 units apart along the flare
(Saddle's spacing beyond): 33,672 triangles, the throat (|y| < 30) 2,444
for 12,000, its sides 4.8 units; the flare and the sheets (the hump) as
they were. The view and the physics light and place by smooth normals,
so it stays smooth. Checked: the objects lay as before (fills within 2%
of drawn), the demo's scenes' worst strains as on the old mesh (wormhole
2.0% for 1.7%, break 2.7% for 3.0%, drift 4.0% for 4.1%, hump 2.1%,
shapes and creatures the same); pictures of wormhole, the shapes' throat
in debug and a lattice going in. `make cache` laid anew.

## Smaller creatures, a soft starfish (2026-12-08)

The creatures were too big for the throat (the creature 132 units long,
the throat 60 across) and ugly. Now a fifth the size (the creature 26
long: scale 0.6, spacing 1.2, its head's radius 0.42, its particles' mass
0.04 so the head and limbs weigh as before against each other); its skin
a brighter green (Displaced's base colour at FILL_SHADE was all but
black); the starfish one outline (tools/gen_starfish.py, no parts) filled
as a soft, unbreakable body ("irregular": the triangular lattice
stair-stepped its arms). Found: Mobius's "fitted" structure on the
starfish gains speed at rest (2 to 24 units/s in 6 s; "triangle" and
"irregular" stay still): its plan.

## UI: levels, new maps, the toolbox (2026-12-08)

Asked by the user: a proper level selector, a toolbox as Saddle's, more
topologies; the Scene window dropped (too sparse); all of it on a phone.

- **Surfaces** (`tools/gen_surfaces.py`): a plane, a sphere (an icosphere
  cut five times), a torus and a double torus (a slab with two holes,
  Catmull–Clark smoothed four times), about 1 across, Mobius scaling a
  new map to 800 (sides 8–24 units; the double torus's corners down to
  2). Each checked: every edge in two triangles, wound alike, Euler 1, 2,
  0, −2; a lattice and a square sent across each natively (no breaks of
  their own, the double torus 2.15 ms a frame). No Möbius strip: Mobius's
  mesh (geometry-central's ManifoldSurfaceMesh) takes only two-sided
  surfaces. A round surface framed from further (ORBIT_ROOM_ROUND).
- **New maps**: `new:SURFACE` (Mobius's `Scene::loadNew`), the camera
  framed afresh on another surface. Found: on a mesh without UVs Mobius's
  `Surface::direction` read past its arrays and every body was laid out
  along a zero frame (a lattice at one point, a shape not at all); its
  `frame` now lays the world's +x onto the triangle there.
- **Levels** (status bar, L): cards (a picture, the name, a line) for the
  scenes and for a new map on each surface; open at first unless the
  address names a scene. Pictures by `tools/previews.sh` (`make previews`,
  640 × 400, committed).
- **Toolbox** (status bar, T): shapes (square, circle, triangle: rigid, a
  shape body; dynamic, a lattice of the stiffness and strength chosen;
  static, walls) and models (the drawings, each made as set: crate, plank,
  blob, ball, starfish, creature; a ruin and a shrine static). A tile
  dragged onto the surface puts one there; one picked follows the pointer
  (its outline), a tap puts one there, a press and drag from its middle
  sizes and turns it (`demo_stretch`: twice the drag across, turned as the
  drag lies in the surface's frame). Static ones are frozen into walls
  (Mobius's `Scene::freeze`) and drawn as the laid objects are.
- **The Scene window gone**: R restarts, Space pauses, G the mesh, Delete
  (and the status bar's Delete, shown while something is selected: a
  phone's way) deletes.
- **Phones**: the toolbox a sheet along the bottom (tiles six across, the
  choices spaced for a finger), the levels' cards two across.
- Checked (headless Chromium, mouse at 1280 × 800 and touch at 390 ×
  844): a tile dragged on, a circle stretched to 102 (touch: 104) units, a
  dynamic triangle tapped on (29 particles), a starfish dragged on (109),
  a body selected and deleted by the status bar's Delete; every model and
  static ruin put on a plane (pictures, debug); tools/input-check on break
  (mouse) and creatures (touch), no errors.

## Three levels on three surfaces; the shrine at its size (2026-12-08)

- **Levels:** drift (the wormhole, the default; now with still triangles
  and blocks round the sheets' paths, frozen shapes laid as objects, and
  the creature drifting into the throat), globe (a sphere: three soft
  lattices and three rigid shapes set off side by side at 30° north at 40
  units/s, meeting at the pole at ~10 s; the creature crossing; three
  still shapes in the south) and ring (a torus: a soft and a brittle
  lattice round its outer equator into each other, a brittle crate and a
  square round the tube through the hole, the creature over the top,
  still triangles on top). The other wormhole scenes (break, hump,
  wormhole, ruins, shapes, creatures) taken out; the surface is
  wormhole.obj (tools/gen_wormhole.py); no double torus. Checked natively
  (globe: worst strain 4%, 8 joins broken where they meet; ring: the
  brittle lattice shattering, 153 joins) and in pictures; tools/input-check
  on drift, no errors.
- **The shrine too small:** a static model was frozen from its shape
  body's collision outline (set in by its radius; loops inside others
  left out), so the shrine's parts came out shrunk or missing. Mobius's
  `Scene::freeze` now freezes a shape by its drawing's pieces (as drawn,
  its walls along each piece), each triangle with its element
  (`Frozen::elements`), so the demo colours each part as drawn.
- **Möbius strip:** not yet; see the plan's next steps.

## A Möbius strip (2026-12-08)

Asked by the user, with geometry-central taken out of Mobius (its own
surface code: reading, walking, laying by unfolding; a mirror across a
side where windings disagree, a hand on particles and shapes: Mobius's
DESIGN.md, "One-sided surfaces"). Here: `mobius.obj` (tools/gen_surfaces.py:
a band round a circle turned a half turn, 5,120 triangles, the seam's 16
edges run the same way by both their triangles), a new map on it, and the
**strip** level (two lattices, a square, a triangle, a circle and the
creature going round it; the brittle lattice shattering on the others).
demo.wasm 1.15 MB to 0.58 MB without geometry-central; laying in the
browser fast (the wormhole scene's objects 16 ms natively, for ~23 s), the
caches laid anew (LAYING_VERSION 3). Checked: pictures (the strip's one
edge, its colours changing sides at the seam; the creature and a lattice
crossing the seam whole, strain 0.01%), tools/input-check on strip, no
errors.

## A diamond through a plane (2026-12-09)

Asked by the user: a test diamond slowly bobbing through a plane. Mobius
gained solids (3D things moving through the surface, the bodies meeting
their cut: its docs/DESIGN.md, "Solids"); the level `diamond`
(assets/scenes/diamond.json): a diamond 160 × 240 × 160 bobbing 100 up
and down every 12 s and turning at 0.25 rad/s, two lattices, a brittle
one and three shapes round it. Drawn (`View::solidTriangles`) as its
faces lit by how squarely they face the eye, a little see-through,
depth-tested against the surface (what lies under it hidden) with the
faces away from the eye culled. Checked natively (its timeline: the
bodies shoved out at ~39 units/s, the cut edge's speed; the brittle
lattice in pieces) and in headless Chromium (pictures at 1, 3, 4.5 and
7 s, and the level's preview at 2 s: tools/previews.sh). Built against
../mobius until the submodule takes the Mobius commit.

## Opaque solids, their slices; real time; a pass fewer (2026-12-09)

Asked by the user: the diamond pushed "soft"; a large window lagged.

- **Measured, not soft:** over 30 s of `diamond` no particle or shape
  corner ended a frame inside the cut. What looked soft was the drawing:
  see-through, and above the plane the diamond is wider than its cut, so
  its faces hang over what the cut pushed aside. Now opaque; in debug
  each solid's slice (where it cuts the surface: what the bodies meet)
  is drawn in SLICE_COLOUR, seen through it (`View::sliceTriangles`).
- **The lag:** a step a frame, so a frame slower than 1/60 s ran the
  world slow (and a 120 Hz screen twice as fast). Now the steps real
  time asks for, at most half the frame's time and 6 a frame, the rest
  let go; the status bar says the world's speed when under 95%. Picture
  runs (`?shot=`) still a step a frame.
- **The drawing, 2560 × 1440 at 2 × 2 (14.7 million samples; the Intel
  UHD 620, headless):** 21 fps; without the resolve pass 29; without it
  and the surface 44: each pass over every sample ~11–13 ms (memory, not
  shading: the plane has no laid objects). The picture's clear before
  the resolve was a pass of its own; the resolve now writes the
  background: 27–30 fps, the diamond level at full speed. Supersampling
  kept (the user's).
- **Drift is the physics':** its step 35 ms (native: 35 ms a frame), so
  it runs at ~35% speed in a small window, ~23% in a large one (the GPU
  busy, the CPU it shares its power with slower: 59 ms). Mobius's
  (its docs/PLAN.md, Speed).

## B3. On phones and laptops — planned

The demo is to run on a laptop and on a phone. Checked so far: headless
Chromium (the GPU through ANGLE's Vulkan, and SwiftShader), 390 × 844 for
the layout; before this change also WebKitGTK. Never on a real phone. With
the physics on the CPU and WebGL2 only, every current browser should run
it (Chromium, Firefox, Safari, Android's Chrome, every iOS browser).

- **B3a. A self-check in the page** (`?selfcheck=1`): what it found (WebGL2's
  renderer, threads or one), then a few seconds of one scene (the frames a
  second, the step's time, errors), shown in a window to read off a phone
  (and copied to the clipboard).
- **B3b. Run on the real devices**, the user's: the laptop's browsers and
  a phone (Android and an iPhone if there is one), live or on the dev
  server over the network (cross-origin isolated: served by
  tools/serve.mjs). What fails, fixed here or in Mobius.

## Next

The demo's own work; Mobius's is in its docs/PLAN.md.

- **A body dragged across the throat from far is pulled into it:** the
  grab's target is laid through a far chart; aim it along the surface.
- **A grab's pull past the surface's open edge:** near the edge the target
  stops there (the pointer's ray misses the surface). Meet the ray in the
  plane of the edge's triangle instead, a point of its chart beyond the
  edge, the spring pulling towards it; the body still stopped at the
  edge, the pull's line drawn to where the pointer is. (The grab is
  Mobius's; what it needs from it, asked there.)
- **A pass fewer still:** the resolve (each sample's fill or outline)
  folded into the present (which reads every sample anyway), so the
  supersampled picture is neither written nor read again (~10 ms at
  1440p on the UHD 620); the debug lines and solids, drawn over the
  resolved picture now, would need another way in.
- **B3** above.
- Outside the repo: the Firefox setting in ~/GNOMS (home.nix) is not
  committed.

## The slice's corners whole (2026-12-25)

Asked by the user: in debug the diamond's slice had its corners cut off.
The drawing's, not Mobius's (its distance to a diamond is exact at the
surface): `View::sliceTriangles` joined the points where the distance was 0
along each triangle's sides, so a corner inside a triangle was cut straight
across. Now a solid with flat faces has each face's line drawn as far as
the other faces let it. Pictures at 2 and 11 s, before and after.
