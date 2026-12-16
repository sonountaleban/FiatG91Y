#include <stddef.h>
#include "world.h"
#include "terrain.h"
#include "objects.h"
#include "atmos.h"

#define AIR_STEP   500.0f
#define AIR_N      65                       /* 0 .. 32 km */

static ObjectList *g_objs = NULL;
static float g_rho[AIR_N], g_temp[AIR_N];
static int g_air_ready = 0;

void world_set_objects(ObjectList *list) { g_objs = list; }

float world_ground_height(float x, float z)
{
    return terrain_height(x, z);
}

Vec3 world_ground_normal(float x, float z)
{
    const float e = 2.0f;
    float dx = world_ground_height(x + e, z) - world_ground_height(x - e, z);
    float dz = world_ground_height(x, z + e) - world_ground_height(x, z - e);
    return v3_norm(v3(-dx, 2.0f * e, -dz));
}

int world_point_solid(Vec3 p)
{
    return g_objs ? objects_point_solid(g_objs, p) : 0;
}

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
        t = 0.0f;
        hit->kind = WORLD_HIT_TERRAIN;
    } else {
        t = 2.0f;
        for (i = 1; i <= n; i++) {
            t1 = (float)i / (float)n;
            p = v3_add(a, v3_scale(d, t1));
            if (p.y < world_ground_height(p.x, p.z)) {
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

float world_extent(void)
{
    return (float)(TERRAIN_N / 2) * TERRAIN_CELL;
}

int world_inside_map(float x, float z)
{
    float e = world_extent();
    return x > -e && x < e && z > -e && z < e;
}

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

void world_air(float alt, float *rho, float *temp_k)
{
    float f;
    int i;

    if (!g_air_ready)
        world_physics_refresh();
    f = alt / AIR_STEP;
    if (f < 0.0f) f = 0.0f;
    if (f > (float)(AIR_N - 1) - 0.001f) f = (float)(AIR_N - 1) - 0.001f;
    i = (int)f;
    f -= (float)i;
    *rho = g_rho[i] + (g_rho[i + 1] - g_rho[i]) * f;
    *temp_k = g_temp[i] + (g_temp[i + 1] - g_temp[i]) * f;
}

Vec3 world_wind(Vec3 p)
{
    (void)p;
    return v3(0.0f, 0.0f, 0.0f);
}
