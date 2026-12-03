/* world.h - what the physics asks the world. Terrain today; step 3 adds
 * buildings/vehicles behind world_point_solid() without touching flight code. */
#ifndef WORLD_H
#define WORLD_H

#include "vmath.h"

/* Ground height (terrain, runway) at x,z in metres. */
float world_ground_height(float x, float z);
/* Terrain surface normal (unit, y > 0). */
Vec3  world_ground_normal(float x, float z);
/* Non-zero if the point is inside a solid object (building, vehicle...).
 * Always 0 until objects exist. */
int   world_point_solid(Vec3 p);

#endif
