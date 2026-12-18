/* world.c - the physics' view of the world.
 *
 * Flight, particles and weapons never talk to the terrain or the object list directly: they ask
 * "how high is the ground here?", "is this point inside something solid?", "what does this line
 * hit first?", "how dense is the air at this altitude?". That keeps every physics module simple and
 * means a new kind of obstacle only has to be taught to the object list, not to every caller. */
#include <stddef.h>
#include "world.h"
#include "terrain.h"
#include "objects.h"
#include "atmos.h"

/* Air table: density and temperature every 500 m from 0 to 32 km. atmos_get() does real maths
 * (pow, exp...) and is too slow to call for thousands of particles 60 times a second, so the
 * values are computed once and looked up with linear interpolation. 32 km is far above anything
 * that matters; the last entry is simply reused above it. */
#define AIR_STEP   500.0f
#define AIR_N      65                       /* 0 .. 32 km */

static ObjectList *g_objs = NULL;           /* the objects that can be hit (NULL: terrain only) */
static float g_rho[AIR_N], g_temp[AIR_N];
static int g_air_ready = 0;

void world_set_objects(ObjectList *list) { g_objs = list; }

/* Terrain height from the full-resolution map (not the LOD mesh that is drawn), so physics gives
 * the same answer whatever the camera is looking at. */
float world_ground_height(float x, float z)
{
    return terrain_height(x, z);
}

/* Surface normal by central differences over +-2 m. The normal of (x,y,z) -> y - h(x,z) is
 * (-dh/dx, 1, -dh/dz); with differences taken over 2e metres that is (-dx, 2e, -dz) before
 * normalising. Used to orient vehicles and to bounce effects off the surface. */
Vec3 world_ground_normal(float x, float z)
{
    const float e = 2.0f;
    float dx = world_ground_height(x + e, z) - world_ground_height(x - e, z);
    float dz = world_ground_height(x, z + e) - world_ground_height(x, z - e);
    return v3_norm(v3(-dx, 2.0f * e, -dz));
}

/* flight.c calls this for every crash point of the aircraft, so any solid object is automatically
 * something the aircraft can crash into. */
int world_point_solid(Vec3 p)
{
    return g_objs ? objects_point_solid(g_objs, p) : 0;
}

/* First thing a straight segment a->b hits: the terrain or a solid object, whichever is nearer.
 *
 * Projectiles move hundreds of metres per step, so checking only the end point would let them fly
 * through buildings ("tunnelling"): the whole path of the step is tested instead.
 *
 * Terrain: the surface is not an analytic shape, so the segment is walked in steps of about 12 m
 * (finer than the 100 m terrain cells, so no hill can hide between two samples) until a sample is
 * below ground; then 10 bisections narrow the crossing to a few millimetres.
 * Objects: exact segment-versus-box tests, see objects_segment_hit().
 * 'hit' is always filled in; the return value says whether anything was hit. */
int world_segment_hit(Vec3 a, Vec3 b, int ignore, WorldHit *hit)
{
    Vec3 d = v3_sub(b, a), p, n_obj;
    float len = v3_len(d), t, t_obj, t0, t1, tm;
    int n, i, k, obj_id;

    hit->kind = WORLD_HIT_NONE;
    hit->object = -1;
    hit->t = 1.0f;
    hit->point = b;
    hit->normal = v3(0.0f, 1.0f, 0.0f);

    /* terrain: march along the segment, then bisect inside the step that crosses the surface */
    n = (int)(len / 12.0f) + 1;
    t0 = 0.0f;
    if (a.y < world_ground_height(a.x, a.z)) {
        /* it already starts below ground: that is a hit at the very start */
        t = 0.0f;
        hit->kind = WORLD_HIT_TERRAIN;
    } else {
        t = 2.0f;                                    /* 2 = "not found yet" (t is 0..1 when found) */
        for (i = 1; i <= n; i++) {
            t1 = (float)i / (float)n;
            p = v3_add(a, v3_scale(d, t1));
            if (p.y < world_ground_height(p.x, p.z)) {
                /* t0 is above ground, t1 is below: halve the interval 10 times (1/1024 of a step) */
                for (k = 0; k < 10; k++) {
                    tm = 0.5f * (t0 + t1);
                    p = v3_add(a, v3_scale(d, tm));
                    if (p.y < world_ground_height(p.x, p.z)) t1 = tm; else t0 = tm;
                }
                t = t1;
                hit->kind = WORLD_HIT_TERRAIN;
                break;
            }
            t0 = t1;
        }
    }
    if (hit->kind == WORLD_HIT_TERRAIN) {
        hit->t = t;
        hit->point = v3_add(a, v3_scale(d, t));
        hit->normal = world_ground_normal(hit->point.x, hit->point.z);
    }

    /* solid objects: only the part of the segment in front of a terrain hit counts */
    if (g_objs && objects_segment_hit(g_objs, a, b, ignore, &t_obj, &obj_id, &n_obj)) {
        if (hit->kind == WORLD_HIT_NONE || t_obj < hit->t) {
            hit->kind = WORLD_HIT_OBJECT;
            hit->t = t_obj;
            hit->point = v3_add(a, v3_scale(d, t_obj));
            hit->normal = n_obj;
            hit->object = obj_id;
        }
    }
    return hit->kind != WORLD_HIT_NONE;
}

/* The map is a square centred on the origin: half its side is (samples / 2) * cell size. */
float world_extent(void)
{
    return (float)(TERRAIN_N / 2) * TERRAIN_CELL;
}

/* Strictly inside, so a particle that reaches the edge is removed before it would read outside
 * the height array. */
int world_inside_map(float x, float z)
{
    float e = world_extent();
    return x > -e && x < e && z > -e && z < e;
}

/* Rebuilds the air table. Call it after atmos_set() changes the weather of the day. */
void world_physics_refresh(void)
{
    int i;
    AirData ad;
    for (i = 0; i < AIR_N; i++) {
        atmos_get((float)i * AIR_STEP, &ad);
        g_rho[i] = ad.rho;
        g_temp[i] = ad.temp_k;
    }
    g_air_ready = 1;
}

/* Air density (kg/m^3) and temperature (K) at an altitude, by linear interpolation in the table.
 * Below sea level and above the table the end values are used (clamped) instead of extrapolating,
 * which could give a negative density. */
void world_air(float alt, float *rho, float *temp_k)
{
    float f;
    int i;

    if (!g_air_ready)
        world_physics_refresh();
    f = alt / AIR_STEP;
    if (f < 0.0f) f = 0.0f;
    if (f > (float)(AIR_N - 1) - 0.001f) f = (float)(AIR_N - 1) - 0.001f;
    i = (int)f;                                      /* table entry below */
    f -= (float)i;                                   /* 0..1 between that entry and the next */
    *rho = g_rho[i] + (g_rho[i + 1] - g_rho[i]) * f;
    *temp_k = g_temp[i] + (g_temp[i + 1] - g_temp[i]) * f;
}

/* No wind yet. Particles already subtract it from their velocity before computing drag, so a
 * wind model (even a simple constant or altitude-dependent one) only has to change this function. */
Vec3 world_wind(Vec3 p)
{
    (void)p;
    return v3(0.0f, 0.0f, 0.0f);
}
