/* flight.h - arcade-realistic flight model, ground handling and crash tests.
 * Body axes: x right, y up, z back (nose points to -z). World: +Y up.
 *
 * Aircraft types are pure data (AircraftDef). To add one, fill in a def in
 * aircraft_defs.c and write its model_build_xxx(); nothing else changes. */
#ifndef FLIGHT_H
#define FLIGHT_H

#include "vmath.h"
#include "mesh.h"

#define MAX_GEAR 3
#define MAX_HIT  10

typedef struct AircraftDef {
    const char *name;
    void (*build)(Mesh *m);        /* built-in fallback model, used if the OBJ is missing */
    const char *model_file;        /* OBJ under data/, e.g. "aircraft/g91y.obj" (nose -Z, +Y up, metres) */
    const char *gear_file;         /* OBJ drawn only while the gear is down, or NULL */
    /* mass / aerodynamics */
    float mass;                    /* kg, loaded */
    float wing_area;               /* m^2 */
    float thrust;                  /* N, all engines, static */
    float cl_alpha;                /* lift slope per radian */
    float alpha_stall;             /* radians */
    float cd0, k_induced;
    float gear_cd;                 /* extra drag, gear + flaps down */
    float flap_cl;                 /* extra CL with gear/flaps down */
    /* handling */
    float roll_rate;               /* rad/s at full stick */
    float pitch_rate;              /* rad/s max (low speed) */
    float yaw_rate;                /* rad/s at full rudder */
    float g_max;                   /* positive load factor limit for the stick */
    /* geometry (body axes) */
    int   ngear;                   /* gear[0] = nose, [1] = left main, [2] = right main */
    Vec3  gear[MAX_GEAR];          /* wheel contact points */
    int   nhit;
    Vec3  hit[MAX_HIT];            /* crash points: nose, wing tips, tail, belly... */
} AircraftDef;

typedef struct Controls {
    float pitch;                   /* +1 = nose up */
    float roll;                    /* +1 = roll right */
    float yaw;                     /* +1 = nose right */
    float throttle_rate;           /* change per second, -1..1 */
    float throttle_set;            /* absolute 0..1, or < 0 for "not used" */
    float brake;                   /* 0..1 */
    int   gear_toggle;             /* edge: 1 on the frame it was pressed */
} Controls;

typedef struct Aircraft {
    const AircraftDef *def;
    Vec3 pos, vel;
    Vec3 fwd, up, right;           /* orthonormal basis, fwd = up x right */
    float throttle;
    int   gear_down;
    int   on_ground;
    int   crashed;
    const char *crash_reason;
    /* read-only telemetry for the HUD */
    float speed, alpha, beta, g_load, agl, vsi;
    int   stalled;
    int   stall_lock;              /* wing stalled, stick ignored until it recovers */
} Aircraft;

void aircraft_init(Aircraft *a, const AircraftDef *def, Vec3 pos, float heading);
void aircraft_step(Aircraft *a, const Controls *c, float dt);
/* Column-major 4x4 model matrix (right, up, -fwd, pos) for glMultMatrixf. */
void aircraft_matrix(const Aircraft *a, float m[16]);
/* World position of a body-space point. */
Vec3 aircraft_point(const Aircraft *a, Vec3 body);

/* aircraft_defs.c */
extern const AircraftDef DEF_G91Y;

#endif
