#include "world.h"
#include "terrain.h"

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
    (void)p;
    return 0;   /* step 3: test against building / vehicle volumes */
}
