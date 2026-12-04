/* models.h - procedural low-poly models, runway and chunked desert terrain.
 * Aircraft, vehicle and building models are OBJ files (see objload.h); only the
 * runway and the terrain are generated here. */
#ifndef MODELS_H
#define MODELS_H

#include "mesh.h"

#define TERRAIN_CHUNKS_SIDE 8
#define TERRAIN_NCHUNKS     (TERRAIN_CHUNKS_SIDE * TERRAIN_CHUNKS_SIDE)

typedef struct Terrain {
    Mesh  chunk[TERRAIN_NCHUNKS];
    float cx[TERRAIN_NCHUNKS];     /* chunk centre (x, z) */
    float cz[TERRAIN_NCHUNKS];
    float radius;                  /* bounding sphere radius of a chunk */
    int   total_tris;
} Terrain;

void  model_build_runway(Mesh *m);     /* 2 km runway along Z at x = 0, y ~ 0 */

float terrain_height(float x, float z);
void  terrain_build(Terrain *t);
void  terrain_free(Terrain *t);
/* Draw the chunks that can be visible; returns triangles submitted. */
int   terrain_draw(const Terrain *t, Vec3 eye, Vec3 fwd, float max_dist);

#endif
