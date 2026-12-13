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
| 3c   | Flight-model rework | partly done |
| 4    | **Terrain and its optimisations (only this, for now)** | next |
| 5+   | Buildings, vehicles, M42, F-86 AI, weapons/stores (Mk 82, Mk 83, LAU-3, LAU-10), DEFA firing, mission logic, collisions, projected shadows | later, in several steps |

## Step 4 - terrain and optimisation (current focus)
Starting point: `models.c` builds a procedural terrain (`terrain_height()`) as a fixed 8x8 grid of
chunks with distance/direction culling (`terrain_draw()`).
Wanted: a heightmap terrain of about 100 x 100 km with quadtree / level-of-detail rendering and the
optimisations needed to keep it fast, also with software rendering. Open points to settle with the
user before coding: heightmap source and format (file in `data/`, resolution, vertical scale), draw
distance and fog, how LOD cracks are handled, what `terrain_height()` must keep promising to
physics (`world.*`), and the target frame rate/resolution on AROS.
Out of scope for this step: buildings, vehicles, enemies, weapons.

## Decisions log
- Gear, pylons and nose/canopy come from the reference FBX (decimated), not hand-made shapes.
- Canopy frame is body coloured (sand); glass is an opaque flat colour.
- Brown camouflage patches under the canopy are designed, not random (`PATCH_L/R` in the generator).
- Camouflage on wings and rear fuselage is still the older blocky field (could be redone, costs triangles).

## Patch log (model work)
- 12-21: OBJ models, gear, hardpoints, nose, canopy, camouflage iterations.
- 22: first attempt at camo/canopy/hardpoints (not enough).
- 23: clean nose-to-fuselage join (shared 18-point seam), designed camo patches, hull meets canopy glass, closed pylons.
- 24: canopy: thin bow frame, glass edges on the hull, rear gap closed. Airframe 1648 triangles.

## Tools
`python3 tools/gen_g91y.py` regenerates the G.91Y OBJ files from `tools/g91y_fbx_parts.json`
(overwrites hand edits to those files).
