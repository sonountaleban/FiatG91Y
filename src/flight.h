/* flight.h - arcade-realistic flight model, ground handling and crash tests.
 * Body axes: x right, y up, z back (nose points to -z). World: +Y up.
 *
 * Aircraft types are pure data (AircraftDef). To add one, fill in a def in
 * aircraft_defs.c; nothing else changes. */
#ifndef FLIGHT_H
#define FLIGHT_H

#include "vmath.h"
#include "mesh.h"

#define MAX_GEAR 3
#define MAX_HIT  10

typedef struct AircraftDef {
    const char *name;
    const char *model_file;        /* OBJ under data/ (required), e.g. "aircraft/g91y.obj" (nose -Z, +Y up, metres) */
    const char *gear_file;         /* OBJ drawn only while the gear is down, or NULL */
    const char *chute_file;        /* OBJ of the drag chute (origin at the attachment point), or NULL */
    float chute_cda;               /* drag area of the open chute, Cd x A in m^2 */
    float chute_max_speed;         /* m/s: faster than this the chute cannot be deployed */
    /* mass / aerodynamics */
    float mass;                    /* kg, empty weight incl. pilot (fuel is added on top) */
    float fuel_cap;                /* kg of usable internal fuel */
    float max_mass;                /* kg, maximum takeoff weight (overload) */
    float max_payload;             /* kg of external stores under the wings */
    int   ngun;                    /* fixed cannons */
    int   gun_rounds;              /* rounds per gun */
    float round_mass;              /* kg per round (cartridge + link) */
    float sfc_dry;                 /* fuel kg per N of thrust per second, dry */
    float sfc_ab;                  /* the same averaged over a full-afterburner thrust */
    float wing_area;               /* m^2 */
    float thrust;                  /* N, all engines, dry (max, no afterburner), static sea level ISA */
    float thrust_ab;               /* N, all engines with afterburner, 0 = no afterburner */
    int   nnozzle;                 /* exhaust nozzles (afterburner flames are drawn here) */
    Vec3  nozzle[2];               /* nozzle exit centres, body axes */
    float nozzle_r;                /* nozzle exit radius, m */
    float cl_alpha;                /* lift slope per radian */
    float alpha_stall;             /* radians */
    float cd0, k_induced;
    float gear_cd;                 /* extra drag with the gear down */
    float flap_cl;                 /* extra CL with the flaps fully out */
    float flap_cd;                 /* extra drag with the flaps fully out */
    float flap_max_speed;          /* m/s: flaps cannot be lowered faster than this (and are blown back above it) */
    float flap_deg;                /* deflection of the single flap position, degrees (HUD) */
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
    Vec3  gun[2];                  /* cannon muzzles, body axes (used when ngun > 0) */
    Vec3  rocket[2];               /* rocket stations under the wings (test firing until the stores step) */
} AircraftDef;

typedef struct Controls {
    float pitch;                   /* +1 = nose up */
    float roll;                    /* +1 = roll right */
    float yaw;                     /* +1 = nose right */
    float throttle_rate;           /* change per second, -1..1 */
    float throttle_set;            /* absolute 0..1, or < 0 for "not used" */
    int   ab_request;              /* edge: throttle key pressed again; past 100 % needs a fresh press */
    int   ab_toggle;               /* edge: jump between 100 % and full afterburner (joystick button) */
    int   chute_toggle;            /* edge: deploy / jettison the drag chute */
    float brake;                   /* 0..1 */
    int   gear_toggle;             /* edge: 1 on the frame it was pressed */
    int   flap_toggle;             /* edge: flaps out / in */
} Controls;

typedef struct Aircraft {
    const AircraftDef *def;
    Vec3 pos, vel;
    Vec3 fwd, up, right;           /* orthonormal basis, fwd = up x right */
    float throttle;                /* commanded thrust: 0..1 dry, 1..1.5 = afterburner range (1.1 = 110 %) */
    int   thr_gate;                /* 1 while the throttle may continue past 100 % */
    float fuel;                    /* kg left */
    float payload;                 /* kg of external stores carried (none until stores exist) */
    int   chute;                   /* drag chute deployed */
    float chute_open;              /* 0..1 inflation */
    int   chute_refused;           /* set for a moment when a deployment was refused (too fast) */
    int   rounds;                  /* cannon rounds left, all guns */
    float fuel_flow;               /* kg/s, both engines */
    int   flameout;                /* out of fuel: engines dead */
    float engine;                  /* spooled engine speed 0..1, follows throttle with a lag */
    int   afterburner;             /* afterburner commanded on */
    float ab_level;                /* 0..1 actual afterburner light-up, for thrust and flames */
    float mach, rho;               /* air data for the HUD */
    float thrust_pct;              /* actual thrust, % of max dry (about 150 with full afterburner) */
    int   gear_down;
    int   flap_down;               /* flaps selected out */
    float flap_pos;                /* 0..1 actual position (takes ~4 s) */
    int   flap_msg;                /* 1 = refused: too fast; 2 = blown back by over-speed (set for a moment) */
    int   on_ground;
    int   crashed;
    const char *crash_reason;
    /* read-only telemetry for the HUD */
    float speed, alpha, beta, g_load, agl, vsi;
    int   stalled;
    int   stall_lock;              /* wing stalled, stick ignored until it recovers */
} Aircraft;

float aircraft_mass(const Aircraft *a);        /* total mass: empty + fuel + external stores + cannon rounds */
void aircraft_init(Aircraft *a, const AircraftDef *def, Vec3 pos, float heading);
void aircraft_step(Aircraft *a, const Controls *c, float dt);
/* Column-major 4x4 model matrix (right, up, -fwd, pos) for glMultMatrixf. */
void aircraft_matrix(const Aircraft *a, float m[16]);
/* World position of a body-space point. */
Vec3 aircraft_point(const Aircraft *a, Vec3 body);

/* aircraft_defs.c */
extern const AircraftDef DEF_G91Y;

#endif
