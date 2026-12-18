/* aircraft_defs.c - aircraft types as data. Engine thrust figures are the published
 * J85-GE-13A ones (12.12 kN dry, 18.15 kN with afterburner, per engine); the rest is
 * approximate and tuned for feel. To add an aircraft: export its OBJ under data/ and
 * add a def here. Body axes: x right, y up, z back. */
#include "flight.h"

/* The initialiser is positional: the values follow the field order of AircraftDef in flight.h (names
 * first, then mass and aerodynamics, handling, geometry, and last the gun and rocket positions), so
 * keep that order when adding a def. Positions are in body axes, metres, origin at the centre of
 * gravity, +x right, +y up, +z BACK (the nose is at negative z). */
const AircraftDef DEF_G91Y = {
    "FIAT G.91Y",
    "aircraft/g91y.obj",
    "aircraft/g91y_gear.obj",
    "aircraft/g91y_chute.obj",
    6.0f,           /* drag chute Cd x A m^2 (about 0.3 g at 250 km/h) */
    110.0f,         /* chute deployment speed limit m/s (about 400 km/h) */
    4000.0f,        /* empty 3,900 kg + pilot and equipment */
    2500.0f,        /* usable internal fuel kg: 3,200 L x 0.78 kg/L (figure from the user, not verified against a manual) */
    8700.0f,        /* maximum takeoff weight kg (overload) */
    1814.0f,        /* maximum external payload kg */
    2, 125,         /* 2 x 30 mm DEFA cannons, 125 rounds each */
    0.43f,          /* kg per 30 mm round */
    3.51e-5f,       /* dry SFC: 1.24 lb/lbf/h (J85-21 class) in kg/N/s */
    6.03e-5f,       /* afterburner SFC: 2.13 lb/lbf/h */
    18.1f,          /* wing area m^2 */
    24240.0f,       /* dry thrust N: 2 x J85-GE-13A 12.12 kN */
    36300.0f,       /* afterburner thrust N: 2 x 18.15 kN */
    2,              /* number of nozzles (afterburner flames are drawn at each) */
    {   {-0.27f, -0.06f, 5.83f },       /* left nozzle exit */
        { 0.27f, -0.06f, 5.83f } },     /* right nozzle exit */
    0.24f,          /* nozzle radius */
    4.0f,           /* cl_alpha */
    0.26f,          /* alpha_stall (15 deg) */
    0.022f, 0.075f, /* cd0, induced drag factor */
    0.015f,         /* gear drag */
    0.60f,          /* flap CL (single 40 deg position) */
    0.030f,         /* flap drag at 40 deg */
    103.0f,         /* flap speed limit m/s (~370 km/h) */
    40.0f,          /* flap deflection, degrees */
    3.4f,           /* roll rate rad/s */
    1.0f,           /* max pitch rate rad/s */
    0.35f,          /* yaw rate rad/s */
    7.0f,           /* g limit */
    3,              /* wheels; the order matters: nose, left main, right main (flight.c relies on it) */
    {   { 0.00f, -1.55f, -2.72f },     /* nose wheel */
        {-1.38f, -1.55f,  0.72f },     /* left main */
        { 1.38f, -1.55f,  0.72f } },   /* right main */
    9,              /* crash points: touching the ground or a solid object with any of these is a crash */
    {   { 0.00f,  0.15f, -5.30f },     /* nose tip */
        {-4.50f, -0.43f,  2.80f },     /* left wing tip */
        { 4.50f, -0.43f,  2.80f },     /* right wing tip */
        { 0.00f,  0.35f,  6.00f },     /* tail end */
        { 0.00f, -0.35f,  5.20f },     /* aft belly (tail strike) */
        { 0.00f, -0.77f, -2.50f },     /* forward belly */
        { 0.00f, -0.79f,  1.50f },     /* mid belly */
        { 0.00f,  2.58f,  6.05f },     /* fin top */
        { 0.00f,  0.40f,  0.00f } },   /* canopy area (unused slot padding) */
    {   {-0.50f, -0.30f, -4.60f },     /* left cannon muzzle */
        { 0.50f, -0.30f, -4.60f } },   /* right cannon muzzle */
    {   {-2.03f, -0.74f, -0.30f },     /* left rocket station (under the inner pylon) */
        { 2.03f, -0.74f, -0.30f } }    /* right rocket station */
};
