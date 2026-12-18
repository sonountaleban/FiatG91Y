/* objects.c - the object list: everything that stands, drives or flies in the world.
 *
 * Three layers live here:
 *  1. DEFINITIONS (g_defs): one ObjectDef per kind of object. This is the "data" the brief asks for:
 *     a truck, a shed or an aircraft differ only by a row in a table (model, collision box, health...).
 *  2. THE LIST: a DArray of Object, plus add / remove / find by id and the scenario file reader.
 *  3. BEHAVIOUR: vehicles driving, wrecks burning, damage, blast splash, collision tests and drawing.
 *
 * Collision shape: every solid object is an oriented box (half sizes hx, hz on the ground plane,
 * height hy above the origin) in the object's own frame. Boxes are cheap to test, accurate enough
 * for a truck or a shed, and a ray or point is tested by first converting it into that frame. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "objects.h"
#include "particles.h"
#include "world.h"
#include "terrain.h"
#include "models.h"
#include "objload.h"
#include "assets.h"

#ifndef TERRAIN_NO_GL
#include "glh.h"
#endif

#define WRECK_SQUASH 0.35f              /* a destroyed object is this much of its height: the same factor scales
                                         * the drawn model AND the collision box, so what you see is what you hit */
#define DEG2RAD_O    0.01745329f        /* the scenario file uses degrees, the code uses radians */

/* ------------------------------------------------------------------ */
/* definitions: add new object types here (and their OBJ under data/objects)                         */

/* One row per object type. To add a new one: drop its OBJ/MTL into data/objects/, add a row, and
 * use its name in data/scenario.txt. Column notes:
 *  - hx, hy, hz: collision box (half width, height above the origin, half length), metres.
 *    0 means "not solid": the runway is flat, you drive and land on it instead of hitting it.
 *  - health: damage needed to destroy it (a cannon round does 25, a rocket 300 + splash).
 *  - speed: default driving speed of a vehicle; the scenario can override it per object.
 *  - draw: distance beyond which it is not drawn (the runway is always drawn: it is huge and flat).
 *  - fire: how big its smoke and fire are once destroyed (1 = a truck, 4 = a fuel tank).
 *  - the player's aircraft has no model here: main.c draws it (gear, chute, afterburner).
 * The trailing { 0, 0, NULL... }, 0 initialises the Mesh and the 'loaded' flag; they are filled
 * in by objects_defs_load(). */
static ObjectDef g_defs[] = {
    /* name          type          model file                  builder             hx    hy    hz   health speed draw   fire  aircraft */
    { "g91y",        OBJ_AIRCRAFT, NULL,                       NULL,               0.0f, 0.0f, 0.0f,   1.0f, 0.0f, 0.0f, 1.0f, &DEF_G91Y, { 0, 0, NULL, NULL, NULL, NULL }, 0 },
    { "runway",      OBJ_AIRSTRIP, NULL,                       model_build_runway, 0.0f, 0.0f, 0.0f,   1.0f, 0.0f, 60000.0f, 0.0f, NULL, { 0, 0, NULL, NULL, NULL, NULL }, 0 },
    { "depot_shed",  OBJ_BUILDING, "objects/depot_shed.obj",   NULL,               7.5f, 7.5f, 15.5f, 700.0f, 0.0f, 30000.0f, 3.0f, NULL, { 0, 0, NULL, NULL, NULL, NULL }, 0 },
    { "fuel_tank",   OBJ_BUILDING, "objects/fuel_tank.obj",    NULL,               6.2f, 8.0f, 6.2f,  400.0f, 0.0f, 30000.0f, 4.0f, NULL, { 0, 0, NULL, NULL, NULL, NULL }, 0 },
    { "truck",       OBJ_VEHICLE,  "objects/truck.obj",        NULL,               1.4f, 3.2f, 3.6f,   90.0f, 8.0f,  9000.0f, 1.0f, NULL, { 0, 0, NULL, NULL, NULL, NULL }, 0 }
};

#define NDEFS ((int)(sizeof(g_defs) / sizeof(g_defs[0])))

/* Looks a type up by the name used in the scenario file. NULL if there is no such type. */
const ObjectDef *objects_find_def(const char *name)
{
    int i;
    for (i = 0; i < NDEFS; i++)
        if (!strcmp(g_defs[i].name, name))
            return &g_defs[i];
    return NULL;
}

/* Loads every model once, at start-up (needs assets_init() first and, for the OpenGL build,
 * nothing else: meshes are plain arrays, drawn later). A model that is missing is NOT fatal:
 * the objects of that type simply stay invisible (but still collide), and a message tells the
 * user which file to supply. Returns 1 if everything loaded. */
int objects_defs_load(void)
{
    int i, ok = 1;
    for (i = 0; i < NDEFS; i++) {
        ObjectDef *d = &g_defs[i];
        if (d->loaded)
            continue;
        mesh_init(&d->mesh);
        if (d->model_file) {
            if (obj_load(d->model_file, 1.0f, &d->mesh, NULL)) d->loaded = 1;
            else { printf("Object model '%s' not found (object '%s' will not be drawn)\n", d->model_file, d->name); ok = 0; }
        } else if (d->build) {
            d->build(&d->mesh);
            d->loaded = 1;
        } else {
            d->loaded = 1;                     /* nothing to draw (the player's aircraft is drawn by the caller) */
        }
    }
    return ok;
}

/* Frees the meshes (the table itself is static). Safe to call twice. */
void objects_defs_free(void)
{
    int i;
    for (i = 0; i < NDEFS; i++) {
        mesh_free(&g_defs[i].mesh);
        g_defs[i].loaded = 0;
    }
}

/* ------------------------------------------------------------------ */
/* the list                                                            */

/* The list starts empty. max = 0: no limit (a scenario has hundreds of objects at most).
 * Ids start at 1, grow with every object added, and are NEVER reused, so an id kept by a
 * projectile or a mission goal cannot accidentally point at a different object later. */
void objects_init(ObjectList *l)
{
    da_init(&l->a, (int)sizeof(Object), 0);
    l->next_id = 1;
}

/* Frees the list and the Aircraft structs it owns (aircraft are malloc'd one by one, see
 * objects_add_aircraft). */
void objects_free(ObjectList *l)
{
    int i;
    for (i = 0; i < l->a.n; i++)
        free(DA_AT(&l->a, Object, i)->ac);
    da_free(&l->a);
    l->next_id = 1;
}

int objects_count(const ObjectList *l) { return l->a.n; }

/* The object at array position 0..count-1, for loops over the whole list (positions change when
 * objects are removed, so use the id to remember an object). NULL if out of range. */
Object *objects_at(ObjectList *l, int index)
{
    return (index >= 0 && index < l->a.n) ? DA_AT(&l->a, Object, index) : NULL;
}

/* Finds an object by id (linear search: the list is short and lookups are rare compared with
 * the per-frame loops). The returned pointer is valid only until the next add or remove, because
 * the array can move: use it immediately and do not store it. NULL if the id is gone. */
Object *objects_get(ObjectList *l, int id)
{
    int i;
    for (i = 0; i < l->a.n; i++)
        if (DA_AT(&l->a, Object, i)->id == id)
            return DA_AT(&l->a, Object, i);
    return NULL;
}

/* Base height under a footprint: the highest of the centre and the four corners.
 * A building on a slope must not float in the air at its high side, so it is put on the
 * highest point and sinks slightly into the ground on the low side (the model has a plain
 * bottom, so the "foundation" hides there). Vehicles instead follow the ground exactly. */
static float footprint_height(const Object *o)
{
    float hx = o->def->hx, hz = o->def->hz, best, h;
    Vec3 c[4];
    int i;
    c[0] = v3_add(v3_scale(o->right, hx), v3_scale(o->fwd, hz));
    c[1] = v3_add(v3_scale(o->right, -hx), v3_scale(o->fwd, hz));
    c[2] = v3_add(v3_scale(o->right, hx), v3_scale(o->fwd, -hz));
    c[3] = v3_add(v3_scale(o->right, -hx), v3_scale(o->fwd, -hz));
    best = world_ground_height(o->pos.x, o->pos.z);
    for (i = 0; i < 4; i++) {
        h = world_ground_height(o->pos.x + c[i].x, o->pos.z + c[i].z);
        if (h > best) best = h;
    }
    return best;
}

/* Attitude of a ground object from its heading. Buildings stay upright (up = +Y). A vehicle
 * leans with the terrain: its up is the ground normal, and its forward direction is the heading
 * direction with the part along the normal removed, so it points up or down a slope correctly.
 * Basis convention (same as the aircraft): fwd = up x right  =>  right = fwd x up. */
static void orient_ground(Object *o)
{
    /* heading 0 = north = -Z, 90 degrees = east = +X */
    Vec3 f = v3(m_sin(o->heading), 0.0f, -m_cos(o->heading)), n = v3(0.0f, 1.0f, 0.0f);
    if (o->type == OBJ_VEHICLE)
        n = world_ground_normal(o->pos.x, o->pos.z);
    f = v3_norm(v3_sub(f, v3_scale(n, v3_dot(f, n))));
    o->up = n;
    o->fwd = f;
    o->right = v3_cross(f, n);
}

/* Adds a ground object (vehicle, airstrip, building) at x,z; pos.y is ignored because the object
 * is put on the terrain. Returns its id, or -1 if the def is wrong or memory ran out.
 * Aircraft go through objects_add_aircraft(): they need an Aircraft struct. */
int objects_add(ObjectList *l, const ObjectDef *def, Vec3 pos, float heading, float speed)
{
    Object *o;
    if (!def || def->type == OBJ_AIRCRAFT)
        return -1;
    o = (Object *)da_push(&l->a);                   /* zero-filled: vel, destroyed, burn, emit all start at 0 */
    if (!o)
        return -1;
    o->id = l->next_id++;
    o->type = def->type;
    o->def = def;
    o->pos = pos;
    o->heading = heading;
    o->speed = speed;
    o->health = def->health;
    o->ac = NULL;
    orient_ground(o);
    if (o->type == OBJ_VEHICLE) o->pos.y = world_ground_height(pos.x, pos.z);
    else if (o->type == OBJ_BUILDING) o->pos.y = footprint_height(o);
    else o->pos.y = world_ground_height(pos.x, pos.z);
    return o->id;
}

/* Adds a flying object. The Aircraft struct (about a kilobyte of flight state) is allocated
 * separately and OWNED by the list: the list array moves when it grows, but the Aircraft does
 * not, so main.c can keep a plain 'Aircraft *' for the player across the whole game. *out
 * receives that pointer. The Object only mirrors the pose (see objects_sync_aircraft). */
int objects_add_aircraft(ObjectList *l, const ObjectDef *def, Vec3 pos, float heading, Aircraft **out)
{
    Object *o;
    Aircraft *ac;
    if (!def || def->type != OBJ_AIRCRAFT || !def->ac_def)
        return -1;
    ac = (Aircraft *)malloc(sizeof(Aircraft));
    if (!ac)
        return -1;
    aircraft_init(ac, def->ac_def, pos, heading);
    o = (Object *)da_push(&l->a);
    if (!o) {
        free(ac);
        return -1;
    }
    o->id = l->next_id++;
    o->type = OBJ_AIRCRAFT;
    o->def = def;
    o->ac = ac;
    o->health = def->health;
    o->heading = heading;
    if (out) *out = ac;
    objects_sync_aircraft(l);
    return o->id;
}

/* Removes by id. Order is not kept (swap-remove): nobody relies on the order of the list. */
void objects_remove(ObjectList *l, int id)
{
    int i;
    for (i = 0; i < l->a.n; i++) {
        Object *o = DA_AT(&l->a, Object, i);
        if (o->id == id) {
            free(o->ac);
            da_remove_swap(&l->a, i);
            return;
        }
    }
}

/* Used when a flight is restarted: scenery and vehicles are rebuilt from the scenario file
 * (the convoy goes back to its start), but the player's aircraft object stays. Walks backwards
 * so that swap-removing an element never skips one. */
void objects_clear_ground(ObjectList *l)
{
    int i;
    for (i = l->a.n - 1; i >= 0; i--)
        if (DA_AT(&l->a, Object, i)->type != OBJ_AIRCRAFT)
            da_remove_swap(&l->a, i);
}

/* Reads a text scenario: one "object <def> <x> <z> <heading> [speed]" per line, '#' starts a
 * comment line. Done by hand (line by line, sscanf per line) instead of one big fscanf so that a
 * typo is reported with its line number and the rest of the file still loads. The file comes
 * through assets_read(), so it is found the same way as models (data/, ../data/, ...). Returns
 * how many objects were placed, or -1 if the file does not exist (the caller then falls back to
 * a minimal scenario). */
int objects_load_scenario(ObjectList *l, const char *file)
{
    char *text, *p, *end, line[200], name[40];
    size_t size;
    const ObjectDef *d;
    float x, z, hd, sp;
    int n, placed = 0, ln = 0, got;

    text = assets_read(file, &size);
    if (!text)
        return -1;
    p = text;
    while (*p) {
        end = p;                                    /* find the end of this line */
        while (*end && *end != '\n') end++;
        n = (int)(end - p);
        if (n > (int)sizeof(line) - 1) n = (int)sizeof(line) - 1;
        memcpy(line, p, (size_t)n);
        line[n] = '\0';
        p = *end ? end + 1 : end;
        ln++;
        if (line[0] == '#' || line[0] == '\0' || line[0] == '\r')
            continue;
        sp = -1.0f;                                 /* -1 = no speed given: use the def's default */
        got = sscanf(line, " object %39s %f %f %f %f", name, &x, &z, &hd, &sp);
        if (got < 4) {
            if (strncmp(line, "object", 6) == 0)
                printf("%s:%d: expected: object <name> <x> <z> <heading> [speed]\n", file, ln);
            continue;
        }
        d = objects_find_def(name);
        if (!d || d->type == OBJ_AIRCRAFT) {
            printf("%s:%d: unknown object '%s'\n", file, ln, name);
            continue;
        }
        if (objects_add(l, d, v3(x, 0.0f, z), hd * DEG2RAD_O, sp >= 0.0f ? sp : d->speed) >= 0)
            placed++;
    }
    assets_free(text);
    return placed;
}

/* ------------------------------------------------------------------ */
/* update                                                              */

/* The aircraft is simulated by flight.c on its own Aircraft struct; this copies the result into
 * the Object so that everything else (collision, drawing code, the AI later) can treat the
 * aircraft like any other object. Call after aircraft_step(). */
void objects_sync_aircraft(ObjectList *l)
{
    int i;
    for (i = 0; i < l->a.n; i++) {
        Object *o = DA_AT(&l->a, Object, i);
        if (o->type == OBJ_AIRCRAFT && o->ac) {
            o->pos = o->ac->pos;
            o->vel = o->ac->vel;
            o->fwd = o->ac->fwd;
            o->up = o->ac->up;
            o->right = o->ac->right;
        }
    }
}

/* One fixed simulation step for everything except aircraft:
 *  - a wreck burns for o->burn seconds: it emits smoke (and, for the first part, fire) at a rate
 *    proportional to the 'fire' size of its type, so a fuel tank smokes much more than a truck;
 *  - a vehicle drives along its heading, follows the terrain, and stops if the way gets too steep
 *    (ground normal.y < 0.82, i.e. a slope above about 35 degrees) or the map ends.
 * ps may be NULL (then wrecks are silent: used by the tests). */
void objects_update(ObjectList *l, ParticleSystem *ps, float dt)
{
    int i, k, n;
    Vec3 c, v;
    float e;

    for (i = 0; i < l->a.n; i++) {
        Object *o = DA_AT(&l->a, Object, i);
        if (o->type == OBJ_AIRCRAFT)
            continue;
        if (o->destroyed) {
            if (o->burn > 0.0f) {
                o->burn -= dt;
                if (ps) {
                    /* emission accumulator: 6 puffs/s per unit of "fire"; the fractional part carries
                     * over to the next step, so the rate is right even at small dt */
                    o->emit += dt * 6.0f * o->def->fire;
                    n = (int)o->emit;
                    o->emit -= (float)n;
                    c = v3_add(o->pos, v3_scale(o->up, o->def->hy * WRECK_SQUASH));
                    for (k = 0; k < n; k++) {
                        e = (float)k;
                        v = v3(0.0f, 0.5f, 0.0f);
                        c.x += 0.2f * m_sin(e * 7.0f + o->burn);   /* tiny wobble so the puffs do not stack */
                        particles_spawn(ps, PK_SMOKE, c, v, 1.0f + 0.3f * o->def->fire);
                        /* flames only during the first part of the burn, and only on a third of the puffs */
                        if (o->burn > 15.0f && ((int)(o->burn * 10.0f) + k) % 3 == 0)
                            particles_spawn(ps, PK_FIRE, c, v, 0.7f + 0.2f * o->def->fire);
                    }
                }
            }
            continue;
        }
        if (o->type == OBJ_VEHICLE && o->speed != 0.0f) {
            /* candidate position one step ahead, along the heading on the ground plane */
            Vec3 np = v3_add(o->pos, v3_scale(v3(m_sin(o->heading), 0.0f, -m_cos(o->heading)), o->speed * dt));
            /* the +-2000 m checks make a convoy stop 2 km before the map edge, so it never
             * reaches the border itself */
            if (!world_inside_map(np.x, np.z) || !world_inside_map(np.x + 2000.0f, np.z + 2000.0f) ||
                !world_inside_map(np.x - 2000.0f, np.z - 2000.0f) ||
                world_ground_normal(np.x, np.z).y < 0.82f) {
                o->speed = 0.0f;                     /* too steep or the end of the map: stop */
            } else {
                o->pos.x = np.x;
                o->pos.z = np.z;
                o->pos.y = world_ground_height(np.x, np.z);
                orient_ground(o);
                o->vel = v3_scale(o->fwd, o->speed);
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* damage                                                              */

/* Applies damage to one object. Aircraft and airstrips cannot be damaged yet (the aircraft is not
 * a target until the AI step; the runway is just a painted surface). When health reaches 0 the
 * object becomes a WRECK: it stays in the list, still solid, drawn squashed to 35% of its height,
 * smoking and burning for 30 s plus 25 s per unit of 'fire'. Keeping a wreck instead of deleting
 * the object is cheaper than a second model, and the mission logic can still count it as
 * "destroyed". Returns 1 only on the hit that destroys it, so callers can score kills once. */
int objects_damage(ObjectList *l, ParticleSystem *ps, int id, float amount)
{
    Object *o = objects_get(l, id);
    Vec3 c;
    if (!o || o->destroyed || o->type == OBJ_AIRCRAFT || o->type == OBJ_AIRSTRIP)
        return 0;
    o->health -= amount;
    if (o->health > 0.0f)
        return 0;
    o->destroyed = 1;
    o->speed = 0.0f;
    o->vel = v3(0.0f, 0.0f, 0.0f);
    o->burn = 30.0f + 25.0f * o->def->fire;
    c = v3_add(o->pos, v3_scale(o->up, o->def->hy * 0.5f));      /* explosion at half height */
    if (ps)
        particles_explosion(ps, c, 0.6f + 0.35f * o->def->fire);
    return 1;
}

/* Current height of the collision box: a wreck is lower. */
static float box_height(const Object *o)
{
    return o->def->hy * (o->destroyed ? WRECK_SQUASH : 1.0f);
}

/* Blast damage (rocket warhead): every solid, not yet destroyed object whose BOX is within
 * 'radius' of the centre c takes damage that falls off linearly from the full value at the box
 * surface to 0 at the radius. Distance is measured to the nearest point of the box (found by
 * clamping the centre, converted into the object's frame, to the box) and not to the object's
 * origin, so a big shed is hurt by a blast next to its wall even if its middle is far away. */
void objects_splash(ObjectList *l, ParticleSystem *ps, Vec3 c, float radius, float damage)
{
    int i;
    for (i = 0; i < l->a.n; i++) {
        Object *o = DA_AT(&l->a, Object, i);
        Vec3 d, q;
        float d2, lx, ly, lz, dist;
        if (o->type == OBJ_AIRCRAFT || o->type == OBJ_AIRSTRIP || o->destroyed || o->def->hx <= 0.0f)
            continue;
        d = v3_sub(c, o->pos);
        lx = v3_dot(d, o->right); ly = v3_dot(d, o->up); lz = v3_dot(d, o->fwd);     /* blast centre in the object's frame */
        q = v3(m_clampf(lx, -o->def->hx, o->def->hx), m_clampf(ly, 0.0f, box_height(o)), m_clampf(lz, -o->def->hz, o->def->hz));
        d2 = (lx - q.x) * (lx - q.x) + (ly - q.y) * (ly - q.y) + (lz - q.z) * (lz - q.z);
        dist = m_sqrt(d2);
        if (dist < radius) {
            int id = o->id;                         /* objects_damage may not move the array, but keep it safe */
            objects_damage(l, ps, id, damage * (1.0f - dist / radius));
        }
    }
}

/* ------------------------------------------------------------------ */
/* collision                                                           */

/* Is the point inside any solid object? Convert it into each object's local frame (dot products
 * with right/up/fwd) and compare with the half sizes. The cheap horizontal distance test first
 * rejects almost every object without doing the dot products; the 50 m margin (2500 = 50^2)
 * keeps it safe whatever the object's heading. */
int objects_point_solid(const ObjectList *l, Vec3 p)
{
    int i;
    for (i = 0; i < l->a.n; i++) {
        const Object *o = DA_AT(&l->a, Object, i);
        Vec3 d;
        float lx, ly, lz;
        if (o->type == OBJ_AIRCRAFT || o->type == OBJ_AIRSTRIP || o->def->hx <= 0.0f)
            continue;
        d = v3_sub(p, o->pos);
        if (d.x * d.x + d.z * d.z > 2500.0f + (o->def->hx + o->def->hz) * (o->def->hx + o->def->hz))
            continue;                               /* far away: cheap reject */
        lx = v3_dot(d, o->right); ly = v3_dot(d, o->up); lz = v3_dot(d, o->fwd);
        if (m_fabs(lx) <= o->def->hx && ly >= 0.0f && ly <= box_height(o) && m_fabs(lz) <= o->def->hz)
            return 1;
    }
    return 0;
}

/* Segment a->b against one oriented box, "slab" method: in the box frame the box is three pairs
 * of parallel planes; for each axis find the parameter t where the segment enters and leaves that
 * pair of planes. The segment is inside the box between the LATEST entry (t0) and the EARLIEST exit
 * (t1); if t0 > t1 the slabs do not overlap and it misses. The axis that gave the latest entry is the
 * face that was hit, which gives the outward normal (needed for impact effects: dust and fire fly
 * out of the face, not into the object). Writes the entry parameter 0..1 and the normal. */
static int seg_box(const Object *o, Vec3 a, Vec3 b, float *tout, Vec3 *nout)
{
    Vec3 da = v3_sub(a, o->pos), db = v3_sub(b, o->pos), axis[3], nn;
    float la[3], lb[3], lo[3], hi[3], t0 = 0.0f, t1 = 1.0f, d, t_a, t_b, tmp;
    int i, face = -1, sign = 1;

    axis[0] = o->right; axis[1] = o->up; axis[2] = o->fwd;
    la[0] = v3_dot(da, o->right); la[1] = v3_dot(da, o->up); la[2] = v3_dot(da, o->fwd);
    lb[0] = v3_dot(db, o->right); lb[1] = v3_dot(db, o->up); lb[2] = v3_dot(db, o->fwd);
    lo[0] = -o->def->hx; hi[0] = o->def->hx;
    lo[1] = 0.0f;        hi[1] = box_height(o);
    lo[2] = -o->def->hz; hi[2] = o->def->hz;
    for (i = 0; i < 3; i++) {
        d = lb[i] - la[i];
        if (m_fabs(d) < 1e-6f) {
            /* segment parallel to this pair of planes: it either stays between them or misses */
            if (la[i] < lo[i] || la[i] > hi[i]) return 0;
            continue;
        }
        t_a = (lo[i] - la[i]) / d;
        t_b = (hi[i] - la[i]) / d;
        if (t_a > t_b) { tmp = t_a; t_a = t_b; t_b = tmp; }
        if (t_a > t0) { t0 = t_a; face = i; sign = (d > 0.0f) ? -1 : 1; }
        if (t_b < t1) t1 = t_b;
        if (t0 > t1) return 0;
    }
    *tout = t0;
    if (face < 0) nn = o->up;                       /* started inside the box */
    else nn = v3_scale(axis[face], (float)sign);
    *nout = nn;
    return 1;
}

/* Nearest hit of a->b among all solid objects (skipping 'ignore', so a shooter cannot hit itself).
 * *t = 0..1 along the segment, *id = the object, *n = outward face normal. */
int objects_segment_hit(const ObjectList *l, Vec3 a, Vec3 b, int ignore, float *t, int *id, Vec3 *n)
{
    int i, found = 0;
    float best = 2.0f, tt;
    Vec3 nn;
    for (i = 0; i < l->a.n; i++) {
        const Object *o = DA_AT(&l->a, Object, i);
        if (o->id == ignore || o->type == OBJ_AIRCRAFT || o->type == OBJ_AIRSTRIP || o->def->hx <= 0.0f)
            continue;
        if (seg_box(o, a, b, &tt, &nn) && tt < best) {
            best = tt;
            *id = o->id;
            *n = nn;
            found = 1;
        }
    }
    if (found) *t = best;
    return found;
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */

#ifndef TERRAIN_NO_GL
/* Draws the scenery and vehicles (not aircraft: main.c draws the player's, with gear and chute).
 * Each object is drawn by loading its pose as a model matrix: columns right, up, -fwd, position
 * (the model's nose / front is -Z, like the aircraft). Objects farther than their draw distance
 * (horizontal, cheap) are skipped. Returns the triangle count for the HUD statistics. */
int objects_draw(const ObjectList *l, Vec3 eye)
{
    int i, tris = 0;
    float m[16], dx, dz, d2;

    for (i = 0; i < l->a.n; i++) {
        const Object *o = DA_AT(&l->a, Object, i);
        const ObjectDef *d = o->def;
        if (o->type == OBJ_AIRCRAFT || d->mesh.ntri <= 0)
            continue;
        dx = o->pos.x - eye.x;
        dz = o->pos.z - eye.z;
        d2 = dx * dx + dz * dz;
        if (o->type != OBJ_AIRSTRIP && d2 > d->draw_dist * d->draw_dist)
            continue;
        m[0] = o->right.x; m[1] = o->right.y; m[2] = o->right.z; m[3] = 0.0f;
        m[4] = o->up.x;    m[5] = o->up.y;    m[6] = o->up.z;    m[7] = 0.0f;
        m[8] = -o->fwd.x;  m[9] = -o->fwd.y;  m[10] = -o->fwd.z; m[11] = 0.0f;
        m[12] = o->pos.x;  m[13] = o->pos.y;  m[14] = o->pos.z;  m[15] = 1.0f;
        glPushMatrix();
        glMultMatrixf(m);
        if (o->type == OBJ_AIRSTRIP) {
            /* the runway lies exactly on the terrain: pull it slightly towards the camera in the
             * depth buffer so it does not flicker against the ground (z-fighting) */
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(-2.0f, -2.0f);
            mesh_draw(&d->mesh);
            glDisable(GL_POLYGON_OFFSET_FILL);
        } else {
            if (o->destroyed) {
                /* wreck: squash the model vertically; GL_NORMALIZE keeps the lighting correct,
                 * because the scale would otherwise change the length of the normals */
                glEnable(GL_NORMALIZE);
                glScalef(1.0f, WRECK_SQUASH, 1.0f);
            }
            mesh_draw(&d->mesh);
            if (o->destroyed)
                glDisable(GL_NORMALIZE);
        }
        glPopMatrix();
        tris += d->mesh.ntri;
    }
    return tris;
}
#endif
