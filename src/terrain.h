/* terrain.h - heightmap terrain: seeded generator, load/save, quadtree LOD drawing.
 *
 * The map is 4096 x 4096 samples, 100 m apart (409.6 km square), 16-bit heights
 * scaled to 0 .. TERRAIN_MAX_H metres. World x,z = (sample - 2048) * 100, so the
 * airfield (runway along Z at x = 0) is in the middle of the map. Outside the map
 * the edge height is continued.
 *
 * Drawing: a quadtree of 4x4-cell blocks (32 triangles each). Every frame the tree
 * is split greedily, largest screen-space error first, while the error is above a pixel
 * threshold (a block that was split last frame stays split down to 70% of it, so the choice
 * does not flicker). The threshold is scaled slowly by a controller that aims at the triangle
 * target of the detail level; a hard limit only guards against extremes. Blocks
 * outside the view or beyond the view distance are skipped. Neighbouring blocks differ
 * by at most one level and the finer side snaps its edge vertices to the coarser edge,
 * so there are no cracks and no skirts. */
#ifndef TERRAIN_H
#define TERRAIN_H

#include "vmath.h"

#define TERRAIN_N        4096          /* samples per side */
#define TERRAIN_CELL     100.0f        /* metres between samples */
#define TERRAIN_MAX_H    2500.0f       /* height of the sample value 65535 */
#define TERRAIN_DEFAULT_SEED 1UL

#define TERRAIN_BLOCK    4             /* cells per block side at every level */
#define TERRAIN_LEVELS   11            /* level 0 = 100 m cells ... level 10 = the whole map */
#define TERRAIN_NODE_TRIS (TERRAIN_BLOCK * TERRAIN_BLOCK * 2)
#define TERRAIN_MAX_TRIS 10000         /* hard limit: never more terrain triangles than this */
#define TERRAIN_SEEN     8192          /* hash table size for the split memory */
#define TERRAIN_POOL     2048          /* quadtree nodes per frame */

#define TERRAIN_DETAILS  4             /* LOW MED HIGH MAX */
#define TERRAIN_RANGES   4             /* VERY NEAR, NEAR, FAR, VERY FAR */

typedef struct TerrainView {
    Vec3  eye, fwd, up, right;
    float tan_v;                       /* tan(half vertical field of view) */
    float aspect;                      /* width / height */
    int   vp_h;                        /* viewport height in pixels */
} TerrainView;

typedef struct Terrain {
    unsigned short *h;                 /* TERRAIN_N * TERRAIN_N samples, row = z */
    unsigned long   seed;
    float           scale;             /* metres per sample unit */
    /* min / max / error per quadtree block, all levels */
    unsigned short *hmin[TERRAIN_LEVELS], *hmax[TERRAIN_LEVELS], *err[TERRAIN_LEVELS];
    int             nb[TERRAIN_LEVELS];      /* blocks per side at each level */
    /* quality settings */
    int             detail;            /* 0..3 */
    int             range;             /* 0..3 */
    float           lod_scale;         /* multiplies the pixel limit; a slow controller keeps the triangle count near the target */
    /* per frame selection and the triangles to draw */
    struct TerrainNode *pool;
    int             npool, nleaf, nheap, *heap;
    int             ntri;              /* triangles built this frame */
    unsigned long  *seen, *seen_prev;  /* blocks split this / the previous frame (hash tables) */
    unsigned long  *leaf;              /* leaves drawn this frame: level<<24 | bz<<12 | bx */
    float          *pos, *nrm;
    unsigned char  *col;
} Terrain;

/* Map creation / files. All return 1 on success, 0 on failure (and leave t empty). */
int   terrain_generate(Terrain *t, unsigned long seed);
int   terrain_load(Terrain *t, const char *path);
int   terrain_save(const Terrain *t, const char *path);
/* 8-bit greyscale BMP of the heights (0 = black, TERRAIN_MAX_H = white), top = -Z. */
int   terrain_save_bmp(const Terrain *t, const char *path);
void  terrain_free(Terrain *t);

/* Ground height in metres at world x,z (the current terrain, see terrain_make_current). */
float terrain_height(float x, float z);
void  terrain_make_current(const Terrain *t);

/* Quality. Detail changes the triangle budget and the pixel error limit, range the view
 * distance (which is also the fog end). */
void  terrain_set_detail(Terrain *t, int d);
void  terrain_set_range(Terrain *t, int r);
const char *terrain_detail_name(int d);
const char *terrain_range_name(int r);
int   terrain_detail_tris(int d);              /* soft target: the LOD aims for roughly this many triangles */
int   terrain_detail_limit(int d);             /* emergency limit (<= TERRAIN_MAX_TRIS), normally not reached */
float terrain_range_dist(int r);               /* metres */

/* Choose the blocks and build their triangles (no OpenGL). Returns the triangle count. */
int   terrain_select(Terrain *t, const TerrainView *v);
/* terrain_select + draw with OpenGL. Returns the triangle count. */
int   terrain_draw(Terrain *t, const TerrainView *v);

#endif
