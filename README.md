# Mobius demo

Particle physics on curved surfaces, in the browser: [Mobius](https://github.com/GerhardMe/mobius)
built for the web, its bodies sliding over humps and through wormhole throats,
drawn as [Saddle](https://github.com/GerhardMe/saddle) drew them.

- **WebGPU** where the browser has it: the physics steps on the GPU and the
  bodies are drawn straight from its buffers (nothing read back). A button
  (or P) switches the physics to the CPU and back while it runs.
- **WebGL2** where it does not (Firefox and Chromium on Linux, for now):
  the physics on the CPU (threaded WebAssembly), the same look.

## Run it locally

```bash
git clone --recursive https://github.com/GerhardMe/mobius-demo
cd mobius-demo
nix develop
make serve          # http://localhost:8000/ (reloads itself on each build)
```

`?scene=hump|break|drift|wormhole` picks a scene, `?physics=cpu` starts on
the CPU. Drag turns the camera, right drag moves it, the wheel zooms; G the
mesh, R the camera back, Space pause, P GPU or CPU.

To try WebGPU on Linux: `chromium --enable-unsafe-webgpu --enable-features=Vulkan --use-angle=vulkan`.

The page must be served cross-origin isolated (the threads share memory):
`tools/serve.mjs` sends the two headers.

## Checks

`tools/shot.sh OUT.png [scene] [seconds] [turn] [tilt] [debug] [WxH] [close]`
takes a picture in headless Chromium on the real GPU (`NOWEBGPU=1`: the
WebGL2 fallback, `PHYSICS=cpu`: the CPU's physics), to set beside Saddle's
`--view-save`. `?flip=SECONDS` switches the physics there and back.

## Layout

| | |
| --- | --- |
| `mobius/` | the library (a submodule) |
| `src/main.cpp` | the program: WebGPU or WebGL2, the scene, the frame loop, the mouse |
| `src/view.cpp`, `src/view_gl.cpp` | the map drawn as Saddle draws it, on WebGPU and WebGL2 |
| `src/look.hpp` | Saddle's numbers for the look |
| `web/` | the page and its icons |
| `tools/` | the server and the picture script |

MIT (`LICENSE`).
