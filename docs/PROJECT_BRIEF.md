# JetSim - project brief

What the project is, what is wanted, what has been decided and what each step delivered.
`README.md` stays for building and using the game; this file is the memory of the project.
Update it with every patch.

## Goal
A bare-bones Tornado-style flight simulator: the Fiat G.91Y over a desert map.
Mission (later): destroy a supply depot and a convoy. Opponents (later): F-86 Sabre, M42 AA gun.
Aircraft, vehicles and buildings must be easy to add as data files (OBJ + MTL).

## Hard constraints
- Strict ANSI C (C89), SDL2, OpenGL 2.1 fixed function, no other dependencies.
- Code::Blocks 25 on Ubuntu 24; must later port to native AROS 64-bit (software rendering is
  fill-rate bound, so keep triangle and pixel counts low). `plat.*` is the only platform layer.
- Low poly. Aircraft airframe + gear together at most 2000 triangles (now 1648 + 324 = 1972).
- No RATO rockets.
- Models follow the reference FBX (`fiat-g-91y.fbx`); shapes are taken from it.
- Camouflage: desert only, sand + brown (no green), grey only on the underside.
- Conventions: +Y up, nose -Z, metres.

## Steps
| Step | Content | Status |
|------|---------|--------|
| 1-2  | Window, input, flight model, sky, HUD, runway | done |
| 3a   | OBJ loader, detailed G.91Y model, afterburner, air model | done (patches 12-24) |
| 3c   | Flight-model rework | partly done, later |
| 4    | Terrain and its optimisations | **done** (patches 26-32) |
| 5    | **Scope to be confirmed with the user** (see below) | next |
| 6+   | Remaining items of the list below, each in its own steps | later |

Items still to do, in no fixed order (the user said they are "to be done in a number of steps"): buildings
(supply depot) and vehicles (convoy) as data files; M42 AA gun; F-86 Sabre AI; weapons/stores (Mk 82, Mk 83, LAU-3,
LAU-10, DEFA cannon firing); mission logic (destroy depot and convoy); collisions (aircraft vs buildings/vehicles/
terrain, `world_point_solid()` is the hook); projected shadows; flight-model rework (3c).

## Step 5 - to be defined
Proposal (not yet agreed): place buildings and vehicles on the terrain from data (OBJ + a simple placement list
in `data/`), draw them with the existing mesh code, and make `world_point_solid()` / ground height aware of them,
so that the depot and a convoy exist and can be flown over and crashed into. Weapons, enemies and mission logic follow.

## Step 4 - terrain and optimisation (done)
Requirements from the user: map generated from a seed (never changes between launches), functions to load and
save it (simple binary) and to save it as a bitmap; max altitude 2500 m, flat land and hills predominant, fewer
mountains; 4096 x 4096 samples (AROS 64-bit wants >= 1 GB, a few hundred MB is fine); map size first 25 m spacing,
then 50 m, finally 100 m = 409.6 km square with the same data size; terrain triangles on screen limited, with soft
targets 2000/3000/4000/5000 for the 4 detail levels (LOW, MED, HIGH, MAX) tied to the dynamic LOD, never more than
10000; 4 view distances (16/32/64/128 km) tied to the fog, now fixed at 128 km (the key was removed on request,
functions kept).
What exists (`src/terrain.*`): seeded generator, JSMP binary files (`--save-map`/`--map`), 8-bit BMP export
(`--save-bmp`), `--seed`, `--map-only`; quadtree of 4x4-cell blocks with frustum/range culling, error-driven splitting
with hysteresis, a slow controller steering the triangle count to the target, vertex snapping (no cracks, no skirts);
colours from the ground, independent of the LOD; `terrain_height()` reads the full-resolution map for physics. F7 = detail.
Lessons: a tight triangle budget makes blocks near the cut-off flip every frame (blinking) - never let a hard cap
decide the LOD; keep the split memory out of budget-bound decisions (it oscillated even when paused); the noise must
be valid for every map coordinate (negative values made 2500 m cliffs); AROS cannot be tested here, only the headless
test (`tools/terrain_test.c`) and rendering checks; the sandbox has no SDL, so `main.c` is only syntax-checked.
Not done / ideas: geomorphing against popping, terrain colour areas (rock/sand sets), wadis/roads, airfield flattening
as map data (now hard-coded in the generator around the runway), 16-bit depth precision at 128 km on AROS, BMP import,
making the range work again (cap sharpness or scale the target with the range), lower-detail option for AROS speed.

## Decisions log
- Map: 4096 x 4096, 100 m, 0..2500 m, seed 1 by default, airfield (runway along Z) in the middle on flat ground at height 0.
- Terrain LOD: soft triangle targets 2000/3000/4000/5000, emergency limit 10000, range fixed at 128 km.
- Patch files are named `jetsim-stepN-patchNN.patch`, numbered continuously, each applies on top of the previous one.
- Gear, pylons and nose/canopy come from the reference FBX (decimated), not hand-made shapes.
- Canopy frame is body coloured (sand); glass is an opaque flat colour.
- Brown camouflage patches under the canopy are designed, not random (`PATCH_L/R` in the generator).
- Camouflage on wings and rear fuselage is still the older blocky field (could be redone, costs triangles).

## Patch log (model work)
- 12-21: OBJ models, gear, hardpoints, nose, canopy, camouflage iterations.
- 22: first attempt at camo/canopy/hardpoints (not enough).
- 23: clean nose-to-fuselage join (shared 18-point seam), designed camo patches, hull meets canopy glass, closed pylons.
- 24: canopy: thin bow frame, glass edges on the hull, rear gap closed. Airframe 1648 triangles.
- 25: this brief.
- 26: step 4 terrain: seeded 4096x4096 heightmap, save/load/BMP, quadtree LOD (cap 5000 tris), F7/F8.
- 27: map 204.8 km at 50 m spacing (old 25 m map files are rejected), ranges 16/32/64/128 km, defaults MAX/VERY FAR, LOD colour independent of the LOD level. Patch files are now named jetsim-step4-patchNN.
- 28: LOD flicker fix: removed the split hysteresis of patch 27 (it made 6 blocks swap every frame, even when paused) and the budget skip-ahead; flip-flops in flight dropped by 85%.
- 29: LOD is threshold driven with hysteresis (split above a pixel limit, merge below 70% of it) instead of a tight budget; hard limit 10000 terrain triangles (3000/5000/7600/10000 per detail level). Flip-flops in the flight test: 0.
- 30: map 409.6 km at 100 m spacing; the triangle cap no longer decides the LOD (it caused blinking when hit): a slow controller scales the pixel threshold to reach soft targets 2000/3000/4000/5000, 10000 stays as an emergency limit. Without any cap the test views reach 6k..58k triangles (mean ~20k at MAX).
- 31: bug fixes. (1) Cut-off mountains with dark walls: the generator's noise was only valid for coordinates > -70 km, so the larger maps had 2500 m cliffs (noise now uses a proper floor; max neighbour step 438 m). Map files saved before this patch contain those cliffs: regenerate and save again. (2) Switching detail level overshot and hit the limit: the pixel limit is now carried over to the new level and the controller moves it gradually.
- 32: view range fixed at 128 km (F8 key removed; `terrain_set_range()` and the 4 ranges stay in terrain.c for later). Note: the LOD aims at a triangle target whatever the range, so a shorter range gives finer terrain, not a faster frame; if ranges come back, cap the pixel threshold from below or scale the target with the range.
- 33: brief and README updated for the end of step 4 (step 4 done, step 5 to be defined).

## Tools
`python3 tools/gen_g91y.py` regenerates the G.91Y OBJ files from `tools/g91y_fbx_parts.json`
(overwrites hand edits to those files).
`tools/terrain_test.c` checks the terrain headless (triangle cap per detail/range, cracks, file round trip).
