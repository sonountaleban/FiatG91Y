/* aircraft_defs.c - aircraft types as data. Engine thrust figures are the published
 * J85-GE-13A ones (12.12 kN dry, 18.15 kN with afterburner, per engine); the rest is
 * approximate and tuned for feel. To add an aircraft: export its OBJ under data/ and
 * add a def here. Body axes: x right, y up, z back. */
#include "flight.h"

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
    2,
    {   {-0.26f, 0.05f, 6.17f },       /* left nozzle exit */
        { 0.26f, 0.05f, 6.17f } },     /* right nozzle exit */
    0.23f,          /* nozzle radius */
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
    3,
    {   { 0.00f, -1.55f, -3.40f },     /* nose wheel */
        {-1.35f, -1.55f,  0.70f },     /* left main */
        { 1.35f, -1.55f,  0.70f } },   /* right main */
    9,
    {   { 0.00f, -0.10f, -5.40f },     /* nose tip */
        {-4.50f, -0.20f,  2.60f },     /* left wing tip */
        { 4.50f, -0.20f,  2.60f },     /* right wing tip */
        { 0.00f,  0.40f,  6.20f },     /* tail end */
        { 0.00f, -0.45f,  5.20f },     /* aft belly (tail strike) */
        { 0.00f, -0.70f, -2.50f },     /* forward belly */
        { 0.00f, -0.65f,  1.50f },     /* mid belly */
        { 0.00f,  3.00f,  6.10f },     /* fin top */
        { 0.00f,  0.40f,  0.00f } }    /* canopy area (unused slot padding) */
};
