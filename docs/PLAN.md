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

## Next

- B2: the UI (scenes to choose, drop shapes, grab, select, delete), designed fresh.
- The live site on the VPS (a subdomain's DNS record, Caddy with the two headers).
- Mobius: choose the CPU or GPU by the world's size; the physics in a worker (the main thread waits on the thread pool now).
