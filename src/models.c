#include "models.h"

typedef unsigned char U8;

/* ------------------------------------------------------------------ */


/* ------------------------------------------------------------------ */
/* runway: flat quads just above the terrain (draw with polygon offset) */

static void flat_quad(Mesh *m, float x0, float z0, float x1, float z1, float y, const U8 *col)
{
    mesh_quad(m, v3(x0, y, z0), v3(x0, y, z1), v3(x1, y, z1), v3(x1, y, z0), col);
}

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
