# Mobius demo

**Live: [mobius.gerhard.page](https://mobius.gerhard.page)**

Particle physics on curved surfaces, in the browser: [Mobius](https://github.com/GerhardMe/mobius)
built for the web, its bodies sliding over humps and through wormhole throats,
drawn as [Saddle](https://github.com/GerhardMe/saddle) drew them.

- **WebGPU** where the browser has it: the physics steps on the GPU and the
  bodies are drawn straight from its buffers (nothing read back). A button
  (or P) switches the physics to the CPU and back while it runs; until
  then the page picks the faster for each scene (Mobius's `PhysicsChoice`):
  by its particles first (the CPU under 500, the GPU over 2,000), the CPU
  kept while its step costs under 10 ms and it holds the display's rate,
  else the two measured and the faster kept.
- **WebGL2** where it does not (Firefox and Chromium on Linux, for now;
  Firefox on Linux even with WebGPU on, as its WebGPU canvas flickers:
  `?webgpu=1` tries it),
  or where the browser cannot wait for the GPU (no JSPI: Safari, so every
  browser on iOS; ui.js then loads `demo-nojspi.js`, the same objects
  linked without JSPI): the physics on the CPU (threaded WebAssembly, or
  one thread where the page cannot start threads), the same look.

## Run it locally

```bash
git clone --recursive https://github.com/GerhardMe/mobius-demo
cd mobius-demo
nix develop
make serve          # http://localhost:8000/ (reloads itself on each build)
```

The Scene window (the status bar's Scene) picks a scene, restarts, pauses,
deletes what is selected; the status bar switches the physics. As in Saddle:

| | mouse | touch |
| --- | --- | --- |
| grab a body (drag it along the surface) | drag from it (shift: the whole body, not turning) | one finger from it |
| select a body | click it (shift adds; on nothing: none) | tap it (on nothing: none) |
| select by a box | shift + drag from nothing | long press on nothing, then drag |
| delete | Delete or Backspace (nothing selected: the body under the cursor) | the Scene window's delete |
| turn the camera | drag from nothing (or middle drag) | one finger from nothing |
| move it, zoom | right drag, the wheel | two fingers: together, pinch |

At a phone's width the status bar says only the scene and its speed, its
toggles sized for a finger.

Esc clears the selection, G the mesh, Space pause, P GPU
or CPU. A body is grabbed while paused too (it alone moves). `?scene=NAME`
and `?physics=cpu` (or `gpu`) start there.

Zoomed out, where a body's particles would lie under 6 pixels apart, it is
drawn solid: its outline filled and outlined as the laid objects are, no
nodes, no joins (its skin: Mobius's `Skin`), what broke off it as round
chunks and dots; closer, its network. The pieces of a body switch with it.
The `creatures` scene has jointed bodies (a rigid part and soft limbs from
one drawing: Displaced's creature, starfish), selected, grabbed and deleted
whole, their limbs left to the physics (held to their drawn shape by
their joints' springs).
`?solid=1` draws them solid always, `?solid=0` never.

To try WebGPU on Linux: `chromium --enable-unsafe-webgpu --enable-features=Vulkan --use-angle=vulkan`.

The page must be served cross-origin isolated (the threads share memory):
`tools/serve.mjs` sends the two headers.

## Deploying

The live site is on the VPS that runs gerhard.page (its `server` repo:
Caddy in front, autodeploy every 10 minutes): `scripts/server/redeploy.sh`
pulls, builds with Nix (`nix build .#serve`: the site and its server, no
dev tools) and restarts `mobiusDemo.service` (127.0.0.1:4323). A push to
master is live within ten minutes. Keep `flake.lock`'s Mobius at the
submodule's commit (`git -C mobius pull origin master && nix flake update mobius`).

## Checks

`tools/shot.sh OUT.png [scene] [seconds] [turn] [tilt] [debug] [WxH] [close]`
takes a picture in headless Chromium on the real GPU (`NOWEBGPU=1`: the
WebGL2 fallback, `PHYSICS=cpu`: the CPU's physics; `GPU=intel`, the default,
or `nvidia`: the card for Chromium's whole GPU process, here and in the two
below), to set beside Saddle's
`--view-save`. `node tools/page-shot.mjs URL OUT.png [SECONDS] [WxH]` takes
the whole page (UI and canvas) through DevTools, printing its console
(`--no-jspi`: as a browser without JSPI). `node tools/input-check.mjs
URL OUTDIR [--touch] [--no-webgpu] [--flip]` drives the pointer (DevTools'
mouse and touch events): grabs, selects, deletes, turns the camera,
printing where bodies went and pictures of each step. `?nojspi=1` loads the build
without JSPI anywhere. `?flip=SECONDS` switches
the physics there and back.

## Layout

| | |
| --- | --- |
| `mobius/` | the library (a submodule) |
| `src/main.cpp` | the program: WebGPU or WebGL2, the scene, the frame loop, what the pointer does (grab, select, delete) |
| `src/view.cpp`, `src/view_gl.cpp` | the map drawn as Saddle draws it, on WebGPU and WebGL2 |
| `src/look.hpp` | Saddle's numbers for the look |
| `web/` | the page (`index.html`, `style.css`, `ui.js`) and its icons |
| `assets/` | the scenes, their surface and drawings (Mobius ships none) |
| `cache/` | the scenes' objects laid out (`make cache` after changing a scene: natively, by Mobius's mobius-check) |
| `scripts/server/` | the VPS's hook and unit |
| `tools/` | the server, the picture scripts, the pointer's check |

MIT (`LICENSE`).
