# The demo's scenes

The scenes the page offers (`scenes/`, Mobius's scene format: see
`mobius/src/mobius/scene/scene.hpp`), the surface they are on
(`surfaces/wormhole.obj`: two flat sheets 800 units square, 140 apart, joined by
a wormhole's throat, a hump on the top sheet; made by `../tools/gen_wormhole.py`,
Saddle's `tools/gen_surfaces.py` wormhole with a coarser throat; `make
cache` after making it again) and the new maps' surfaces (`plane.obj`, `sphere.obj`,
`torus.obj`, `mobius.obj` (one-sided), about 1 across, scaled to 800 by Mobius's
`Scene::fitScale`; made by `../tools/gen_surfaces.py`) and the drawings in them (`objects/`: SVG).

Mobius ships no content (its `tools/data/` is its checks' own); these began
as copies of those.

Laying a scene's objects on the surface (its ruins, shrines) takes seconds
natively and far longer in the browser, so it is done once and kept in
`../cache/` (packed in as `.cache/`): `make cache` after changing a scene or
a drawing (Mobius reads a file only where it was laid from the same
inputs, else lays anew).

`objects/creature.svg` is Displaced's creature (its `player.svg`) and
`objects/starfish.svg` a starfish (made by `tools/gen_starfish.py`): jointed
bodies (Mobius's `JointedBody`: parts, spines and `data-limb-*`), in the
`creatures` scene.
