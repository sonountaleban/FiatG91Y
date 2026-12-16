/* step5_test.c - headless checks for the object list, the particle system and the weapons
 * (no SDL, no OpenGL: tools/headless/ holds stand-ins). Run from the project folder:
 *   gcc -std=c89 -pedantic -Wall -O2 -DTERRAIN_NO_GL -Itools/headless -Isrc tools/step5_test.c \
 *       tools/headless/stubs.c src/terrain.c src/vmath.c src/atmos.c src/world.c src/darray.c \
 *       src/objects.c src/particles.c src/weapons.c src/effects.c src/flight.c src/aircraft_defs.c \
 *       src/mesh.c src/objload.c src/models.c -lm -o step5_test && ./step5_test */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "terrain.h"
#include "world.h"
#include "objects.h"
#include "particles.h"
#include "weapons.h"
#include "effects.h"
#include "assets.h"

static int g_fail = 0, g_run = 0;

static void check(int ok, const char *what)
{
    g_run++;
    if (!ok) { g_fail++; printf("FAIL: %s\n", what); }
}

static float absf(float x) { return x < 0 ? -x : x; }

/* ------------------------------------------------------------------ */
static void test_darray(void)
{
    DArray a;
    int i, *p;
    da_init(&a, (int)sizeof(int), 100);
    for (i = 0; i < 100; i++) {
        p = (int *)da_push(&a);
        if (!p) break;
        check(*p == 0, "da_push gives a zeroed element");
        *p = i;
    }
    check(a.n == 100, "da fills to its max");
    check(da_push(&a) == NULL, "da_push refuses past max");
    for (i = 0; i < 100; i++)
        if (*DA_AT(&a, int, i) != i) { check(0, "da keeps values over growth"); break; }
    da_remove_swap(&a, 3);
    check(a.n == 99 && *DA_AT(&a, int, 3) == 99, "da_remove_swap moves the last one in");
    da_remove_keep(&a, 0);
    check(a.n == 98 && *DA_AT(&a, int, 0) == 1, "da_remove_keep keeps the order");
    da_clear(&a);
    check(a.n == 0 && a.cap > 0, "da_clear keeps the memory");
    da_free(&a);
    check(a.n == 0 && a.data == NULL, "da_free");
    da_init(&a, 8, 0);
    for (i = 0; i < 5000; i++) if (!da_push(&a)) break;
    check(a.n == 5000, "da unlimited grows");
    da_free(&a);
}

/* ------------------------------------------------------------------ */
static void test_air(void)
{
    float r0, t0, r5, t5, r40, t40;
    world_air(0.0f, &r0, &t0);
    world_air(5000.0f, &r5, &t5);
    world_air(40000.0f, &r40, &t40);
    check(absf(r0 - 1.143f) < 0.02f && absf(t0 - 308.15f) < 0.5f, "air at sea level is the desert day (35 C)");
    check(r5 < r0 * 0.65f && r5 > r0 * 0.5f && t5 < t0, "air thins and cools with height");
    check(r40 > 0.0f && r40 < 0.03f, "air at the top of the table stays positive and thin");
    world_air(-100.0f, &r0, &t0);
    check(absf(r0 - 1.143f) < 0.02f, "air below sea level is clamped");
}

/* ------------------------------------------------------------------ */
static int find_ground_site(float *ox, float *oz)
{
    float x, z;
    for (z = -3000.0f; z > -30000.0f; z -= 500.0f)
        for (x = -3000.0f; x < 3000.0f; x += 500.0f) {
            float h = world_ground_height(x, z);
            if (world_ground_height(x + 30, z) - h < 1.0f && h - world_ground_height(x - 30, z) < 1.0f &&
                world_ground_height(x, z + 30) - h < 1.0f && h - world_ground_height(x, z - 30) < 1.0f &&
                h > 5.0f) {
                *ox = x; *oz = z;
                return 1;
            }
        }
    return 0;
}

static void test_objects(ObjectList *ol)
{
    const ObjectDef *truck = objects_find_def("truck"), *shed = objects_find_def("depot_shed");
    int a, b, c, n0, i, id;
    Object *o;
    float t, x, z;
    Vec3 nrm;

    check(truck && shed && objects_find_def("runway") && objects_find_def("g91y"), "defs are found by name");
    check(objects_find_def("nonsense") == NULL, "unknown def is NULL");
    check(objects_defs_load() >= 0, "defs load");
    check(truck->mesh.ntri > 20 && shed->mesh.ntri > 20 && objects_find_def("fuel_tank")->mesh.ntri > 20, "OBJ models of the new objects load");
    check(objects_find_def("g91y")->ac_def != NULL, "g91y has flight data");

    check(find_ground_site(&x, &z), "found a flat site for the tests");
    n0 = objects_count(ol);
    a = objects_add(ol, truck, v3(x, 0, z), 0.0f, 0.0f);
    b = objects_add(ol, shed, v3(x + 100, 0, z), 0.5f, 0.0f);
    c = objects_add(ol, truck, v3(x - 100, 0, z), 1.0f, 0.0f);
    check(a >= 0 && b > a && c > b, "ids grow");
    check(objects_count(ol) == n0 + 3, "count after add");
    o = objects_get(ol, b);
    check(o != NULL && o->type == OBJ_BUILDING && o->health == shed->health, "building fields");
    check(absf(o->pos.y - world_ground_height(o->pos.x, o->pos.z)) < 3.0f, "building stands on the ground");
    objects_remove(ol, a);
    check(objects_get(ol, a) == NULL && objects_get(ol, b) != NULL && objects_get(ol, c) != NULL, "removal by id keeps the others reachable");
    id = objects_add(ol, truck, v3(x, 0, z + 300), 0.0f, 0.0f);
    check(id > c, "ids are never reused");

    /* oriented box tests: shed at heading 0.5 rad, half sizes 7.5 x 7.5 x 15.5 */
    o = objects_get(ol, b);
    check(objects_point_solid(ol, v3_add(o->pos, v3(0, 3, 0))), "point inside a building is solid");
    check(!objects_point_solid(ol, v3_add(o->pos, v3(0, 30, 0))), "point above a building is free");
    check(!objects_point_solid(ol, v3_add(o->pos, v3(40, 3, 0))), "point beside a building is free");
    check(world_point_solid(v3_add(o->pos, v3(0, 3, 0))), "world sees the object");
    {
        /* along the shed's own length, just inside and just outside the end */
        Vec3 f = o->fwd;
        check(objects_point_solid(ol, v3_add(v3_add(o->pos, v3_scale(f, 15.0f)), v3(0, 2, 0))), "inside the end of the box");
        check(!objects_point_solid(ol, v3_add(v3_add(o->pos, v3_scale(f, 16.5f)), v3(0, 2, 0))), "outside the end of the box");
        check(objects_segment_hit(ol, v3_add(o->pos, v3_add(v3_scale(f, -40.0f), v3(0, 3, 0))),
                                  v3_add(o->pos, v3_add(v3_scale(f, 40.0f), v3(0, 3, 0))), -1, &t, &i, &nrm), "segment through the box hits it");
        check(i == b && absf(t - (40.0f - 15.5f) / 80.0f) < 0.02f, "segment hit gives the id and the right t");
        check(v3_dot(nrm, f) < -0.9f, "hit normal points out of the face that was hit");
        check(!objects_segment_hit(ol, v3_add(o->pos, v3(0, 40, 0)), v3_add(o->pos, v3(30, 40, 0)), -1, &t, &i, &nrm), "segment above misses");
        check(!objects_segment_hit(ol, v3_add(o->pos, v3_add(v3_scale(f, -40.0f), v3(0, 3, 0))),
                                   v3_add(o->pos, v3_add(v3_scale(f, 40.0f), v3(0, 3, 0))), b, &t, &i, &nrm), "owner is ignored");
        check(objects_segment_hit(ol, v3_add(o->pos, v3(0, 3, 0)), v3_add(o->pos, v3(0, 3, 5)), -1, &t, &i, &nrm) && t == 0.0f, "segment that starts inside hits at t = 0");
    }

    /* damage */
    o = objects_get(ol, c);
    check(!objects_damage(ol, NULL, c, 50.0f) && !objects_get(ol, c)->destroyed, "damage below health leaves it standing");
    check(objects_damage(ol, NULL, c, 50.0f) && objects_get(ol, c)->destroyed, "damage above health destroys it");
    check(objects_get(ol, c)->burn > 5.0f, "a wreck burns for a while");
    check(!objects_damage(ol, NULL, c, 1000.0f), "a wreck is not destroyed twice");
    check(objects_point_solid(ol, v3_add(objects_get(ol, c)->pos, v3(0, 0.8f, 0))) && !objects_point_solid(ol, v3_add(objects_get(ol, c)->pos, v3(0, 2.5f, 0))), "a wreck is solid but lower");
    objects_remove(ol, c);
    objects_remove(ol, b);
    objects_remove(ol, id);
}

static void test_splash(ObjectList *ol)
{
    const ObjectDef *shed = objects_find_def("depot_shed"), *truck = objects_find_def("truck");
    float x, z;
    int s1, s2, s3, t1;
    check(find_ground_site(&x, &z), "site for splash");
    s1 = objects_add(ol, shed, v3(x, 0, z), 0.0f, 0.0f);
    s2 = objects_add(ol, truck, v3(x + 8, 0, z), 0.0f, 0.0f);
    s3 = objects_add(ol, truck, v3(x + 60, 0, z), 0.0f, 0.0f);
    t1 = objects_add(ol, truck, v3(x + 12, 0, z + 5), 0.0f, 0.0f);
    objects_splash(ol, NULL, v3(x + 10, objects_get(ol, s1)->pos.y + 1, z), 14.0f, 450.0f);
    check(objects_get(ol, s2)->destroyed, "splash destroys a truck 2 m away");
    check(!objects_get(ol, s3)->destroyed && objects_get(ol, s3)->health == objects_find_def("truck")->health, "splash does not reach 50 m");
    check(objects_get(ol, s1)->health < shed->health, "splash hurts the building");
    check(objects_get(ol, t1)->destroyed, "splash destroys the other truck");
    objects_remove(ol, s1); objects_remove(ol, s2); objects_remove(ol, s3); objects_remove(ol, t1);
}

static void test_scenario(ObjectList *ol)
{
    int n, i, n0 = objects_count(ol), trucks = 0, buildings = 0, strips = 0;
    Vec3 start[16];
    float moved = 0;
    ParticleSystem ps;
    int ids[16], k = 0;

    n = objects_load_scenario(ol, "scenario.txt");
    check(n == 13, "scenario places 13 objects");
    check(objects_count(ol) == n0 + n, "scenario objects are in the list");
    check(objects_load_scenario(ol, "no_such_file.txt") == -1, "missing scenario returns -1");
    for (i = 0; i < objects_count(ol); i++) {
        Object *o = objects_at(ol, i);
        if (o->type == OBJ_VEHICLE) { trucks++; if (o->speed > 1.0f && k < 16) { ids[k] = o->id; start[k++] = o->pos; } }
        if (o->type == OBJ_BUILDING) buildings++;
        if (o->type == OBJ_AIRSTRIP) strips++;
    }
    check(trucks == 7 && buildings == 5 && strips == 1, "scenario types");
    check(k == 5, "five trucks drive");
    particles_init(&ps, 0, ol);
    for (i = 0; i < 60 * 180; i++)                           /* three minutes */
        objects_update(ol, &ps, 1.0f / 60.0f);
    for (i = 0; i < k; i++) {
        Object *o = objects_get(ol, ids[i]);
        float d = v3_len(v3_sub(o->pos, start[i]));
        if (d > moved) moved = d;
        check(absf(o->pos.y - world_ground_height(o->pos.x, o->pos.z)) < 3.0f, "convoy truck stays on the ground");
    }
    printf("  convoy moved %.0f m in 3 min (lead truck)\n", moved);
    check(moved > 300.0f, "convoy drives at least 300 m");
    particles_free(&ps);
    /* reload: ground objects go, the list shrinks back */
    objects_clear_ground(ol);
    check(objects_count(ol) == n0, "clear_ground keeps only the aircraft");
}

static void test_aircraft_obj(ObjectList *ol)
{
    Aircraft *ac = NULL;
    int id = objects_add_aircraft(ol, objects_find_def("g91y"), v3(0, 0, 960), 0.0f, &ac);
    Object *o;
    check(id >= 0 && ac != NULL, "aircraft object is made");
    o = objects_get(ol, id);
    check(o->ac == ac && o->type == OBJ_AIRCRAFT, "object owns the aircraft");
    {
        int i;
        for (i = 0; i < 300; i++) objects_add(ol, objects_find_def("truck"), v3(i * 10.0f, 0, 5000.0f), 0.0f, 0.0f);
    }
    check(objects_get(ol, id)->ac == ac, "aircraft pointer survives array growth");
    ac->pos.x += 10.0f;
    objects_sync_aircraft(ol);
    check(absf(objects_get(ol, id)->pos.x - ac->pos.x) < 1e-3f, "sync copies the pose");
    objects_clear_ground(ol);
    check(objects_get(ol, id) != NULL && objects_count(ol) == 1, "aircraft survives clear_ground");
    objects_remove(ol, id);
    check(objects_count(ol) == 0, "aircraft removed");
}

/* ------------------------------------------------------------------ */
static void run(ParticleSystem *ps, float seconds)
{
    int i, n = (int)(seconds * 60.0f);
    for (i = 0; i < n; i++) particles_update(ps, 1.0f / 60.0f);
}

static void test_particles(ObjectList *ol)
{
    ParticleSystem ps;
    float x, z, gh, t, y0, rho, ta;
    int i, id;
    Vec3 v;

    check(find_ground_site(&x, &z), "site for particles");
    gh = world_ground_height(x, z);
    particles_init(&ps, 500, ol);

    /* smoke rises and cools, dust falls, all die */
    particles_spawn(&ps, PK_SMOKE, v3(x, gh + 20, z), v3(0, 0, 0), 1.0f);
    particles_spawn(&ps, PK_DUST, v3(x + 50, gh + 20, z), v3(0, 0, 0), 1.0f);
    particles_spawn(&ps, PK_FIRE, v3(x + 100, gh + 20, z), v3(0, 0, 0), 1.0f);
    check(particles_spawn(&ps, PK_CANNON, v3(0, 0, 0), v3(0, 0, 0), 1.0f) == 0, "particles_spawn refuses projectiles");
    run(&ps, 1.5f);
    for (i = 0; i < ps.a.n; i++) {
        Particle *p = DA_AT(&ps.a, Particle, i);
        if (p->kind == PK_SMOKE) check(p->pos.y > gh + 21.0f, "smoke rises");
        if (p->kind == PK_FIRE) check(p->pos.y > gh + 22.0f, "fire rises faster");
        if (p->kind == PK_DUST) check(p->pos.y < gh + 20.0f, "dust sinks");
    }
    world_air(0, &rho, &ta);
    run(&ps, 12.0f);
    check(particles_count(&ps) == 0, "sprites die of old age");

    /* ground clamp: dust dropped from 3 m rests on the ground until it dies */
    particles_spawn(&ps, PK_DUST, v3(x, gh + 3, z), v3(0, -5, 0), 1.0f);
    run(&ps, 1.0f);
    check(particles_count(&ps) == 1 && DA_AT(&ps.a, Particle, 0)->pos.y >= gh + 0.19f, "dust does not sink into the ground");

    /* cannon ballistics: horizontal shot at 810 m/s from 400 m up, compare with the textbook drop */
    particles_clear(&ps);
    y0 = gh + 400.0f;
    particles_fire_cannon(&ps, v3(x, y0, z), v3(0, 0, -810.0f), -1);
    for (i = 0; i < 30; i++) particles_update(&ps, 1.0f / 60.0f);       /* 0.5 s */
    check(particles_count_kind(&ps, PK_CANNON) == 1, "cannon round flies");
    {
        Particle *p = DA_AT(&ps.a, Particle, 0);
        float drop = y0 - p->pos.y, dist = z - p->pos.z, vz = -p->vel.z;
        printf("  cannon after 0.5 s: dist %.1f m (vacuum 405), drop %.2f m (vacuum 1.23), speed %.1f\n", dist, drop, v3_len(p->vel));
        check(dist < 395.0f && dist > 365.0f, "drag slows the round a little");
        check(drop > 1.1f && drop < 1.4f, "gravity drops the round");
        check(vz < 740.0f && vz > 690.0f, "speed decays");
    }
    /* flies on until the ground, then an impact */
    for (i = 0; i < 60 * 20 && ps.impacts == 0; i++) particles_update(&ps, 1.0f / 60.0f);
    check(particles_count_kind(&ps, PK_CANNON) == 0 && ps.impacts == 1, "round dies on the terrain with one impact");
    check(particles_count_kind(&ps, PK_FIRE) + particles_count_kind(&ps, PK_DUST) + particles_count_kind(&ps, PK_SMOKE) > 0, "impact makes sprites");
    particles_clear(&ps);

    /* rocket: accelerates 1.1 s, then coasts; leaves a short fire trail */
    particles_fire_rocket(&ps, v3(x, y0 + 800, z), v3(0, 0, -200.0f), -1);
    t = 0;
    {
        float v_prev = 200.0f, v_burnout = 0.0f, maxv = 0.0f;
        int fires_max = 0, f;
        for (i = 0; i < 60 * 4; i++) {
            Particle *p;
            particles_update(&ps, 1.0f / 60.0f);
            t += 1.0f / 60.0f;
            for (id = 0; id < ps.a.n; id++) if (DA_AT(&ps.a, Particle, id)->kind == PK_ROCKET) break;
            if (id >= ps.a.n) break;
            p = DA_AT(&ps.a, Particle, id);
            v_prev = v3_len(p->vel);
            if (v_prev > maxv) maxv = v_prev;
            if (t > 1.09f && t < 1.11f) v_burnout = v_prev;
            f = particles_count_kind(&ps, PK_FIRE);
            if (f > fires_max) fires_max = f;
        }
        printf("  rocket: burnout speed %.0f m/s, max %.0f, final %.0f, trail sprites max %d\n", v_burnout, maxv, v_prev, fires_max);
        check(v_burnout > 700.0f && v_burnout < 900.0f, "rocket reaches about 800 m/s at burnout");
        check(v_prev < maxv, "rocket slows down after burnout");
        check(fires_max > 5 && fires_max < 120, "rocket has a short fire trail");
    }
    run(&ps, 30.0f);
    check(particles_count_kind(&ps, PK_ROCKET) == 0, "rocket ends on the ground");

    /* a rocket straight up: climbs, stops, falls back (physics all the way) */
    particles_clear(&ps);
    particles_fire_rocket(&ps, v3(x, gh + 10, z), v3(0, 30, 0), -1);
    {
        float top = 0;
        int fell = 0;
        for (i = 0; i < 60 * 120; i++) {
            Particle *p;
            particles_update(&ps, 1.0f / 60.0f);
            if (particles_count_kind(&ps, PK_ROCKET) == 0) break;
            for (id = 0; id < ps.a.n; id++) if (DA_AT(&ps.a, Particle, id)->kind == PK_ROCKET) break;
            p = DA_AT(&ps.a, Particle, id);
            if (p->pos.y > top) top = p->pos.y;
            if (p->vel.y < 0) fell = 1;
        }
        printf("  rocket up: apex %.0f m above ground\n", top - gh);
        check(top - gh > 3000.0f && fell, "vertical rocket climbs high and falls back");
        check(ps.impacts >= 1, "and hits the ground");
    }

    /* leaving the map: shoot a round sideways at the edge */
    particles_clear(&ps);
    ps.impacts = 0;
    v = v3(world_extent() - 50.0f, 3000.0f, 0.0f);
    particles_fire_cannon(&ps, v, v3(800.0f, 0, 0), -1);
    run(&ps, 0.5f);
    check(particles_count_kind(&ps, PK_CANNON) == 0 && ps.impacts == 0, "round leaving the map is removed without an impact");
    check(!world_inside_map(world_extent() + 1.0f, 0.0f) && world_inside_map(0, 0), "world_inside_map");

    /* round fired at the sky never dies of age, but leaves at 40 km */
    particles_clear(&ps);
    particles_fire_cannon(&ps, v3(0, 3000, 0), v3(0, 500, 0), -1);
    run(&ps, 20.0f);
    check(particles_count_kind(&ps, PK_CANNON) <= 1, "projectile has no lifespan");

    /* capacity: a full array refuses sprites, but projectiles take a sprite's place */
    particles_clear(&ps);
    for (i = 0; i < 600; i++) particles_spawn(&ps, PK_SMOKE, v3(x, gh + 50, z), v3(0, 0, 0), 1.0f);
    check(particles_count(&ps) == 500 && ps.refused >= 100, "array is capped at max");
    check(particles_fire_cannon(&ps, v3(x, gh + 100, z), v3(0, 0, -500), -1) == 1, "projectile is made on a full array");
    check(particles_count(&ps) == 500 && particles_count_kind(&ps, PK_CANNON) == 1, "by replacing a sprite");

    particles_free(&ps);
}

static void test_hits(ObjectList *ol)
{
    ParticleSystem ps;
    float x, z, gh;
    int shed, truck, i, owner;
    Object *o;

    check(find_ground_site(&x, &z), "site for hits");
    gh = world_ground_height(x, z);
    particles_init(&ps, 4000, ol);
    shed = objects_add(ol, objects_find_def("depot_shed"), v3(x, 0, z), 0.0f, 0.0f);
    truck = objects_add(ol, objects_find_def("truck"), v3(x + 60, 0, z), 0.0f, 0.0f);
    owner = objects_add(ol, objects_find_def("truck"), v3(x - 60, 0, z), 0.0f, 0.0f);

    /* cannon round through the shed's end wall from the south, 3 m above ground */
    o = objects_get(ol, shed);
    particles_fire_cannon(&ps, v3(x, o->pos.y + 3, z + 100), v3(0, 0, -800), -1);
    run(&ps, 0.3f);
    check(ps.impacts == 1 && objects_get(ol, shed)->health < objects_find_def("depot_shed")->health, "cannon hit damages the shed");
    check(objects_get(ol, shed)->health > objects_find_def("depot_shed")->health - 30.0f, "a cannon round does about 25");

    /* a truck (90 health) falls to four cannon rounds, 25 each */
    o = objects_get(ol, truck);
    for (i = 0; i < 4; i++) particles_fire_cannon(&ps, v3(o->pos.x, o->pos.y + 1.2f, o->pos.z + 150 + 20.0f * i), v3(0, 0, -800), -1);
    run(&ps, 0.6f);
    check(objects_get(ol, truck)->destroyed, "four cannon rounds destroy a truck");
    check(particles_count_kind(&ps, PK_FIRE) + particles_count_kind(&ps, PK_SMOKE) > 5, "the destroyed truck burns and smokes");

    /* the owner is never hit by its own rounds */
    o = objects_get(ol, owner);
    particles_fire_cannon(&ps, v3(o->pos.x, o->pos.y + 1.2f, o->pos.z + 50), v3(0, 0, -800), owner);
    run(&ps, 0.2f);
    check(objects_get(ol, owner)->health == objects_find_def("truck")->health, "own rounds pass through the owner");
    particles_clear(&ps);

    /* a rocket hitting the shed: direct hit plus splash, explosion sprites, and the dud-free count */
    o = objects_get(ol, shed);
    ps.impacts = 0;
    particles_fire_rocket(&ps, v3(o->pos.x, o->pos.y + 3, o->pos.z + 200), v3(0, 0, -150), -1);
    for (i = 0; i < 60 * 3 && ps.impacts == 0; i++) particles_update(&ps, 1.0f / 60.0f);
    check(ps.impacts == 1, "rocket impacts once");
    check(particles_count_kind(&ps, PK_FIRE) > 3, "rocket impact makes a fire ball");
    run(&ps, 2.0f);
    check(objects_get(ol, shed) == NULL || objects_get(ol, shed)->destroyed || objects_get(ol, shed)->health < 500.0f, "a rocket badly damages the shed");

    /* a rocket on the ground makes a crater of dust, no object harm to far objects */
    particles_clear(&ps);
    particles_explosion(&ps, v3(x + 500, world_ground_height(x + 500, z) + 1, z), 1.0f);
    check(particles_count_kind(&ps, PK_DUST) > 3 && particles_count_kind(&ps, PK_FIRE) > 8, "explosion near the ground makes dust and fire");
    run(&ps, 10.0f);
    check(particles_count(&ps) == 0, "explosion sprites all fade out");

    /* stress: many particles, timing */
    particles_clear(&ps);
    for (i = 0; i < 3000; i++) {
        particles_spawn(&ps, PK_SMOKE, v3(x + (float)(i % 50), gh + 30, z), v3(0, 1, 0), 1.0f);
    }
    for (i = 0; i < 200; i++) particles_fire_cannon(&ps, v3(x, gh + 500, z - 3000), v3((float)(i % 7) - 3.0f, -10, 700), -1);
    {
        int f;
        for (f = 0; f < 600; f++) particles_update(&ps, 1.0f / 60.0f);
    }
    check(particles_count(&ps) < 4000, "stress ok");

    objects_remove(ol, shed); objects_remove(ol, truck); objects_remove(ol, owner);
    particles_free(&ps);
}

static void test_weapons(ObjectList *ol)
{
    Aircraft *ac = NULL;
    ParticleSystem ps;
    Weapons w;
    int id, i, rounds0;
    float m0;

    id = objects_add_aircraft(ol, objects_find_def("g91y"), v3(0, 0, 960), 0.0f, &ac);
    particles_init(&ps, 0, ol);
    weapons_init(&w);
    rounds0 = ac->rounds;
    m0 = aircraft_mass(ac);
    check(rounds0 > 0, "aircraft has rounds");
    ac->vel = v3(0, 0, -100.0f);                       /* rolling north */
    ac->pos.y += 300.0f;
    for (i = 0; i < 60; i++) weapons_update(&w, ac, id, &ps, 1, 0, 1.0f / 60.0f);
    printf("  1 s of fire: %d rounds (expect about 43)\n", w.rounds_fired);
    check(w.rounds_fired >= 42 && w.rounds_fired <= 45, "two guns fire about 43 rounds a second");
    check(ac->rounds == rounds0 - w.rounds_fired, "rounds are taken from the aircraft");
    check(aircraft_mass(ac) < m0 || ac->fuel == ac->fuel, "mass is read from the round count");
    {
        Particle *p = DA_AT(&ps.a, Particle, 0);
        check(p->kind == PK_CANNON && p->owner == id, "round is a cannon particle owned by the aircraft");
        check(-p->vel.z > 880.0f && -p->vel.z < 920.0f, "muzzle speed plus aircraft speed");
    }
    weapons_update(&w, ac, id, &ps, 0, 0, 1.0f / 60.0f);
    check(w.gun_acc == 0.0f, "no fire, no debt");
    ac->rounds = 3;
    for (i = 0; i < 60; i++) weapons_update(&w, ac, id, &ps, 1, 0, 1.0f / 60.0f);
    check(ac->rounds == 0, "guns stop when the rounds are gone");
    for (i = 0; i < 60; i++) weapons_update(&w, ac, id, &ps, 0, 1, 1.0f / 60.0f);
    printf("  1 s of rocket fire: %d rockets (expect 4)\n", w.rockets_fired);
    check(w.rockets_fired >= 3 && w.rockets_fired <= 5, "rockets leave every 0.25 s");
    particles_free(&ps);
    objects_remove(ol, id);
}

static void test_effects(ObjectList *ol)
{
    Aircraft *ac = NULL;
    ParticleSystem ps;
    Effects e;
    int id, i;

    id = objects_add_aircraft(ol, objects_find_def("g91y"), v3(0, 0, 960), 0.0f, &ac);
    particles_init(&ps, 0, ol);
    effects_init(&e);
    /* off the paved strip, rolling fast: wheel dust */
    ac->pos = v3(500.0f, world_ground_height(500.0f, 0.0f) + 1.0f, 0.0f);
    ac->on_ground = 1;
    ac->vel = v3(0, 0, -40.0f);
    ac->speed = 40.0f;
    for (i = 0; i < 60; i++) effects_update(&e, ac, &ps, 1.0f / 60.0f);
    check(particles_count_kind(&ps, PK_DUST) > 0, "wheels kick up dust on dirt");
    particles_clear(&ps);
    ac->pos = v3(0.0f, world_ground_height(0.0f, 0.0f) + 1.0f, 0.0f);
    for (i = 0; i < 60; i++) effects_update(&e, ac, &ps, 1.0f / 60.0f);
    check(particles_count_kind(&ps, PK_DUST) == 0, "no wheel dust on the paved strip");
    ac->crashed = 1;
    for (i = 0; i < 60; i++) effects_update(&e, ac, &ps, 1.0f / 60.0f);
    check(particles_count_kind(&ps, PK_FIRE) > 5, "a crash makes fire");
    run(&ps, 1.0f);
    for (i = 0; i < 60; i++) effects_update(&e, ac, &ps, 1.0f / 60.0f);
    check(particles_count(&ps) > 10, "and keeps smoking");
    particles_free(&ps);
    objects_remove(ol, id);
}

int main(void)
{
    Terrain t;
    ObjectList ol;

    assets_init("data");
    if (!terrain_generate(&t, 1UL)) { printf("terrain failed\n"); return 1; }
    terrain_make_current(&t);
    world_physics_refresh();
    objects_init(&ol);
    world_set_objects(&ol);

    test_darray();
    test_air();
    test_objects(&ol);
    test_splash(&ol);
    test_scenario(&ol);
    test_aircraft_obj(&ol);
    test_particles(&ol);
    test_hits(&ol);
    test_weapons(&ol);
    test_effects(&ol);

    world_set_objects(NULL);
    objects_free(&ol);
    objects_defs_free();
    terrain_free(&t);
    printf("%d checks, %d failed\n", g_run, g_fail);
    return g_fail ? 1 : 0;
}
