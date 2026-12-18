/* models.c - models that are built by code instead of loaded from an OBJ file.
 * Only the runway: it is just flat rectangles, so generating it is shorter than a file and its
 * dimensions are easy to change here. (The terrain is in terrain.c; aircraft, vehicles and buildings
 * are OBJ files.) The objects module uses model_build_runway as the "builder" of the 'runway' object. */
#include "models.h"

typedef unsigned char U8;

/* ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ */
/* runway: flat quads just above the terrain (draw with polygon offset) */

/* A horizontal rectangle at height y, from corner (x0, z0) to (x1, z1), facing up. The corner order
 * gives a counter-clockwise winding seen from above, so it is visible from above and culled from below. */
static void flat_quad(Mesh *m, float x0, float z0, float x1, float z1, float y, const U8 *col)
{
    mesh_quad(m, v3(x0, y, z0), v3(x0, y, z1), v3(x1, y, z1), v3(x1, y, z0), col);
}

/* The runway: dark asphalt 44 m x 2100 m centred on the origin and running along Z, with white
 * paint on top: two edge lines, centre dashes (30 m painted, 30 m gap) and two sets of 8 threshold
 * bars at the ends. The paint is 2 cm above the asphalt (0.12 against 0.10 m) and the whole thing about
 * 10 cm above the terrain, which is flat (height 0) around the airfield; objects_draw() adds a polygon
 * offset so the layers do not flicker against each other or the ground (z-fighting). */
void model_build_runway(Mesh *m)
{
    static const U8 ASPHALT[3] = {  66,  66,  70 };
    static const U8 PAINT[3]   = { 220, 220, 214 };
    float z;
    int i;

    flat_quad(m, -22.0f, -1050.0f, 22.0f, 1050.0f, 0.10f, ASPHALT);
    flat_quad(m, -20.6f, -1040.0f, -19.8f, 1040.0f, 0.12f, PAINT);       /* edge lines */
    flat_quad(m,  19.8f, -1040.0f,  20.6f, 1040.0f, 0.12f, PAINT);
    for (z = -1000.0f; z < 1000.0f; z += 60.0f)                          /* centre dashes */
        flat_quad(m, -0.5f, z, 0.5f, z + 30.0f, 0.12f, PAINT);
    for (i = 0; i < 8; i++) {                                            /* threshold bars */
        float x = -16.0f + (float)i * 4.0f;
        flat_quad(m, x, 1010.0f, x + 1.8f, 1030.0f, 0.12f, PAINT);
        flat_quad(m, x, -1030.0f, x + 1.8f, -1010.0f, 0.12f, PAINT);
    }
}
