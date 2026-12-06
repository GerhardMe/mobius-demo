# AGENTS.md

The Mobius demo: Mobius (`mobius/`, a submodule; developed in `~/workspaces/mobius`) in the browser, taking the place of Saddle (`~/workspaces/saddle`). Its job is also to find what Mobius lacks: fix that in Mobius, generally, not here. Read `README.md`, then `docs/PLAN.md`.

## Build, run, check

```bash
nix develop
make MOBIUS=../mobius      # against the Mobius checkout being worked on (default: the submodule)
make serve                 # http://localhost:8000/, reloading itself on each build
tools/shot.sh out.png break 2 0 0.6 0 960x600 12    # a picture, headless Chromium (NOWEBGPU=1: the fallback; GPU=intel|nvidia: the card, intel by default; also page-shot.mjs, input-check.mjs)
```

- The look is Saddle's: compare pictures with `saddle --view-save` (same angles), never its UI.
- Headless Chromium gets the real GPU only with `--enable-features=Vulkan --use-angle=vulkan` (else SwiftShader, or no adapter). No windows on the user's desktop.
- Nothing in a frame may wait (no WebGPU waits outside `main` and JSPI exports: `demo_physics`).

## Working with the user

As in Mobius's AGENTS.md: a step at a time, checked (pictures, numbers) and documented; commit and push only when asked; ask before a new dependency; plain, brief reports.
