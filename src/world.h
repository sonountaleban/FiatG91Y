/* world.h - what the physics asks the world: terrain, objects, air, map limits.
 * Flight code, particles and weapons all go through here, so a new kind of object only
 * has to be known to the object list. */
#ifndef WORLD_H
#define WORLD_H

#include "vmath.h"

#define WORLD_G 9.81f                       /* gravity, m/s^2 (the same value flight.c uses) */

struct ObjectList;

typedef struct WorldHit {
    int   kind;          /* WORLD_HIT_NONE / TERRAIN / OBJECT */
    Vec3  point;         /* where the segment ended */
    Vec3  normal;        /* surface normal at the hit (unit) */
    int   object;        /* id of the object hit (kind == OBJECT), else -1 */
    float t;             /* 0..1 along the segment */
} WorldHit;

#define WORLD_HIT_NONE    0
#define WORLD_HIT_TERRAIN 1
#define WORLD_HIT_OBJECT  2

/* The object list the world looks at (may be NULL: terrain only). */
void  world_set_objects(struct ObjectList *list);

/* Ground height (terrain) at x,z in metres. */
float world_ground_height(float x, float z);
/* Terrain surface normal (unit, y > 0). */
Vec3  world_ground_normal(float x, float z);
/* Non-zero if the point is inside a solid object (building, vehicle...). */
int   world_point_solid(Vec3 p);
/* First hit of the segment a->b with the terrain or a solid object; objects with id
 * 'ignore' are skipped. Returns 1 and fills *hit, or 0 if the way is free. */
int   world_segment_hit(Vec3 a, Vec3 b, int ignore, WorldHit *hit);

/* Map limits: half the side of the square map, in metres. */
float world_extent(void);
int   world_inside_map(float x, float z);

/* Air at an altitude (metres above sea level): density kg/m^3 and temperature K. Table based
 * (cheap enough for thousands of particles); call world_physics_refresh() after atmos_set(). */
void  world_air(float alt, float *rho, float *temp_k);
void  world_physics_refresh(void);
/* Wind at a point, m/s (no wind yet; particles already use it). */
Vec3  world_wind(Vec3 p);

#endif
