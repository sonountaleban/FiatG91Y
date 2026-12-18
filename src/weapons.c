/* weapons.c - turns the pilot's trigger into particles.
 *
 * The aircraft's guns and rocket stations are data (positions in AircraftDef); this file reads
 * them and launches projectiles into the particle system, which does the rest (flight, hits,
 * damage). Keeping it separate from flight.c means the flight model knows nothing about weapons
 * except the round count (which changes the mass). */
#include "weapons.h"
#include "world.h"

#define MUZZLE_SPEED  810.0f          /* DEFA 552 30 mm: about 810 m/s */
#define GUN_RATE      21.7f           /* rounds per second and gun (1300 rpm) */
#define SPREAD        0.0025f         /* gun dispersion, radians (1 sigma-ish) */
#define ROCKET_EJECT  25.0f           /* m/s added along the nose at launch */
#define ROCKET_GAP    0.25f           /* s between two rockets */

void weapons_init(Weapons *w)
{
    w->gun_acc = 0.0f;
    w->gun_side = 0;
    w->rocket_timer = 0.0f;
    w->rocket_side = 0;
    w->rounds_fired = 0;
    w->rockets_fired = 0;
}

/* Cheap deterministic noise in -1..1 (an integer hash of the round number) for the gun
 * dispersion: no state, no rand(), and the same sequence every run. */
static float jitter(int n)                   /* cheap deterministic noise in -1..1 for the dispersion */
{
    unsigned long h = (unsigned long)n * 2654435761UL;
    h ^= h >> 15;
    h = (h * 2246822519UL) & 0xFFFFFFFFUL;
    return (float)((h >> 8) & 0xFFFFUL) * (2.0f / 65535.0f) - 1.0f;
}

/* One fixed step of the weapons.
 *
 * GUNS: the rate is rounds/second, but a step lasts only 1/60 s, so less than one round is "owed"
 * per step (43 rounds/s / 60 = 0.72). gun_acc collects the fractions; every time it reaches 1 a
 * round leaves, so the long-term rate is exact at any frame rate. The two guns fire alternately.
 *   The velocity of a round = the aircraft's velocity + muzzle speed along the (slightly scattered)
 *   gun direction. Adding the aircraft velocity is what makes rounds fired while diving or
 *   turning behave correctly.
 *   Sub-step timing: several rounds may leave inside one step. 'frac' is the moment (0..1) within
 *   the step at which this round leaves, and the round is advanced for the rest of the step, so
 *   a burst is evenly spaced along the line of fire and not bunched at the muzzle.
 *   Each round takes one of the aircraft's real rounds (a->rounds), which flight.c counts in the
 *   aircraft's mass: firing makes it lighter. When the rounds are gone, the guns go silent.
 * ROCKETS: one every ROCKET_GAP seconds while the key is held, alternating between the two wing
 *   stations; unlimited for now (they come from the stores system later). A rocket leaves with the
 *   aircraft's velocity plus a small push forward (ROCKET_EJECT); its own motor does the rest. */
void weapons_update(Weapons *w, Aircraft *a, int owner, ParticleSystem *ps, int fire_gun, int fire_rocket, float dt)
{
    const AircraftDef *d = a->def;
    Vec3 muzzle, dir, vel;
    int guns = d->ngun > 2 ? 2 : d->ngun;

    if (a->crashed) {                        /* a wreck does not shoot */
        w->gun_acc = 0.0f;
        return;
    }
    if (fire_gun && guns > 0 && a->rounds > 0) {
        w->gun_acc += (float)guns * GUN_RATE * dt;
        while (w->gun_acc >= 1.0f && a->rounds > 0) {
            float frac = 1.0f - (w->gun_acc - 1.0f) / ((float)guns * GUN_RATE * dt);   /* where in this step the round left */
            w->gun_acc -= 1.0f;
            muzzle = aircraft_point(a, d->gun[w->gun_side % guns]);
            dir = v3_norm(v3_add(a->fwd, v3_add(v3_scale(a->right, SPREAD * jitter(w->rounds_fired * 2 + 1)),
                                                 v3_scale(a->up, SPREAD * jitter(w->rounds_fired * 2 + 2)))));
            vel = v3_add(a->vel, v3_scale(dir, MUZZLE_SPEED));
            /* the shooter keeps moving while the round leaves: place it where it would be by now */
            muzzle = v3_add(muzzle, v3_scale(vel, dt * (1.0f - frac)));
            particles_fire_cannon(ps, muzzle, vel, owner);
            a->rounds--;
            w->rounds_fired++;
            w->gun_side++;
        }
    } else {
        w->gun_acc = 0.0f;
    }

    if (w->rocket_timer > 0.0f)
        w->rocket_timer -= dt;
    if (fire_rocket && w->rocket_timer <= 0.0f) {
        muzzle = aircraft_point(a, d->rocket[w->rocket_side & 1]);
        vel = v3_add(a->vel, v3_scale(a->fwd, ROCKET_EJECT));
        particles_fire_rocket(ps, muzzle, vel, owner);
        w->rocket_side++;
        w->rocket_timer = ROCKET_GAP;
        w->rockets_fired++;
    }
}
