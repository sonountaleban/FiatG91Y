/* particles.c - dust, smoke, fire and projectiles.
 *
 * Everything lives in one DArray of Particle, and each particle is one of five kinds:
 *   SPRITES (dust, smoke, fire): soft see-through discs with a limited life. They grow, fade in
 *     quickly and fade out slowly, and die when their life is over.
 *   PROJECTILES (cannon round, rocket): opaque 3D lines with NO life limit. They end only when they
 *     hit something, leave the map or go above 40 km.
 *
 * "Obeying the physics of the game" means the particles use the same ingredients as the aircraft:
 *   - gravity (WORLD_G),
 *   - drag from the air density at their altitude (world_air), applied against the wind,
 *   - hot gases are buoyant (Archimedes: lighter than the air around them while they are warmer),
 *   - the speed of whatever launched them is added at launch (a round fired at 200 m/s from an
 *     aircraft flying at 200 m/s starts at muzzle speed + 200 m/s),
 *   - collisions with the real terrain height and the real object boxes.
 * All of it runs in the fixed 60 Hz simulation step, so results do not depend on the frame rate
 * and pausing the game freezes the particles too. */
#include <string.h>
#include "particles.h"
#include "objects.h"
#include "world.h"

#ifndef TERRAIN_NO_GL
#include "glh.h"
#endif

/* ------------------------------------------------------------------ */
/* the kinds                                                           */

/* Every kind of particle is described by a row in the table below, so tuning or adding a kind is
 * a data change. Not every field means something for every kind (sprites ignore len, projectiles
 * ignore the sizes...); unused fields are 0. */
typedef struct KindDef {
    float life;                 /* seconds (sprites) */
    float size0, size1;         /* sprite radius at birth / at the end */
    float temp;                 /* initial gas temperature, K (0 = solid) */
    float cool;                 /* 1/s: how fast the gas approaches the air temperature */
    float dragk;                /* 0.5 * Cd * A / m, m^2/kg: drag acceleration = dragk * rho * v^2.
                                 * (Drag force = 0.5 * rho * v^2 * Cd * A; dividing by the mass gives an
                                 * acceleration, so one number per kind covers shape, size and mass.) */
    float thrust;               /* rocket motor acceleration, m/s^2 */
    float burn;                 /* rocket motor burn time, s */
    float len;                  /* projectile line length, m */
    float damage;               /* direct hit damage */
    unsigned char c0[3], c1[3]; /* colour at birth and at the end */
    float alpha;                /* peak opacity */
} KindDef;

/* Colours are chosen to read well on a sand-coloured desert: dust is sand, smoke is dark grey that
 * lightens as it thins, fire goes from yellow-white to deep red-orange as it cools. */
static const KindDef KD[PK_KINDS] = {
    /* dust  */ { 3.2f, 1.5f, 6.0f,    0.0f, 0.0f, 3.6f,    0.0f, 0.0f, 0.0f, 0.0f, { 205, 178, 128 }, { 215, 192, 150 }, 0.50f },
    /* smoke */ { 6.5f, 1.2f, 7.0f,  450.0f, 0.30f, 0.6f,   0.0f, 0.0f, 0.0f, 0.0f, {  58,  56,  54 }, {  96,  94,  92 }, 0.60f },
    /* fire  */ { 0.8f, 1.0f, 2.4f, 1300.0f, 2.50f, 0.8f,   0.0f, 0.0f, 0.0f, 0.0f, { 255, 225, 120 }, { 210,  50,  10 }, 0.80f },
    /* 30 mm shell: about 0.36 kg, 30 mm calibre, Cd 0.3 */
    /* cannon*/ { -1.0f, 0.0f, 0.0f,   0.0f, 0.0f, 2.95e-4f, 0.0f, 0.0f, 3.0f, 25.0f, { 255, 240,  60 }, { 255, 240, 60 }, 1.0f },
    /* 70 mm rocket: about 8 kg, motor 1.1 s, Cd 0.4 */
    /* rocket*/ { -1.0f, 0.0f, 0.0f,   0.0f, 0.0f, 2.3e-4f, 600.0f, 1.1f, 9.0f, 300.0f, { 205, 205, 210 }, { 205, 205, 210 }, 1.0f }
};

#define ROCKET_SPLASH_R   14.0f       /* blast radius of the warhead, m */
#define ROCKET_SPLASH_DMG 450.0f      /* damage at the very centre of the blast (falls to 0 at the radius) */
#define TRAIL_RATE        400.0f      /* fire particles per second along the rocket's path: dense enough
                                       * that the sprites overlap into a continuous trail at 800 m/s */

/* Small linear-congruential random generator kept inside the system. Particles only need
 * "looks random", not good statistics, and a private generator keeps the effects repeatable
 * (the same seed gives the same explosion), which helps testing. Returns 0..1. */
static float rnd(ParticleSystem *ps)             /* 0..1 */
{
    ps->rng = (ps->rng * 1664525UL + 1013904223UL) & 0xFFFFFFFFUL;
    return (float)((ps->rng >> 8) & 0xFFFFUL) * (1.0f / 65535.0f);
}

static float srnd(ParticleSystem *ps) { return rnd(ps) * 2.0f - 1.0f; }     /* -1..1 */

/* max = the most particles alive at once. This is the speed/memory guard: sprite effects simply
 * stop spawning when the array is full instead of slowing the game down. */
void particles_init(ParticleSystem *ps, int max, struct ObjectList *objects)
{
    da_init(&ps->a, (int)sizeof(Particle), max > 0 ? max : PARTICLE_MAX_DEFAULT);
    ps->objects = objects;
    ps->rng = 2463534242UL;
    ps->refused = 0;
    ps->impacts = 0;
}

void particles_free(ParticleSystem *ps) { da_free(&ps->a); }
void particles_clear(ParticleSystem *ps) { da_clear(&ps->a); }
int  particles_count(const ParticleSystem *ps) { return ps->a.n; }

/* Number of live particles of one kind (HUD / tests; a plain loop is fast enough). */
int particles_count_kind(const ParticleSystem *ps, int kind)
{
    int i, n = 0;
    for (i = 0; i < ps->a.n; i++)
        if (DA_AT(&ps->a, Particle, i)->kind == kind)
            n++;
    return n;
}

/* ------------------------------------------------------------------ */
/* making particles                                                    */

/* Makes one sprite. scale multiplies its size, life_scale its lifetime. Each particle gets
 * +-20..25 % random variation in life and size, so a cloud made of identical parts does not look
 * like copies of one disc. Refused (and counted) when the array is full: losing a puff of smoke
 * is better than a frame-rate drop. */
static int spawn_sprite(ParticleSystem *ps, int kind, Vec3 pos, Vec3 vel, float scale, float life_scale)
{
    Particle *p = (Particle *)da_push(&ps->a);
    const KindDef *k = &KD[kind];
    if (!p) {
        ps->refused++;
        return 0;
    }
    p->kind = kind;
    p->pos = pos;
    p->vel = vel;
    p->life = k->life * life_scale * (0.75f + 0.5f * rnd(ps));
    p->size0 = k->size0 * scale * (0.8f + 0.4f * rnd(ps));
    p->size1 = k->size1 * scale * (0.8f + 0.4f * rnd(ps));
    p->temp = k->temp;
    p->owner = -1;
    return 1;
}

/* Public entry for sprites only: a projectile needs an owner and has no life, so it must go
 * through particles_fire_cannon / rocket. */
int particles_spawn(ParticleSystem *ps, int kind, Vec3 pos, Vec3 vel, float scale)
{
    if (kind != PK_DUST && kind != PK_SMOKE && kind != PK_FIRE)
        return 0;
    return spawn_sprite(ps, kind, pos, vel, scale, 1.0f);
}

/* n puffs of dust around pos: random offset of +-scale metres, thrown up and sideways a little
 * (on top of vel, e.g. the backwash of a wheel). Starts 0.3 m above pos so it is not born inside
 * the ground and immediately clamped. */
void particles_dust(ParticleSystem *ps, Vec3 pos, Vec3 vel, float scale, int n)
{
    int i;
    for (i = 0; i < n; i++)
        spawn_sprite(ps, PK_DUST, v3(pos.x + srnd(ps) * scale, pos.y + 0.3f, pos.z + srnd(ps) * scale),
                     v3(vel.x + srnd(ps) * 1.5f, vel.y + rnd(ps) * 1.5f, vel.z + srnd(ps) * 1.5f), scale, 1.0f);
}

/* An explosion is a recipe of sprites, bigger with 'power' (1 = a rocket warhead):
 *  - a fire ball: many fire sprites flung out in random directions, biased upwards;
 *  - smoke: slower, larger, dark sprites that will rise on their own heat;
 *  - if the blast is close to the ground, a ring of dust thrown out sideways.
 * The sprites then behave by themselves (buoyancy, drag, fading): no animation is scripted. */
void particles_explosion(ParticleSystem *ps, Vec3 pos, float power)
{
    int i, nf = (int)(12.0f * power) + 4, ns = (int)(9.0f * power) + 3, nd = (int)(8.0f * power) + 2;
    Vec3 d, v;
    float s, gh;

    for (i = 0; i < nf; i++) {
        d = v3_norm(v3(srnd(ps), 0.4f + rnd(ps), srnd(ps)));
        s = (3.0f + 6.0f * rnd(ps)) * power;
        spawn_sprite(ps, PK_FIRE, v3_add(pos, v3_scale(d, 0.8f * power)), v3_scale(d, s), 1.4f * power, 1.0f);
    }
    for (i = 0; i < ns; i++) {
        d = v3_norm(v3(srnd(ps), 0.6f + rnd(ps), srnd(ps)));
        s = (1.0f + 4.0f * rnd(ps)) * power;
        spawn_sprite(ps, PK_SMOKE, v3_add(pos, v3_scale(d, 1.0f * power)), v3_scale(d, s), 1.2f * power, 1.0f);
    }
    gh = world_ground_height(pos.x, pos.z);
    if (pos.y - gh < 6.0f * power) {                    /* near the ground: a ring of dust */
        for (i = 0; i < nd; i++) {
            d = v3_norm(v3(srnd(ps), 0.0f, srnd(ps)));
            v = v3_add(v3_scale(d, (4.0f + 8.0f * rnd(ps)) * power), v3(0.0f, 1.0f + 2.0f * rnd(ps), 0.0f));
            spawn_sprite(ps, PK_DUST, v3(pos.x + d.x * 2.0f, gh + 0.5f, pos.z + d.z * 2.0f), v, 1.3f * power, 1.0f);
        }
    }
}

/* Makes a projectile. A projectile must NEVER be lost (a missing rocket would be a gameplay bug,
 * a missing puff of smoke would not), so when the array is full it takes the place of the sprite
 * that has the least life left, i.e. the one about to vanish anyway. Only if the array were full of
 * projectiles would the shot be refused. */
static int spawn_projectile(ParticleSystem *ps, int kind, Vec3 pos, Vec3 vel, int owner)
{
    Particle *p = (Particle *)da_push(&ps->a);
    int i, best = -1;
    float best_left = 1e30f, left;

    if (!p) {
        for (i = 0; i < ps->a.n; i++) {
            const Particle *q = DA_AT(&ps->a, Particle, i);
            if (q->life < 0.0f) continue;
            left = q->life - q->age;
            if (left < best_left) { best_left = left; best = i; }
        }
        if (best < 0) {
            ps->refused++;
            return 0;
        }
        p = DA_AT(&ps->a, Particle, best);
        memset(p, 0, sizeof(*p));
    }
    p->kind = kind;
    p->pos = pos;
    p->vel = vel;
    p->life = -1.0f;
    p->burn = KD[kind].burn;
    p->owner = owner;
    return 1;
}

/* vel is the full world velocity at launch (muzzle velocity plus the shooter's own velocity).
 * owner is the object id of the shooter: its own rounds cannot hit it. */
int particles_fire_cannon(ParticleSystem *ps, Vec3 pos, Vec3 vel, int owner)
{
    return spawn_projectile(ps, PK_CANNON, pos, vel, owner);
}

/* Same as the cannon, but the rocket starts its motor (burn time from the kind table) and, while it
 * burns, leaves the fire trail: see step_projectile(). */
int particles_fire_rocket(ParticleSystem *ps, Vec3 pos, Vec3 vel, int owner)
{
    return spawn_projectile(ps, PK_ROCKET, pos, vel, owner);
}

/* ------------------------------------------------------------------ */
/* physics                                                             */

/* What a projectile does when it hits something: damage, and an effect that fits. The effect is
 * placed 0.3 m out along the surface normal so it starts outside the surface that was hit.
 *  - cannon round: 25 damage to an object, a spark (small short fire sprite), dust on the ground
 *    or a puff of smoke on an object;
 *  - rocket: 300 damage direct hit plus blast damage to everything near (objects_splash), a full
 *    explosion, and six lumps of dirt thrown out along the normal. */
static void impact(ParticleSystem *ps, const Particle *pr, const WorldHit *h)
{
    Vec3 at = v3_add(h->point, v3_scale(h->normal, 0.3f)), v;
    int i, n;

    ps->impacts++;
    if (pr->kind == PK_CANNON) {
        if (h->kind == WORLD_HIT_OBJECT && ps->objects)
            objects_damage(ps->objects, ps, h->object, KD[PK_CANNON].damage);
        spawn_sprite(ps, PK_FIRE, at, v3_scale(h->normal, 1.0f), 0.35f, 0.5f);
        if (h->kind == WORLD_HIT_TERRAIN)
            particles_dust(ps, at, v3_scale(h->normal, 1.5f), 0.9f, 2);
        else
            spawn_sprite(ps, PK_SMOKE, at, v3_scale(h->normal, 1.5f), 0.5f, 0.6f);
        return;
    }
    /* rocket warhead */
    if (ps->objects) {
        if (h->kind == WORLD_HIT_OBJECT)
            objects_damage(ps->objects, ps, h->object, KD[PK_ROCKET].damage);
        objects_splash(ps->objects, ps, at, ROCKET_SPLASH_R, ROCKET_SPLASH_DMG);
    }
    particles_explosion(ps, at, 1.0f);
    n = 6;
    for (i = 0; i < n; i++) {                           /* flying dirt */
        v = v3_add(v3_scale(h->normal, 6.0f + 10.0f * rnd(ps)), v3(srnd(ps) * 6.0f, 0.0f, srnd(ps) * 6.0f));
        spawn_sprite(ps, PK_DUST, at, v, 0.7f, 0.7f);
    }
}

/* One physics step of a dust / smoke / fire sprite.
 *
 * Forces, in order:
 *  1. Gravity, or for a hot gas BUOYANCY instead: a parcel of gas at temperature Tp inside air at
 *     Ta has density ratio Ta/Tp (same pressure), so the net acceleration is g * (Tp/Ta - 1) upwards.
 *     That is positive while the gas is hotter than the air (smoke rises) and shrinks to 0 as the
 *     gas cools towards the air temperature, which makes plumes slow down and spread at height.
 *  2. Drag against the AIR (velocity relative to the wind): a = -dragk * rho * |v| * v. Light, large
 *     things (dust, smoke) have a high dragk and stop moving quickly.
 *     The drag is applied "implicitly": v_new = v / (1 + k), with k = dragk * rho * |v| * dt. The
 *     simple explicit way (v -= k * v) overshoots and flips the velocity if k > 1, i.e. if the step
 *     or the drag is large; the implicit form is stable for ANY step and any drag.
 * Then the ground: a sprite never goes below the terrain (+0.2 m); it loses its downward speed and
 * some sliding speed, so dust settles and rolls a little instead of sinking through the map. */
static void step_sprite(ParticleSystem *ps, Particle *p, float dt)
{
    float rho, ta, k, speed, gh;
    Vec3 w, vr, a;
    (void)ps;

    world_air(p->pos.y, &rho, &ta);
    w = world_wind(p->pos);
    a = v3(0.0f, -WORLD_G, 0.0f);
    if (p->temp > 0.0f) {
        a.y = WORLD_G * (p->temp / ta - 1.0f);                   /* buoyancy of a gas that is warmer than the air */
        p->temp = ta + (p->temp - ta) * m_exp(-KD[p->kind].cool * dt);
    }
    p->vel = v3_add(p->vel, v3_scale(a, dt));
    vr = v3_sub(p->vel, w);                                      /* drag against the moving air, implicit: stable for any size */
    speed = v3_len(vr);
    k = KD[p->kind].dragk * rho * speed * dt;
    p->vel = v3_add(w, v3_scale(vr, 1.0f / (1.0f + k)));
    p->pos = v3_add(p->pos, v3_scale(p->vel, dt));
    gh = world_ground_height(p->pos.x, p->pos.z);
    if (p->pos.y < gh + 0.2f) {                                  /* the ground stops it */
        p->pos.y = gh + 0.2f;
        if (p->vel.y < 0.0f) p->vel.y = 0.0f;
        p->vel.x *= 0.9f;
        p->vel.z *= 0.9f;
    }
}

/* One physics step of a projectile; returns 1 if it is gone (hit something or left the world).
 *
 * Rocket: while the motor burns it adds 'thrust' (600 m/s^2) along the current flight direction
 * for 1.1 s, then it coasts and drops like a stone with drag. A cannon round just flies.
 * Gravity and implicit drag are as in step_sprite (a round has a small dragk so it keeps its speed;
 * its drag grows with the SQUARE of the speed, so it loses speed fastest right after it leaves the
 * barrel, as real shells do).
 *
 * The hit test uses the whole path of this step (p0 -> p1), never only the end point: at 800 m/s a
 * step is 13 m long, longer than a truck. If something is hit, the projectile is removed here and
 * impact() makes the effect; the rest of the path is not flown.
 * The rocket's fire trail is spawned along the path, spaced evenly, so it is continuous at any speed
 * and not a row of dots at the end positions only. */
static int step_projectile(ParticleSystem *ps, Particle *p, float dt)
{
    const KindDef *kd = &KD[p->kind];
    float rho, ta, k, speed;
    Vec3 p0 = p->pos, p1, a, w, vr, d;
    WorldHit hit;
    int n, i;

    world_air(p0.y, &rho, &ta);
    w = world_wind(p0);
    a = v3(0.0f, -WORLD_G, 0.0f);
    if (p->burn > 0.0f) {                                        /* rocket motor pushes along the flight path */
        d = v3_norm(p->vel);
        a = v3_add(a, v3_scale(d, kd->thrust));
        p->burn -= dt;
    }
    p->vel = v3_add(p->vel, v3_scale(a, dt));
    vr = v3_sub(p->vel, w);
    speed = v3_len(vr);
    k = kd->dragk * rho * speed * dt;
    p->vel = v3_add(w, v3_scale(vr, 1.0f / (1.0f + k)));
    p1 = v3_add(p0, v3_scale(p->vel, dt));

    if (world_segment_hit(p0, p1, p->owner, &hit)) {
        impact(ps, p, &hit);
        return 1;
    }
    if (p->kind == PK_ROCKET && p->burn > 0.0f) {                /* short fire trail along the path of this step */
        p->emit += TRAIL_RATE * dt;
        n = (int)p->emit;
        p->emit -= (float)n;
        for (i = 0; i < n; i++) {
            float f = (float)(i + 1) / (float)(n + 1);
            Vec3 at = v3_add(p0, v3_scale(v3_sub(p1, p0), f));
            spawn_sprite(ps, PK_FIRE, at, v3_add(v3_scale(p->vel, 0.04f), v3(srnd(ps) * 2.0f, srnd(ps) * 2.0f, srnd(ps) * 2.0f)),
                         0.45f, 0.14f);
        }
    }
    p->pos = p1;
    if (!world_inside_map(p1.x, p1.z) || p1.y > 40000.0f)       /* left the map */
        return 1;
    return 0;
}

/* Advances every particle by one fixed step.
 *
 * Two details matter here:
 *  - The loop runs BACKWARDS so that removing a dead particle (swap with the last one) never
 *    skips an element: the one swapped in came from the end, which has either been processed
 *    already or was spawned during this very step (and then simply waits for the next step).
 *  - Particles are updated on a COPY (tmp). Updating can spawn new particles (a trail, an impact
 *    effect), which may reallocate the array and invalidate pointers into it; the copy stays valid,
 *    and it is written back by index afterwards. New particles are appended at the end, so they are
 *    first updated in the NEXT step, which is what we want (age 0 on their first drawn frame). */
void particles_update(ParticleSystem *ps, float dt)
{
    int i;
    Particle tmp;

    for (i = ps->a.n - 1; i >= 0; i--) {
        int dead = 0;
        tmp = *DA_AT(&ps->a, Particle, i);               /* spawns below may move the array: work on a copy */
        tmp.age += dt;
        if (tmp.life >= 0.0f && tmp.age >= tmp.life) {
            dead = 1;
        } else if (tmp.kind == PK_CANNON || tmp.kind == PK_ROCKET) {
            dead = step_projectile(ps, &tmp, dt);
        } else {
            step_sprite(ps, &tmp, dt);
            if (!world_inside_map(tmp.pos.x, tmp.pos.z)) dead = 1;
        }
        if (dead) {
            /* index i is still the same particle: spawns only append */
            da_remove_swap(&ps->a, i);
        } else {
            *DA_AT(&ps->a, Particle, i) = tmp;
        }
    }
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */

#ifndef TERRAIN_NO_GL

/* Sprites are drawn as discs made of triangles: the centre vertex has the particle's alpha and the
 * rim vertices have alpha 0, so with smooth shading the disc fades from the middle to nothing and
 * looks like a soft ball without needing a texture (textures are slow on software renderers such
 * as AROS). The number of sides depends on how big the sprite is on screen (4 for a speck, 8 for a
 * big cloud), so small sprites cost almost nothing. The unit-circle points are computed once. */
static float g_cs[3][9][2];          /* unit circle points for 4, 6 and 8 sides */
static int g_cs_ready = 0;
static const int SIDES[3] = { 4, 6, 8 };

/* Fills the circle table once: for each of the 4, 6 and 8 sided discs the points lie at angles
 * 360 * i / sides + 22.5 degrees (0.3927 rad); the last point repeats the first to close the disc. */
static void cs_init(void)
{
    int s, i;
    for (s = 0; s < 3; s++)
        for (i = 0; i <= SIDES[s]; i++) {
            float t = 6.2831853f * (float)i / (float)SIDES[s] + 0.3926991f;
            g_cs[s][i][0] = m_cos(t);
            g_cs[s][i][1] = m_sin(t);
        }
    g_cs_ready = 1;
}

/* Draws all sprites of one kind (called once per kind to control the order: see particles_draw).
 * Each sprite faces the camera: its disc is built from the camera's right and up vectors, which is
 * the simplest "billboard". 'focal' converts a size in metres to pixels at a distance, to choose the
 * level of detail and to skip sprites smaller than a pixel. */
static void draw_sprites(const ParticleSystem *ps, int kind, const TerrainView *v, float max_dist, float focal)
{
    const KindDef *kd = &KD[kind];
    int i, j, s;
    float u, r, z, px, al, f, cr, cg, cb, t;
    Vec3 d, c, ax, ay, e0, e1;

    for (i = 0; i < ps->a.n; i++) {
        const Particle *p = DA_AT(&ps->a, Particle, i);
        if (p->kind != kind)
            continue;
        d = v3_sub(p->pos, v->eye);
        z = v3_dot(d, v->fwd);                           /* distance along the view direction */
        u = p->age / p->life;                            /* 0 = just born, 1 = about to die */
        r = p->size0 + (p->size1 - p->size0) * u;
        if (z < -r || z > max_dist)
            continue;
        if (z < 0.5f) z = 0.5f;
        px = r * focal / z;                              /* radius on the screen, pixels */
        if (px < 0.6f)
            continue;
        s = px < 4.0f ? 0 : (px < 14.0f ? 1 : 2);
        f = u * 8.0f; if (f > 1.0f) f = 1.0f;            /* quick fade in (first 12 % of the life), then fade out */
        al = kd->alpha * f * (1.0f - u);
        if (al < 0.02f)
            continue;
        t = u;
        cr = ((float)kd->c0[0] + ((float)kd->c1[0] - (float)kd->c0[0]) * t) * (1.0f / 255.0f);
        cg = ((float)kd->c0[1] + ((float)kd->c1[1] - (float)kd->c0[1]) * t) * (1.0f / 255.0f);
        cb = ((float)kd->c0[2] + ((float)kd->c1[2] - (float)kd->c0[2]) * t) * (1.0f / 255.0f);
        c = p->pos;
        ax = v3_scale(v->right, r);
        ay = v3_scale(v->up, r);
        for (j = 0; j < SIDES[s]; j++) {
            e0 = v3_add(c, v3_add(v3_scale(ax, g_cs[s][j][0]), v3_scale(ay, g_cs[s][j][1])));
            e1 = v3_add(c, v3_add(v3_scale(ax, g_cs[s][j + 1][0]), v3_scale(ay, g_cs[s][j + 1][1])));
            glColor4f(cr, cg, cb, al);
            glVertex3f(c.x, c.y, c.z);
            glColor4f(cr, cg, cb, 0.0f);
            glVertex3f(e0.x, e0.y, e0.z);
            glVertex3f(e1.x, e1.y, e1.z);
        }
    }
}

/* Draws the whole particle system. Call after the opaque scene (terrain, objects, aircraft).
 *
 * Order matters:
 *  1. Projectiles first: opaque GL_LINES that write the depth buffer, so terrain and buildings hide
 *     them correctly. The line runs from the particle's position back along its velocity, so it
 *     "trails" behind the head (3 m yellow for a cannon round, 9 m grey for a rocket).
 *  2. Sprites last, with blending on and depth WRITES off (depth testing stays on, so they are still
 *     hidden by anything in front). Without depth writes, overlapping transparent discs blend with
 *     each other instead of cutting holes in one another. They are not sorted by distance (too
 *     expensive for 4000 particles); the fixed order dust -> smoke -> fire puts bright fire on top of
 *     the dark smoke, which is right for explosions and hides most sorting errors.
 * Lighting and culling are switched off for particles and restored afterwards. */
void particles_draw(const ParticleSystem *ps, const TerrainView *v, float max_dist)
{
    int i, kind;
    float focal = (float)v->vp_h * 0.5f / v->tan_v;

    if (ps->a.n <= 0)
        return;
    if (!g_cs_ready)
        cs_init();
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);

    /* projectiles: opaque lines, the tail trails behind the head */
    glLineWidth(2.0f);
    glBegin(GL_LINES);
    for (i = 0; i < ps->a.n; i++) {
        const Particle *p = DA_AT(&ps->a, Particle, i);
        Vec3 d, t;
        if (p->kind != PK_CANNON && p->kind != PK_ROCKET)
            continue;
        d = v3_sub(p->pos, v->eye);
        if (d.x * d.x + d.y * d.y + d.z * d.z > max_dist * max_dist)
            continue;
        t = v3_sub(p->pos, v3_scale(v3_norm(p->vel), KD[p->kind].len));
        glColor3ub(KD[p->kind].c0[0], KD[p->kind].c0[1], KD[p->kind].c0[2]);
        glVertex3f(p->pos.x, p->pos.y, p->pos.z);
        glVertex3f(t.x, t.y, t.z);
    }
    glEnd();
    glLineWidth(1.0f);

    /* sprites: dust and smoke first, fire on top; no depth writes so they blend with each other */
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glShadeModel(GL_SMOOTH);
    glBegin(GL_TRIANGLES);
    for (kind = PK_DUST; kind <= PK_FIRE; kind++)
        draw_sprites(ps, kind, v, max_dist, focal);
    glEnd();

    glShadeModel(GL_FLAT);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
}

#endif
