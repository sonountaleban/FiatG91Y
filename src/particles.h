/* particles.h - the particle system: dust, smoke and fire sprites, and projectiles.
 *
 * Two kinds of particle live in one growable array:
 *  - sprites (dust, smoke, fire): semi-transparent camera-facing discs that grow, fade out and
 *    die after a limited life. Hot gases (smoke, fire) cool towards the air temperature and are
 *    buoyant while they are warmer than the air, dust and everything solid falls.
 *  - projectiles (cannon round, rocket): opaque 3D lines. They live until they hit the terrain or
 *    a solid object (or leave the map), and then make an impact effect and damage. A rocket burns
 *    its motor for a while and leaves a short fire trail.
 * Every particle obeys the game's physics: gravity, drag from the air density at its altitude,
 * wind, and the speed of whoever fired it. Updating runs in the fixed 60 Hz simulation step, so
 * pausing stops the particles too. */
#ifndef PARTICLES_H
#define PARTICLES_H

#include "vmath.h"
#include "darray.h"
#include "terrain.h"

struct ObjectList;

typedef enum ParticleKind {
    PK_DUST,
    PK_SMOKE,
    PK_FIRE,
    PK_CANNON,
    PK_ROCKET,
    PK_KINDS
} ParticleKind;

#define PARTICLE_MAX_DEFAULT 4000

typedef struct Particle {
    Vec3  pos, vel;
    float age;                  /* seconds since it was made */
    float life;                 /* seconds, < 0 = until it hits something */
    float size0, size1;         /* sprite radius at birth and at the end of its life, m */
    float temp;                 /* gas temperature, K; 0 = solid */
    float burn;                 /* rocket motor burn time left, s */
    float emit;                 /* trail emission accumulator */
    int   kind;
    int   owner;                /* object id that fired it (never hit by it), -1 = none */
} Particle;

typedef struct ParticleSystem {
    DArray a;                   /* of Particle */
    struct ObjectList *objects; /* damaged by impacts; may be NULL */
    unsigned long rng;
    int   refused;              /* spawns refused because the array was full (statistics) */
    int   impacts;              /* projectile impacts so far (statistics) */
} ParticleSystem;

/* max = most particles alive at once (0 = PARTICLE_MAX_DEFAULT). The array grows as needed up to that. */
void  particles_init(ParticleSystem *ps, int max, struct ObjectList *objects);
void  particles_free(ParticleSystem *ps);
void  particles_clear(ParticleSystem *ps);
int   particles_count(const ParticleSystem *ps);
int   particles_count_kind(const ParticleSystem *ps, int kind);

/* A sprite particle of the given kind; scale multiplies its size. Returns 1 if it was made. */
int   particles_spawn(ParticleSystem *ps, int kind, Vec3 pos, Vec3 vel, float scale);
/* Dust kicked up at pos (n puffs), moving with vel plus a random spread. */
void  particles_dust(ParticleSystem *ps, Vec3 pos, Vec3 vel, float scale, int n);
/* Fire ball, smoke and dust. power 1 is about a rocket warhead. */
void  particles_explosion(ParticleSystem *ps, Vec3 pos, float power);
/* Projectiles. vel is the world velocity at launch (muzzle velocity + the shooter's velocity).
 * Projectiles are always made, even when the array is full (they replace the oldest sprite). */
int   particles_fire_cannon(ParticleSystem *ps, Vec3 pos, Vec3 vel, int owner);
int   particles_fire_rocket(ParticleSystem *ps, Vec3 pos, Vec3 vel, int owner);

/* One fixed step. */
void  particles_update(ParticleSystem *ps, float dt);

/* OpenGL: draw after the opaque scene, with the camera's view matrix loaded. max_dist = view distance. */
void  particles_draw(const ParticleSystem *ps, const TerrainView *v, float max_dist);

#endif
