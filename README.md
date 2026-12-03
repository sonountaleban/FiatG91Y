# JetSim - step 2: Fiat G.91Y flight over the desert

ANSI C (C89), SDL2 + OpenGL 2.1 fixed function, no other dependencies.

Build (Ubuntu 24): `sudo apt install build-essential libsdl2-dev libgl1-mesa-dev`, then `make && ./jetsim`
Code::Blocks: open `jetsim.cbp` (flags come from `sdl2-config`).
Debug build: `make DEBUG=1` (run `make clean` when switching) or the Code::Blocks "Debug" target
(defines _DEBUG: GL error checks, console FPS log).
If your SDL2 headers reject `-std=c89 -pedantic`, change it to `-std=gnu89` in the Makefile / project.
AROS: build the `Debug_AROS` / `Release_AROS` Code::Blocks targets (they define `__AROS__`, which selects the
`SDL2/` include paths in `glh.h`).

## Command line
```
jetsim [-r WxH | --width N --height N] [-f] [--fps N] [--novsync] [--help]
```
Default is a 640x480 window at a 60 fps cap. `--fullscreen` switches the video mode to the requested size (so a low
resolution really is rendered at that size, which matters with software rendering). `--fps 0` removes the frame cap.
The frame cap is independent of vsync because some drivers (AROS) ignore the vsync request.
Software rendering is fill-rate bound: use a smaller resolution first (e.g. `-r 320x240`).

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
| W / S | throttle up / down |
| B | wheel brakes (hold) |
| G | landing gear + flaps (retracts only above 4 m) |
| C | chase / cockpit camera |
| R | restart on the runway |
| Space | pause |
| F1 | GL capability report |
| F2 / F3 / F4 / F5 / F6 | wireframe / fog / lighting / vsync / auto time of day |
| [ and ] | change the hour |

Joystick (optional): axis 0 roll, axis 1 pitch; buttons 0 brake, 1 gear, 2 camera. Mapping constants are at the
top of the scene section in `main.c`.

## Flight model notes
The stick commands angle of attack (g-limited to 7 g, 1 g trimmed), so hands-off the aircraft holds its flight path.
Pulling harder than the stall angle at low speed stalls the wing: the nose drops until it flies again.
Flaps come with the gear. All numbers are in `src/aircraft_defs.c`.

## Layout
`plat.*` SDL window/input/time (the only file a port should need to touch), `glh.h` GL includes, `vmath.*` math,
`mesh.*` flat-shaded triangle meshes, `models.*` G.91Y, runway and chunked terrain, `world.*` what physics asks the
world (ground height, solid objects), `flight.*` flight model + ground handling + crash tests,
`aircraft_defs.c` aircraft data, `camera.*` chase/cockpit cameras, `font.*` bitmap text, `main.c` loop, sky, HUD.
Conventions: +Y up, nose points to -Z, metres, body axes x right / y up / z back.

## Adding an aircraft
Write `model_build_xxx()` in `models.c`, add an `AircraftDef` in `aircraft_defs.c` (mass, thrust, wing area, gear and
crash points), declare it in `flight.h`. Vehicles and buildings follow in step 3 via `world_point_solid()`.
