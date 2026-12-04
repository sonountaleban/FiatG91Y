/* aircraft_defs.c - aircraft types as data. Figures are approximate and tuned
 * for feel, not copied from a manual. To add an aircraft: write a def here and
 * a model_build_xxx() in models.c. Body axes: x right, y up, z back. */
#include "flight.h"
#include "models.h"

const AircraftDef DEF_G91Y = {
    "FIAT G.91Y",
    model_build_g91y,
    "aircraft/g91y.obj",
    "aircraft/g91y_gear.obj",
    6500.0f,        /* mass kg */
    18.1f,          /* wing area m^2 */
    24200.0f,       /* thrust N (2 x J85) */
    4.0f,           /* cl_alpha */
    0.26f,          /* alpha_stall (15 deg) */
    0.022f, 0.075f, /* cd0, induced drag factor */
    0.025f,         /* gear + flaps drag */
    0.60f,          /* flap CL */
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
        {-4.50f, -0.20f,  2.40f },     /* left wing tip */
        { 4.50f, -0.20f,  2.40f },     /* right wing tip */
        { 0.00f,  0.40f,  6.20f },     /* tail end */
        { 0.00f, -0.45f,  5.20f },     /* aft belly (tail strike) */
        { 0.00f, -0.70f, -2.50f },     /* forward belly */
        { 0.00f, -0.65f,  1.50f },     /* mid belly */
        { 0.00f,  2.90f,  5.80f },     /* fin top */
        { 0.00f,  0.40f,  0.00f } }    /* canopy area (unused slot padding) */
};
