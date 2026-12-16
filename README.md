# JetSim - end of step 5: object list, particle system, cannon and rockets (on top of 4: terrain, 3a: OBJ models, air model)

ANSI C (C89), SDL2 + OpenGL 2.1 fixed function, no other dependencies.

Build (Ubuntu 24): `sudo apt install build-essential libsdl2-dev libgl1-mesa-dev`, then `make && ./jetsim`
Code::Blocks: open `jetsim.cbp` (flags come from `sdl2-config`).
Debug build: `make DEBUG=1` (run `make clean` when switching) or the Code::Blocks "Debug" target
(defines _DEBUG: GL error checks, console FPS log).
If your SDL2 headers reject `-std=c89 -pedantic`, change it to `-std=gnu89` in the Makefile / project.
AROS: build the `Debug_AROS` / `Release_AROS` Code::Blocks targets (they define `__AROS__`, which selects the
`SDL2/` include paths in `glh.h`).

See `docs/PROJECT_BRIEF.md` for the project goals, constraints, steps and decisions. Status: steps 1-5 done (flight model, G.91Y model, terrain, object list + particles + weapon effects); the next steps are enemies, stores and the mission.

## Command line
```
jetsim [-r WxH | --width N --height N] [-f] [--fps N] [--novsync] [--data DIR] [--seed N] [--map FILE] [--save-map FILE] [--save-bmp FILE] [--map-only] [--help]
```
Default is a 640x480 window at a 60 fps cap. `--fullscreen` switches the video mode to the requested size (so a low
resolution really is rendered at that size, which matters with software rendering). `--fps 0` removes the frame cap.
The frame cap is independent of vsync because some drivers (AROS) ignore the vsync request.
`--data DIR` points at the data folder (models; maps are separate files, see Terrain). By default it is looked up as `data/`, `../data/`,
`../../data/` (IDE working directories like bin/Debug) and next to the executable.
Software rendering is fill-rate bound: use a smaller resolution first (e.g. `-r 320x240`).

## Terrain (step 4)
The map is 4096 x 4096 samples, 100 m apart (409.6 km square), 16-bit heights 0..2500 m, the airfield in the middle.
Without `--map` it is generated from `--seed N` (default 1; same seed = same map; takes a few seconds on a PC, so
save it). `--save-map F` writes a 32 MB binary file (32-byte header "JSMP", then little-endian 16-bit rows, z
increasing), `--map F` loads it, `--save-bmp F` writes an 8-bit greyscale BMP (top = north). `--map-only` saves and exits
without opening a window. Roughly: flat desert and hills, a few mountain ranges.
Drawing is a quadtree of 4x4-cell blocks (32 triangles each) split every frame while their screen-space error is above a
pixel threshold (hysteresis: a block split last frame merges only below 70% of it). A slow controller scales that
threshold so the triangle count settles near the target of the detail level (it moves only outside a +-25% dead band, so a
steady view always gives the same blocks); an emergency limit (4000/6000/8000/10000) is normally not reached. Blocks outside
the view or past the view distance are skipped; neighbours differ by one level and edge vertices are snapped, so there are no
cracks. **F7** cycles detail LOW/MED/HIGH/MAX (soft targets 2000/3000/4000/5000 terrain triangles; steady-state worst case ~25% more) The view range is fixed at 128 km, which is also the fog end (fog starts at 12% of it); the range
functions (`terrain_set_range()`, 16/32/64/128 km) are kept in `terrain.c` for later. Default detail: MAX. Colours depend only on the ground (height, slope, smooth
noise), never on the LOD level. A paused or steady view always gives the same blocks. `world_ground_height()` reads the full-resolution map.
`tools/terrain_test.c` is a headless test (triangle targets and limits, cracks, flicker, files); build line is in its header.

## Objects, scenario and particles (step 5)
**Object list** (`objects.*`, `darray.*`): one growable array holds everything that stands, drives or flies: the player's aircraft,
vehicles, airstrips and buildings. Objects are addressed by id (stable), never by pointer, because the array moves when it grows.
Types are data: an `ObjectDef` table in `objects.c` names the model (an OBJ under `data/`, or a built-in builder), a collision
box, health, speed, draw distance and the size of its fire. Present defs: `g91y`, `runway`, `depot_shed`, `fuel_tank`, `truck`.
To add one: put `xxx.obj`/`.mtl` in `data/objects/` (nose / front = -Z, +Y up, metres, origin on the ground) and add a line to the table.
`python3 tools/gen_objects.py` regenerates the three starter models (truck 120, shed 44, fuel tank 46 triangles; overwrites edits).
**Scenario** (`data/scenario.txt`): one line per object, `object <def> <x> <z> <heading degrees> [speed m/s]`; x, z in metres from the
middle of the map (-z = north), heading 0 = north, 90 = east. If the file is missing only the runway is placed. The supplied one
has the airfield, a depot of 2 sheds and 3 fuel tanks 10 km north, 2 parked trucks and a convoy of 5 trucks driving east at 6 m/s
(vehicles follow the ground and stop where it is too steep or at the map edge).
**Particles** (`particles.*`): another growable array (4000 at most; a full array refuses new smoke and dust but a projectile always
gets in). Sprites (dust, smoke, fire) are semi-transparent soft discs that grow, fade in and out and die after a limited life.
Hot gases are buoyant while warmer than the air and cool towards it; dust falls. Projectiles are opaque 3D lines and live until
they hit the terrain or a solid object or leave the map (or pass 40 km up): a cannon round is a 3 m bright yellow line, a rocket a 9 m light
grey line with a short fire trail. Everything obeys the same physics, in the fixed 60 Hz step (so pause stops it): gravity 9.81,
drag from the air density at the particle's altitude (`world_air()`, table from `atmos.c`), wind (`world_wind()`, zero for now), and the
speed of the shooter added at launch. Hits are tested along the path of each step (terrain and the oriented collision boxes of the
objects), so fast rounds do not tunnel. A cannon hit does 25 damage; a rocket does 300 plus a 450 splash within 14 m and an explosion
with fire, smoke, dust and flying dirt. A destroyed object becomes a wreck: lower, still solid, smoking and burning for 30 s or more.
**Weapons** (`weapons.*`): 2 x 30 mm at 810 m/s and 21.7 rounds/s each, from the real round count (the aircraft gets lighter);
rockets are a test only (unlimited, one every 0.25 s, motor 1.1 s) until the stores step. **Effects** (`effects.*`): wheel dust on dirt,
jet-blast dust when low with power, a fireball and 40 s of smoke at a crash. Keys: **X** cannon (hold), **V** rocket (joystick buttons 4 and 5).
The HUD shows object and particle counts. `tools/step5_test.c` is the headless test (list, boxes, ballistics, hits, weapons; build line in its
header, stand-ins in `tools/headless/`).

## Flying
You start on the runway (heading north, 960 m from the middle, parked). Full throttle (W), rotate at ~270 km/h
(pull back: Down arrow), gear up (G) once airborne. To land: gear down (G), ~280 km/h on approach, touch down gently
(sink rate under ~5 m/s, wings level), then brake (B). Gear up on the ground, a hard landing, a wing/tail strike or
hitting terrain crashes the aircraft; R restarts.

| Key | Action |
|---|---|
| Up / Down | stick forward (nose down) / back (nose up) |
| Left / Right | roll |
| A / D | rudder (nosewheel steering on the ground) |
| W / S | throttle up / down. W stops at 100 %; release and press W again to go on into the afterburner range, held it keeps increasing, release to hold e.g. 110 %. The HUD shows thrust in % of max dry, up to ~150 % |
| B | wheel brakes (hold) |
| G | landing gear (retracts only above 4 m) |
| F | flaps: one position, 40 deg, takes ~4 s; cannot be lowered above ~370 km/h and is blown back in above ~415 km/h. They are out at the start (takeoff setting) |
| P | drag chute, one shot: only on the ground, while moving, below ~400 km/h (inflates in ~1.2 s). It cannot be removed; R restarts |
| C | chase / cockpit camera |
| Keypad 1-9 | camera around the aircraft: 8 front, 2 rear, 4 left, 6 right, 7/9 front corners, 1/3 rear corners; 5 = default chase |
| Keypad 0 / . | camera from above / from below |
| Keypad + / - | zoom the camera in / out (works while paused, to inspect the model) |
| R | restart on the runway |
| Space | pause |
| F1 | GL capability report |
| F2 / F3 / F4 / F5 / F6 | wireframe / fog / lighting / vsync / auto time of day |
| F7 | terrain detail |
| X / V | cannon (hold) / rocket (test, unlimited) |
| [ and ] | change the hour |

Joystick (optional): axis 0 roll, axis 1 pitch; buttons 0 brake, 1 gear, 2 camera, 3 afterburner (jumps between 100 % and full). Mapping constants are at the
top of the scene section in `main.c`.

## Flight model notes
The stick commands angle of attack (g-limited to 7 g, 1 g trimmed), so hands-off the aircraft holds its flight path.
The stick alone stops just short of the stall angle; the wing stalls when the speed is too low to hold the flight path
(angle of attack passes the stall angle). The nose then drops and stays down until you release the stick and the
angle of attack is back well below the stall, so it no longer flickers on and off.
The flaps are separate from the gear (key F): +0.6 lift coefficient and a lot of drag (0.030), the gear adds 0.015.

Engines: 2 x J85-GE-13A, 12.12 kN dry and 18.15 kN with afterburner each (`aircraft_defs.c`). The engines spool with
a lag (about 3 s idle to full); the afterburner range (throttle 100..150 %) lights in ~0.7 s and needs full power. Thrust follows air density
(`atmos.c`: lapse rate from the ground temperature of the day, hydrostatic pressure, moist-air density, speed of sound
for Mach and wave drag from Mach 0.8). The defaults are a dry desert day: 35 C, 10 % humidity, 1013 hPa (ISA+20 K),
so the aircraft is noticeably less powerful than on a standard day. Change it with `atmos_set()`. All numbers are in `src/aircraft_defs.c`.

## Layout
`plat.*` SDL window/input/time (the only file a port should need to touch), `glh.h` GL includes, `vmath.*` math,
`mesh.*` flat-shaded triangle meshes, `assets.*` data-file lookup, `objload.*` Wavefront OBJ/MTL loader, `models.*` runway builder, `terrain.*` heightmap, generator, file I/O and quadtree LOD drawing, `world.*` what physics asks the
world (ground, solid objects, air, map limits), `darray.*` growable array, `objects.*` object list and defs, `particles.*`, `weapons.*`, `effects.*`, `flight.*` flight model + ground handling + crash tests,
`aircraft_defs.c` aircraft data, `camera.*` chase/cockpit cameras, `font.*` bitmap text, `main.c` loop, sky, HUD.
Conventions: +Y up, nose points to -Z, metres, body axes x right / y up / z back.

## Takeoff and landing
Rotation: from about 215 km/h the elevator beats the weight on the nosewheel, so full back stick rotates the nose
(about 8 deg/s); rotating much earlier scrapes the tail. Lift-off is at about 230-245 km/h, which is what the wing
loading needs (6.6 t on 18.1 m2 with flaps): about 770-820 m with dry thrust on a hot day at full fuel, about 650 m at
120 % thrust and about 500 m in full afterburner (half fuel: shorter again). The drag chute shortens a landing roll
from 252 km/h from about 690 m (wheel brakes only) to about 480 m.

## Sky and time of day
The sun follows a Sahel site (13 N, declination +16, solar noon 12:15): sunrise about 06:00, sunset about 18:30,
a short tropical dusk (the sky still glows at 19:00, it is dark by about 19:30). The sun and moon discs are clipped
at the horizon; the moon turns yellow-orange when it is low. About 900 random stars (fixed pattern, a few bright ones, slightly
coloured) fade in from dusk, are dimmer near the horizon and turn with the hour about the celestial pole. The constants are at the top of `sky_update()` in `main.c`.

## Fuel
Weights (Wikipedia): empty 4,000 kg (3,900 + pilot and his systems), max payload 1,814 kg, max takeoff weight 8,700 kg;
the 2 x 30 mm DEFA cannons carry 125 rounds each (about 0.43 kg a round, counted in the mass; X fires them). Payload under the wings is 0 for now. Plus 2,500 kg of internal fuel (3,200 L at 0.78 kg/L; the capacity comes
from a secondary source, edit `fuel_cap` in `aircraft_defs.c` if you find a better one). Fuel flow follows thrust using J85-class specific consumption (1.24 lb/lbf/h dry,
2.13 with afterburner), with a higher idle flow, and falls with altitude along with the thrust. About 2,700 kg/h at
100 %, 7,900 kg/h in full afterburner. The aircraft gets lighter as fuel burns; at zero fuel both engines flame out.
The HUD shows fuel, flow and minutes left (amber under 25 %, red under 10 %). R refuels. The tanks have no
influence on the centre of gravity yet.

## Models (Wavefront OBJ, editable in Blender)
Everything except the terrain (generated or loaded from a map file) and the runway lives in `data/` as OBJ + MTL files: `data/aircraft/g91y.obj` (airframe, 1648 triangles),
`g91y_gear.obj` (324 triangles, drawn only with the gear down) and `g91y.mtl` (flat colours from `Kd`). The airframe (proportions taken from a detailed reference model: egg-shaped fuselage, 41 deg swept wing, high tailplane, raked fin) has the single round nose-chin air intake, twin nozzles and four underwing pylons; stores come later. Gear contact points: nose (0,-1.55,-2.72), mains (+-1.38,-1.55,0.72). The loader fan-triangulates
polygons, accepts `v`, `v/vt`, `v//vn`, `v/vt/vn` and negative indices, keeps UVs for later texturing and recomputes
face normals (flat shading), so faces must be counter-clockwise seen from outside.
Blender export: Forward = -Z, Up = Y (defaults), scale 1.0 (metres), Write Materials on. Origin = centre of gravity,
nose towards -Z. A missing required file is a fatal error: the game shows a message box listing the folders it searched and quits.
`python3 tools/gen_g91y.py` regenerates the G.91Y starting model (overwrites your edits to those files!).

## Adding an aircraft
Export `data/aircraft/xxx.obj` (+ gear OBJ), add an `AircraftDef` in `aircraft_defs.c` (file names, mass, thrust, wing
area, nozzles, gear and crash points), declare it in `flight.h`. Vehicles, buildings and airstrips are added in `objects.c` (see Objects above); `world_point_solid()` sees them.

## Planned: external stores (weapons step, later)
Four pylons (the model has them, empty), 1,814 kg total, 8,700 kg maximum takeoff weight. Intended store types,
all data-driven (name, OBJ, mass, drag area, count) so more can be added like aircraft: Mk 82 (500 lb) and
Mk 83 (1,000 lb) bombs, LAU-3 (2.75 in) and LAU-10 (5 in Zuni) rocket launchers, drop tanks. Each store adds its mass
(already counted through `Aircraft.payload`), pylon/store drag, a lower g limit when heavy, and leaves the aircraft
when released; the centre of gravity moves with the load then.
