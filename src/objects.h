/* objects.h - the list of everything that stands, drives or flies in the world: the
 * player's aircraft, vehicles, airstrips and buildings.
 *
 * Types are data: an ObjectDef (objects.c) names a model (an OBJ under data/, or a
 * built-in builder), a collision box and some numbers. Objects are placed from
 * data/scenario.txt, one line each:
 *     object <def name> <x> <z> <heading degrees> [speed m/s]
 * x, z are world metres (0,0 = middle of the map, -z = north), heading 0 = north, 90 = east.
 * The list is a growable array; objects are addressed by id (stable), never by pointer. */
#ifndef OBJECTS_H
#define OBJECTS_H

#include "vmath.h"
#include "mesh.h"
#include "flight.h"
#include "darray.h"

struct ParticleSystem;

typedef enum ObjType {
    OBJ_AIRCRAFT,
    OBJ_VEHICLE,
    OBJ_AIRSTRIP,
    OBJ_BUILDING,
    OBJ_TYPES
} ObjType;

typedef struct ObjectDef {
    const char *name;                /* used in the scenario file */
    ObjType type;
    const char *model_file;          /* OBJ under data/, or NULL */
    void (*build)(Mesh *m);          /* built-in model when there is no file, or NULL */
    float hx, hy, hz;                /* collision box: half width, height above the origin, half length; 0 = not solid */
    float health;                    /* damage it takes to destroy it */
    float speed;                     /* default driving speed (vehicles), m/s */
    float draw_dist;                 /* not drawn beyond this distance, m */
    float fire;                      /* size of the fire / smoke when destroyed (1 = a truck) */
    const AircraftDef *ac_def;       /* OBJ_AIRCRAFT: the flight data */
    Mesh  mesh;                      /* filled by objects_defs_load() */
    int   loaded;
} ObjectDef;

typedef struct Object {
    int   id;                        /* unique, never reused */
    ObjType type;
    const ObjectDef *def;
    Vec3  pos, vel;
    Vec3  fwd, up, right;            /* orthonormal, right = fwd x up */
    float heading;                   /* radians, 0 = -z, ground objects */
    float speed;                     /* m/s along the heading (vehicles) */
    float health;
    int   destroyed;                 /* a wreck: squashed, burning for a while, still solid but lower */
    float burn;                      /* seconds the wreck still smokes */
    float emit;                      /* particle emission accumulator */
    Aircraft *ac;                    /* OBJ_AIRCRAFT: owned by the list */
} Object;

typedef struct ObjectList {
    DArray a;                        /* of Object */
    int next_id;
} ObjectList;

/* Definitions: call objects_defs_load() after assets_init(); missing model files are reported
 * and those objects are simply not drawn. */
const ObjectDef *objects_find_def(const char *name);
int   objects_defs_load(void);
void  objects_defs_free(void);

void  objects_init(ObjectList *l);
void  objects_free(ObjectList *l);          /* also frees the aircraft it owns */
int   objects_count(const ObjectList *l);
Object *objects_at(ObjectList *l, int index);
Object *objects_get(ObjectList *l, int id);        /* NULL if the id is gone; valid until the next add/remove */

/* Ground objects are put on the terrain. Returns the id, or -1 (list full, bad def). */
int   objects_add(ObjectList *l, const ObjectDef *def, Vec3 pos, float heading, float speed);
/* A flying object: the list allocates the Aircraft and starts it with aircraft_init(). */
int   objects_add_aircraft(ObjectList *l, const ObjectDef *def, Vec3 pos, float heading, Aircraft **out);
void  objects_remove(ObjectList *l, int id);
/* Removes everything except flying objects (to reload a scenario). */
void  objects_clear_ground(ObjectList *l);
/* Reads the scenario file (see above); returns how many objects were placed, -1 if it is missing. */
int   objects_load_scenario(ObjectList *l, const char *file);

/* Copies position and attitude of every flying object from its Aircraft (call after aircraft_step). */
void  objects_sync_aircraft(ObjectList *l);
/* Vehicles drive, wrecks smoke. ps may be NULL. */
void  objects_update(ObjectList *l, struct ParticleSystem *ps, float dt);

/* Damage. Returns 1 if the object was destroyed by it. */
int   objects_damage(ObjectList *l, struct ParticleSystem *ps, int id, float amount);
/* Blast: every solid object within 'radius' of c takes damage falling off with distance. */
void  objects_splash(ObjectList *l, struct ParticleSystem *ps, Vec3 c, float radius, float damage);

/* Collision tests against the solid objects (aircraft are not solid yet). */
int   objects_point_solid(const ObjectList *l, Vec3 p);
/* First hit of a->b: t = 0..1, id of the object, n = outward face normal. Objects with id 'ignore' are skipped. */
int   objects_segment_hit(const ObjectList *l, Vec3 a, Vec3 b, int ignore, float *t, int *id, Vec3 *n);

/* OpenGL: draws the buildings, vehicles, wrecks and airstrips (flying objects are drawn by the caller).
 * Returns the triangle count. */
int   objects_draw(const ObjectList *l, Vec3 eye);

#endif
