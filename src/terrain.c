/* terrain.c - the ground: a seeded heightmap, its files, and a quadtree level-of-detail mesh.
 *
 * The module has five jobs, in this order in the file:
 *  1. GENERATE a map from a seed with layered value noise (gen_height). The same seed always gives the
 *     same map, so a map can be re-created instead of shipped.
 *  2. STORE it as 4096 x 4096 16-bit samples, and build a "pyramid" (per quadtree block: lowest and
 *     highest sample and a geometric error) that the level of detail needs.
 *  3. SAVE / LOAD it (the simple JSMP binary file) and export a greyscale BMP.
 *  4. ANSWER height questions for the physics (terrain_height). These always read the full-resolution
 *     samples, never the simplified mesh on screen, so physics does not depend on the camera.
 *  5. CHOOSE and BUILD the triangles to draw each frame: a quadtree of 4x4-cell blocks (32 triangles
 *     each) is split where the ground would look wrong at the current distance, until a pixel-error
 *     threshold is satisfied; a slow controller then moves that threshold so the triangle count stays
 *     near the target of the chosen detail level.
 *
 * Why a LOD at all: the map is 409.6 km square; drawing it at full resolution would mean 33 million
 * triangles. The target is 2000-5000 on screen, which a software renderer (AROS) can manage.
 * The terrain is drawn from plain arrays (pos / normal / colour per triangle) with vertex arrays, with
 * no textures: the colour of each triangle is computed from the ground itself (tri_colour). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "terrain.h"

#ifndef TERRAIN_NO_GL
#include "glh.h"
#endif

typedef unsigned char  U8;
typedef unsigned short U16;

#define M32 0xFFFFFFFFUL                /* the hash works in 32 bits, also where unsigned long has 64:
                                         * masking keeps the generated map identical on every platform */
#define HALFN (TERRAIN_N / 2)           /* sample index of the middle of the map (world x = z = 0) */
#define KEEP_FACTOR 1.43f               /* 1 / 0.7: hysteresis for blocks split last frame */

/* One block of the quadtree for the CURRENT frame (the pool of nodes is rebuilt every frame).
 * A block at 'level' covers 4 * 2^level cells; bx, bz are its block coordinates at that level. */
typedef struct TerrainNode {
    int   first;                 /* index of the first of 4 children, -1 = leaf */
    short level, bx, bz;
    U8    vis, mark;             /* vis: inside the view and the range; mark: temporary flag while splitting */
    float key;                   /* screen-space error in pixels */
} TerrainNode;

static const Terrain *g_cur = NULL;     /* the terrain the physics reads (terrain_make_current) */

/* Quality tables, one entry per detail level LOW, MED, HIGH, MAX. The pixel limits are the starting
 * point of the controller in terrain_select(); the triangle targets are what it steers towards. */
static const char *DETAIL_NAME[TERRAIN_DETAILS] = { "LOW", "MED", "HIGH", "MAX" };
static const int   DETAIL_TRIS[TERRAIN_DETAILS] = { 2000, 3000, 4000, 5000 };      /* soft targets */
static const int   DETAIL_LIMIT[TERRAIN_DETAILS] = { 4000, 6000, 8000, TERRAIN_MAX_TRIS };
#ifndef PXS
#define PXS 34.0f, 25.0f, 17.0f, 12.0f   /* pixel error limits LOW..MAX, tuned for typical counts near DETAIL_TRIS */
#endif
static const float DETAIL_PX[TERRAIN_DETAILS]   = { PXS };
static const char *RANGE_NAME[TERRAIN_RANGES] = { "VERY NEAR", "NEAR", "FAR", "VERY FAR" };
static const float RANGE_DIST[TERRAIN_RANGES] = { 16000.0f, 32000.0f, 64000.0f, 128000.0f };

/* ------------------------------------------------------------------ */
/* noise                                                               */

/* Integer hash of a lattice point and the seed (multiply / xor-shift mixing). Returns 32 random-looking
 * bits: the same inputs always give the same output, which is what makes a map reproducible. */
static unsigned long hash2(long x, long y, unsigned long seed)
{
    unsigned long h = ((unsigned long)x * 374761393UL) & M32;
    h = (h + (((unsigned long)y * 668265263UL) & M32)) & M32;
    h = (h + ((seed * 2246822519UL) & M32)) & M32;
    h ^= h >> 13;
    h = (h * 1274126177UL) & M32;
    h ^= h >> 16;
    return h & M32;
}

/* Pseudo-random value 0..1 at an integer lattice point (16 bits of the hash). */
static float lattice(long x, long y, unsigned long seed)
{
    return (float)(hash2(x, y, seed) & 0xFFFFUL) * (1.0f / 65535.0f);
}

/* Smooth value noise, 0..1, for any sign of x, y: the four lattice values around the point are blended
 * with a smoothstep (3t^2 - 2t^3), so the result is continuous with no visible grid. The floor must be
 * a true floor: a plain (long) cast rounds towards zero, which is wrong for negative coordinates;
 * the earlier noise was only valid for positive ones and produced 2500 m cliffs on the larger maps
 * (fixed in patch 31). */
static float vnoise(float x, float y, unsigned long seed)
{
    long xi = (long)x, yi = (long)y;
    float fx, fy, a, b, c, d;
    if ((float)xi > x) xi--;                    /* floor, also for negative coordinates */
    if ((float)yi > y) yi--;
    fx = x - (float)xi;
    fy = y - (float)yi;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    a = lattice(xi, yi, seed);
    b = lattice(xi + 1, yi, seed);
    c = lattice(xi, yi + 1, seed);
    d = lattice(xi + 1, yi + 1, seed);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}

/* Fractal noise: 'oct' octaves of vnoise, each at twice the frequency and half the amplitude of the
 * one before, divided by the total amplitude so the result stays in 0..1. Low octaves make the broad
 * shape, high octaves the fine detail. Each octave is shifted and re-seeded so they do not line up. */
static float fbm(float x, float y, int oct, unsigned long seed)
{
    float sum = 0.0f, amp = 1.0f, tot = 0.0f;
    int i;
    for (i = 0; i < oct; i++) {
        sum += amp * vnoise(x + (float)i * 17.3f, y + (float)i * 31.7f, seed + (unsigned long)i);
        tot += amp;
        amp *= 0.5f;
        x *= 2.0f;
        y *= 2.0f;
    }
    return sum / tot;
}

/* Height in metres at world x, z, from the seed; the map generator calls it for every sample.
 * Layers, from big to small (each noise has its own wavelength in metres and its own seed offset):
 *   hills   : a 16 km mask picks where hills exist (smoothstep of the noise), a 5 km noise varies
 *             their height (a few hundred metres); most of the map is flat desert with hills, as asked;
 *   rolling : gentle 30 m swells (3 km);
 *   mount   : mountain ranges only where a 30 km mask is high; "ridged" noise (r = 1 - |2n - 1| makes
 *             sharp crests, cubed to make narrow peaks) up to about 2500 m;
 *   dunes   : +-7 m ripples (500 x 900 m) for the sandy look.
 * Finally the whole sum is multiplied by 'flat', which is 0 within 500 m of the runway strip and rises
 * smoothly to 1 at 5 km, so the airfield is dead flat at height 0 and the land grows out of it. The sample
 * coordinates are shifted by 70000 m before the noise (only moves the pattern). */
static float gen_height(float x, float z, unsigned long seed)
{
    float px = x + 70000.0f, pz = z + 70000.0f;
    float u, hills, rolling, mask, r, mount, dunes, dz, d, flat, h;
    unsigned long s = seed * 7919UL;

    u = fbm(px * (1.0f / 16000.0f), pz * (1.0f / 16000.0f), 5, s + 100UL);
    hills = 420.0f * m_smooth(0.46f, 0.68f, u);
    hills *= 0.5f + 1.0f * fbm(px * (1.0f / 5000.0f), pz * (1.0f / 5000.0f), 3, s + 200UL);
    rolling = 30.0f * fbm(px * (1.0f / 3000.0f), pz * (1.0f / 3000.0f), 3, s + 300UL);

    mask = m_smooth(0.61f, 0.78f, fbm(px * (1.0f / 30000.0f), pz * (1.0f / 30000.0f), 3, s + 400UL));
    r = 1.0f - m_fabs(2.0f * fbm(px * (1.0f / 6000.0f), pz * (1.0f / 6000.0f), 6, s + 500UL) - 1.0f);
    mount = mask * (120.0f + 2400.0f * r * r * r);

    dunes = 14.0f * (fbm(px * (1.0f / 500.0f), pz * (1.0f / 900.0f), 3, s + 600UL) - 0.5f);

    h = hills + rolling + mount + dunes;

    dz = m_fabs(z) - 1100.0f;                 /* flat airfield around the runway */
    if (dz < 0.0f) dz = 0.0f;
    d = m_sqrt(x * x + dz * dz);
    flat = m_smooth(500.0f, 5000.0f, d);
    h *= flat;
    return m_clampf(h, 0.0f, TERRAIN_MAX_H);
}

/* ------------------------------------------------------------------ */
/* map storage, pyramid                                                */

/* Raw sample at integer indices, clamped to the map: outside the map the edge height continues, so
 * neighbour lookups at the border need no special cases. */
static int hget(const Terrain *t, long x, long z)
{
    if (x < 0) x = 0;
    if (x >= TERRAIN_N) x = TERRAIN_N - 1;
    if (z < 0) z = 0;
    if (z >= TERRAIN_N) z = TERRAIN_N - 1;
    return t->h[z * TERRAIN_N + x];
}

static int iabs(int a) { return a < 0 ? -a : a; }

/* The "pyramid" holds, for every block of every quadtree level, the lowest and highest sample
 * (hmin / hmax: they give the block a 3D box for the view test) and a geometric error (err). Level 0
 * has 1024 x 1024 blocks of 4x4 cells, level 10 has one block for the whole map. */
static void pyramid_free(Terrain *t)
{
    int l;
    for (l = 0; l < TERRAIN_LEVELS; l++) {
        free(t->hmin[l]); free(t->hmax[l]); free(t->err[l]);
        t->hmin[l] = t->hmax[l] = t->err[l] = NULL;
    }
}

/* Builds the pyramid once after the map exists. Level 0: min and max over the 5x5 samples of each block
 * (a block of 4x4 cells has 5x5 corner samples, neighbours share their edge samples). Higher levels:
 * min / max / error of the four children, plus the error made by using a coarse block instead of its
 * children: for every coarse cell (stride s samples) the real height of its centre and of the middle of
 * its four edges is compared with the height the coarse triangles give there (the average of the two
 * corners the coarse edge or the chosen diagonal passes through); the largest difference, in sample
 * units, is the block's error. The diagonal choice mirrors emit_leaf (checkerboard). The error only
 * ever grows going up (max with the children), so a coarse block is never judged better than its parts. */
static int pyramid_build(Terrain *t)
{
    int l, bx, bz, n, i, j, k, m;
    long s, x0, z0;

    pyramid_free(t);
    for (l = 0; l < TERRAIN_LEVELS; l++) {
        n = (TERRAIN_N / TERRAIN_BLOCK) >> l;
        t->nb[l] = n;
        t->hmin[l] = (U16 *)malloc((size_t)n * (size_t)n * sizeof(U16));
        t->hmax[l] = (U16 *)malloc((size_t)n * (size_t)n * sizeof(U16));
        t->err[l]  = (U16 *)malloc((size_t)n * (size_t)n * sizeof(U16));
        if (!t->hmin[l] || !t->hmax[l] || !t->err[l]) {
            pyramid_free(t);
            return 0;
        }
    }
    /* level 0: min / max over the 5x5 samples of a block, no error */
    n = t->nb[0];
    for (bz = 0; bz < n; bz++) {
        for (bx = 0; bx < n; bx++) {
            int lo = 65535, hi = 0, v;
            for (j = 0; j <= TERRAIN_BLOCK; j++)
                for (i = 0; i <= TERRAIN_BLOCK; i++) {
                    v = hget(t, (long)bx * TERRAIN_BLOCK + i, (long)bz * TERRAIN_BLOCK + j);
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                }
            t->hmin[0][bz * n + bx] = (U16)lo;
            t->hmax[0][bz * n + bx] = (U16)hi;
            t->err[0][bz * n + bx] = 0;
        }
    }
    for (l = 1; l < TERRAIN_LEVELS; l++) {
        int nc = t->nb[l - 1];
        n = t->nb[l];
        s = 1L << l;
        for (bz = 0; bz < n; bz++) {
            for (bx = 0; bx < n; bx++) {
                int lo = 65535, hi = 0, er = 0;
                for (k = 0; k < 4; k++) {
                    int ci = (bz * 2 + (k >> 1)) * nc + bx * 2 + (k & 1);
                    if (t->hmin[l - 1][ci] < lo) lo = t->hmin[l - 1][ci];
                    if (t->hmax[l - 1][ci] > hi) hi = t->hmax[l - 1][ci];
                    if (t->err[l - 1][ci] > er) er = t->err[l - 1][ci];
                }
                x0 = (long)bx * TERRAIN_BLOCK * s;
                z0 = (long)bz * TERRAIN_BLOCK * s;
                for (j = 0; j < TERRAIN_BLOCK; j++) {
                    for (i = 0; i < TERRAIN_BLOCK; i++) {
                        long cx = x0 + i * s, cz = z0 + j * s, hs = s / 2;
                        int h00 = hget(t, cx, cz), h10 = hget(t, cx + s, cz);
                        int h01 = hget(t, cx, cz + s), h11 = hget(t, cx + s, cz + s);
                        int diag;
                        if (((cx / s) + (cz / s)) & 1) diag = (h10 + h01) / 2;
                        else                           diag = (h00 + h11) / 2;
                        m = iabs(hget(t, cx + hs, cz + hs) - diag);
                        if (m > er) er = m;
                        m = iabs(hget(t, cx + hs, cz) - (h00 + h10) / 2);
                        if (m > er) er = m;
                        m = iabs(hget(t, cx + hs, cz + s) - (h01 + h11) / 2);
                        if (m > er) er = m;
                        m = iabs(hget(t, cx, cz + hs) - (h00 + h01) / 2);
                        if (m > er) er = m;
                        m = iabs(hget(t, cx + s, cz + hs) - (h10 + h11) / 2);
                        if (m > er) er = m;
                    }
                }
                t->hmin[l][bz * n + bx] = (U16)lo;
                t->hmax[l][bz * n + bx] = (U16)hi;
                t->err[l][bz * n + bx] = (U16)er;
            }
        }
    }
    return 1;
}

/* Allocates the per-frame working memory once: the node pool, the heap, the triangle arrays (the 'cap'
 * leaves room for one block past the hard limit) and the two split-memory hash tables. */
static int work_alloc(Terrain *t)
{
    int cap = TERRAIN_MAX_TRIS + TERRAIN_NODE_TRIS;
    t->pool = (TerrainNode *)malloc(sizeof(TerrainNode) * TERRAIN_POOL);
    t->heap = (int *)malloc(sizeof(int) * TERRAIN_POOL);
    t->pos = (float *)malloc(sizeof(float) * 9 * (size_t)cap);
    t->nrm = (float *)malloc(sizeof(float) * 9 * (size_t)cap);
    t->col = (U8 *)malloc(12 * (size_t)cap);
    t->leaf = (unsigned long *)malloc(sizeof(unsigned long) * TERRAIN_POOL);
    t->seen = (unsigned long *)calloc(TERRAIN_SEEN, sizeof(unsigned long));
    t->seen_prev = (unsigned long *)calloc(TERRAIN_SEEN, sizeof(unsigned long));
    return t->pool && t->heap && t->pos && t->nrm && t->col && t->leaf && t->seen && t->seen_prev;
}

/* Frees everything and clears the struct, so freeing twice is harmless. */
void terrain_free(Terrain *t)
{
    if (g_cur == t) g_cur = NULL;
    pyramid_free(t);
    free(t->h); free(t->pool); free(t->heap); free(t->pos); free(t->nrm); free(t->col);
    free(t->leaf); free(t->seen); free(t->seen_prev);
    memset(t, 0, sizeof(*t));
}

/* Common start of terrain_generate and terrain_load: allocates the sample array and working memory
 * and sets the defaults (detail MAX, range VERY FAR, controller scale 1). scale converts a 16-bit
 * sample (0..65535) to metres (0..TERRAIN_MAX_H). */
static int terrain_init_common(Terrain *t, unsigned long seed)
{
    memset(t, 0, sizeof(*t));
    t->lod_scale = 1.0f;
    t->detail = TERRAIN_DETAILS - 1;   /* MAX */
    t->range = TERRAIN_RANGES - 1;     /* VERY FAR */
    t->seed = seed;
    t->scale = TERRAIN_MAX_H / 65535.0f;
    t->h = (U16 *)malloc((size_t)TERRAIN_N * TERRAIN_N * sizeof(U16));
    if (!t->h || !work_alloc(t)) {
        terrain_free(t);
        return 0;
    }
    return 1;
}

/* Creates the whole map from the seed (a few seconds on a PC: 16.7 million samples of noise), then the
 * pyramid. Heights are rounded to the nearest 16-bit sample. Returns 1 on success. */
int terrain_generate(Terrain *t, unsigned long seed)
{
    int ix, iz;
    float v;
    if (!terrain_init_common(t, seed)) return 0;
    for (iz = 0; iz < TERRAIN_N; iz++) {
        for (ix = 0; ix < TERRAIN_N; ix++) {
            v = gen_height(((float)ix - HALFN) * TERRAIN_CELL, ((float)iz - HALFN) * TERRAIN_CELL, seed);
            t->h[(size_t)iz * TERRAIN_N + ix] = (U16)(v / t->scale + 0.5f);
        }
    }
    if (!pyramid_build(t)) { terrain_free(t); return 0; }
    return 1;
}

/* ------------------------------------------------------------------ */
/* files                                                               */

/* Little-endian 32-bit read / write, byte by byte, so the files are identical whatever the CPU's byte
 * order or the size of unsigned long. */
static void put32(U8 *p, unsigned long v)
{
    p[0] = (U8)(v & 255UL); p[1] = (U8)((v >> 8) & 255UL);
    p[2] = (U8)((v >> 16) & 255UL); p[3] = (U8)((v >> 24) & 255UL);
}
/* Reads a little-endian 32-bit value from the map file header. Assembling it byte by byte gives the
 * same result on every machine, whatever its endianness or alignment rules. */
static unsigned long get32(const U8 *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16)
         | ((unsigned long)p[3] << 24);
}

/* Saves the map in the JSMP format:
 *   32-byte header: "JSMP", version 1, width, height, cell size in millimetres, maximum height in
 *   millimetres, seed, 8 reserved bytes (all 32-bit little-endian), then width*height little-endian
 *   16-bit heights, row after row (z increasing). One row is written at a time to keep memory low.
 * The pyramid is not stored: it is rebuilt on load in a fraction of a second. */
int terrain_save(const Terrain *t, const char *path)
{
    FILE *f;
    U8 hdr[32], *row;
    int z, x, ok = 1;

    if (!t->h) return 0;
    f = fopen(path, "wb");
    if (!f) return 0;
    memset(hdr, 0, sizeof(hdr));
    memcpy(hdr, "JSMP", 4);
    put32(hdr + 4, 1UL);
    put32(hdr + 8, TERRAIN_N);
    put32(hdr + 12, TERRAIN_N);
    put32(hdr + 16, (unsigned long)(TERRAIN_CELL * 1000.0f));
    put32(hdr + 20, (unsigned long)(TERRAIN_MAX_H * 1000.0f));
    put32(hdr + 24, t->seed & M32);
    row = (U8 *)malloc((size_t)TERRAIN_N * 2);
    if (!row) { fclose(f); return 0; }
    if (fwrite(hdr, 1, 32, f) != 32) ok = 0;
    for (z = 0; ok && z < TERRAIN_N; z++) {
        for (x = 0; x < TERRAIN_N; x++) {
            U16 v = t->h[(size_t)z * TERRAIN_N + x];
            row[x * 2] = (U8)(v & 255); row[x * 2 + 1] = (U8)(v >> 8);
        }
        if (fwrite(row, 1, (size_t)TERRAIN_N * 2, f) != (size_t)TERRAIN_N * 2) ok = 0;
    }
    free(row);
    if (fclose(f) != 0) ok = 0;
    return ok;
}

/* Loads a JSMP file. The header must match this build exactly (size, cell size, maximum height):
 * a map made for another size or scale is refused instead of being drawn wrongly, which is why old
 * 25 m / 50 m map files stop loading. Returns 1 on success; t is left empty on failure. */
int terrain_load(Terrain *t, const char *path)
{
    FILE *f = fopen(path, "rb");
    U8 hdr[32], *row;
    int z, x;
    unsigned long seed;

    if (!f) return 0;
    if (fread(hdr, 1, 32, f) != 32 || memcmp(hdr, "JSMP", 4) != 0 || get32(hdr + 4) != 1UL
        || get32(hdr + 8) != TERRAIN_N || get32(hdr + 12) != TERRAIN_N
        || get32(hdr + 16) != (unsigned long)(TERRAIN_CELL * 1000.0f)
        || get32(hdr + 20) != (unsigned long)(TERRAIN_MAX_H * 1000.0f)) {
        fclose(f);
        return 0;
    }
    seed = get32(hdr + 24);
    if (!terrain_init_common(t, seed)) { fclose(f); return 0; }
    row = (U8 *)malloc((size_t)TERRAIN_N * 2);
    if (!row) { fclose(f); terrain_free(t); return 0; }
    for (z = 0; z < TERRAIN_N; z++) {
        if (fread(row, 1, (size_t)TERRAIN_N * 2, f) != (size_t)TERRAIN_N * 2) {
            free(row); fclose(f); terrain_free(t);
            return 0;
        }
        for (x = 0; x < TERRAIN_N; x++)
            t->h[(size_t)z * TERRAIN_N + x] = (U16)(row[x * 2] | (row[x * 2 + 1] << 8));
    }
    free(row);
    fclose(f);
    if (!pyramid_build(t)) { terrain_free(t); return 0; }
    return 1;
}

/* Writes an 8-bit greyscale bitmap of the map (the top 8 bits of each height, so white = 2500 m) for
 * looking at the map in any image viewer. A BMP stores rows bottom-up and each pixel is a palette
 * index; the palette is a plain grey ramp. 4096 is a multiple of 4, so no row padding is needed.
 * The first image row is z = 0 (north), because the rows are written from the last z to the first. */
int terrain_save_bmp(const Terrain *t, const char *path)
{
    FILE *f;
    U8 hdr[54], pal[1024], *row;
    unsigned long rowb = TERRAIN_N, img, off;
    int i, z, x, ok = 1;

    if (!t->h) return 0;
    f = fopen(path, "wb");
    if (!f) return 0;
    off = 54UL + 1024UL;
    img = rowb * TERRAIN_N;
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    put32(hdr + 2, off + img);
    put32(hdr + 10, off);
    put32(hdr + 14, 40UL);
    put32(hdr + 18, TERRAIN_N);
    put32(hdr + 22, TERRAIN_N);          /* positive = bottom-up rows */
    hdr[26] = 1; hdr[28] = 8;
    put32(hdr + 34, img);
    put32(hdr + 46, 256UL);
    for (i = 0; i < 256; i++) { pal[i * 4] = pal[i * 4 + 1] = pal[i * 4 + 2] = (U8)i; pal[i * 4 + 3] = 0; }
    row = (U8 *)malloc(rowb);
    if (!row) { fclose(f); return 0; }
    if (fwrite(hdr, 1, 54, f) != 54 || fwrite(pal, 1, 1024, f) != 1024) ok = 0;
    for (z = TERRAIN_N - 1; ok && z >= 0; z--) {
        for (x = 0; x < TERRAIN_N; x++)
            row[x] = (U8)(t->h[(size_t)z * TERRAIN_N + x] >> 8);
        if (fwrite(row, 1, rowb, f) != rowb) ok = 0;
    }
    free(row);
    if (fclose(f) != 0) ok = 0;
    return ok;
}

/* ------------------------------------------------------------------ */
/* ground height for the physics                                       */

/* Tells terrain_height() which map to read (the game has one; the tests may have several). */
void terrain_make_current(const Terrain *t) { g_cur = t; }

/* Height in metres at world x, z: bilinear-style interpolation inside the cell, done on the SAME
 * triangles the mesh uses at level 0 (the diagonal alternates in a checkerboard, so is tested with
 * (ix + iz) & 1). A plane through three corners instead of a bilinear patch means an aircraft wheel and
 * a drawn full-detail triangle agree exactly. Outside the map the position is clamped to the edge. */
static float height_at(const Terrain *t, float x, float z)
{
    float u, v, fx, fz, h00, h10, h01, h11;
    long ix, iz;

    if (!t || !t->h) return 0.0f;
    u = x * (1.0f / TERRAIN_CELL) + (float)HALFN;
    v = z * (1.0f / TERRAIN_CELL) + (float)HALFN;
    if (u < 0.0f) u = 0.0f;
    if (v < 0.0f) v = 0.0f;
    if (u > (float)(TERRAIN_N - 1)) u = (float)(TERRAIN_N - 1);
    if (v > (float)(TERRAIN_N - 1)) v = (float)(TERRAIN_N - 1);
    ix = (long)u; iz = (long)v;
    fx = u - (float)ix; fz = v - (float)iz;
    h00 = (float)hget(t, ix, iz);     h10 = (float)hget(t, ix + 1, iz);
    h01 = (float)hget(t, ix, iz + 1); h11 = (float)hget(t, ix + 1, iz + 1);
    if (((ix + iz) & 1) == 0) {                       /* diagonal p00-p11, as drawn */
        if (fx >= fz) return (h00 + (h10 - h00) * fx + (h11 - h10) * fz) * t->scale;
        return (h00 + (h11 - h01) * fx + (h01 - h00) * fz) * t->scale;
    }
    if (fx + fz <= 1.0f)                              /* diagonal p10-p01 */
        return (h00 + (h10 - h00) * fx + (h01 - h00) * fz) * t->scale;
    return (h11 + (h01 - h11) * (1.0f - fx) + (h10 - h11) * (1.0f - fz)) * t->scale;
}

/* The function the rest of the game calls (through world_ground_height). */
float terrain_height(float x, float z)
{
    return height_at(g_cur, x, z);
}

/* ------------------------------------------------------------------ */
/* quality                                                             */

/* Setters and name / number lookups for the four detail levels and ranges (indices are clamped, so a
 * bad index can never read outside the tables). */
void terrain_set_detail(Terrain *t, int d)
{
    int nd = (int)m_clampf((float)d, 0.0f, (float)(TERRAIN_DETAILS - 1));
    /* keep the effective pixel limit, so the picture does not jump; the controller then moves it
     * to the new target gradually */
    t->lod_scale *= DETAIL_PX[t->detail] / DETAIL_PX[nd];
    t->detail = nd;
}
void terrain_set_range(Terrain *t, int r)  { t->range = (int)m_clampf((float)r, 0.0f, (float)(TERRAIN_RANGES - 1)); }
const char *terrain_detail_name(int d) { return DETAIL_NAME[(int)m_clampf((float)d, 0.0f, 3.0f)]; }
const char *terrain_range_name(int r)  { return RANGE_NAME[(int)m_clampf((float)r, 0.0f, 3.0f)]; }
int   terrain_detail_limit(int d) { return DETAIL_LIMIT[(int)m_clampf((float)d, 0.0f, 3.0f)]; }
int   terrain_detail_tris(int d) { return DETAIL_TRIS[(int)m_clampf((float)d, 0.0f, 3.0f)]; }
float terrain_range_dist(int r) { return RANGE_DIST[(int)m_clampf((float)r, 0.0f, 3.0f)]; }

/* ------------------------------------------------------------------ */
/* quadtree selection                                                  */

/* World-space bounding box of a block, from its position and the stored lowest / highest sample.
 * box: minx, maxx, miny, maxy, minz, maxz (metres) */
static void node_box(const Terrain *t, int level, int bx, int bz, float *b)
{
    long span = (long)TERRAIN_BLOCK << level;
    int idx = bz * t->nb[level] + bx;
    b[0] = (float)((long)bx * span - HALFN) * TERRAIN_CELL;
    b[1] = (float)((long)(bx + 1) * span - HALFN) * TERRAIN_CELL;
    b[2] = (float)t->hmin[level][idx] * t->scale;
    b[3] = (float)t->hmax[level][idx] * t->scale;
    b[4] = (float)((long)bz * span - HALFN) * TERRAIN_CELL;
    b[5] = (float)((long)(bz + 1) * span - HALFN) * TERRAIN_CELL;
}

/* Distance from a point to the interval [lo, hi] on one axis (0 if inside); combined over the three
 * axes it is the distance from the eye to the nearest point of the box. */
static float axis_dist(float lo, float hi, float p)
{
    if (p < lo) return lo - p;
    if (p > hi) return p - hi;
    return 0.0f;
}

/* Decides whether a block matters this frame, and how much it would hurt to draw it coarsely.
 * Returns 0 (skip it) when the box is farther than the view range, or entirely outside the view
 * pyramid (tested with a sphere around the box against the four side planes, using a field of view 8 %
 * wider than the real one so blocks do not pop at the screen edge). When the eye is inside the box the
 * view test is skipped, because the box is then certainly visible.
 * *key is the block's error in PIXELS: the geometric error from the pyramid (in metres) times the
 * focal length in pixels divided by the distance to the box, the usual "screen-space error" of
 * terrain LOD. 4 % of the cell width is added so that flat ground near the eye is not left as one huge
 * triangle, and the distance is never taken below 5 m so the key stays finite. */
static int node_eval(const Terrain *t, const TerrainView *v, int level, int bx, int bz, float *key)
{
    float b[6], dx, dy, dz, d, cx, cy, cz, r, zc, xr, yu, th, tv, sh, sv, e, cellw;
    float range = RANGE_DIST[t->range];

    node_box(t, level, bx, bz, b);
    dx = axis_dist(b[0], b[1], v->eye.x);
    dy = axis_dist(b[2], b[3], v->eye.y);
    dz = axis_dist(b[4], b[5], v->eye.z);
    d = m_sqrt(dx * dx + dy * dy + dz * dz);
    *key = 0.0f;
    if (d > range) return 0;

    cx = (b[0] + b[1]) * 0.5f - v->eye.x;
    cy = (b[2] + b[3]) * 0.5f - v->eye.y;
    cz = (b[4] + b[5]) * 0.5f - v->eye.z;
    dx = (b[1] - b[0]) * 0.5f; dy = (b[3] - b[2]) * 0.5f; dz = (b[5] - b[4]) * 0.5f;
    r = m_sqrt(dx * dx + dy * dy + dz * dz);
    if (d > 0.0f) {                                   /* eye outside the box: test the view cone */
        zc = cx * v->fwd.x + cy * v->fwd.y + cz * v->fwd.z;
        xr = cx * v->right.x + cy * v->right.y + cz * v->right.z;
        yu = cx * v->up.x + cy * v->up.y + cz * v->up.z;
        tv = v->tan_v * 1.08f;
        th = tv * v->aspect;
        sh = m_sqrt(1.0f + th * th);
        sv = m_sqrt(1.0f + tv * tv);
        if (zc < -r) return 0;
        if (xr - zc * th > r * sh || -xr - zc * th > r * sh) return 0;
        if (yu - zc * tv > r * sv || -yu - zc * tv > r * sv) return 0;
    }
    e = (float)t->err[level][bz * t->nb[level] + bx] * t->scale;
    cellw = TERRAIN_CELL * (float)(1L << level);
    e += 0.04f * cellw;                               /* keeps flat ground near the eye from being one huge triangle */
    if (d < 5.0f) d = 5.0f;
    *key = e * ((float)v->vp_h * 0.5f / v->tan_v) / d;
    return 1;
}

/* Unique non-zero number for a block (level, bx, bz packed into one integer); 0 is reserved for
 * "empty slot" in the hash tables below. bx and bz fit in 12 bits (at most 1024 blocks per side). */
static unsigned long node_id(int level, int bx, int bz)
{
    return ((unsigned long)level << 24) | ((unsigned long)bz << 12) | (unsigned long)bx | 0x10000000UL;
}

/* "Split memory": a small open-addressing hash table (linear probing) holding the ids of the blocks
 * that were split. Two tables alternate: 'seen' is filled during this frame, 'seen_prev' is last
 * frame's, which biased_key() consults. */
static int seen_has(const unsigned long *tab, unsigned long id)
{
    unsigned long i = (id * 2654435761UL) & (TERRAIN_SEEN - 1);
    while (tab[i]) {
        if (tab[i] == id) return 1;
        i = (i + 1) & (TERRAIN_SEEN - 1);
    }
    return 0;
}

/* Inserts an id into the set (open addressing, linear probing, multiplicative hash). The table is a
 * power of two in size and is cleared every frame, so lookups stay O(1) and nothing is ever deleted. */
static void seen_add(unsigned long *tab, unsigned long id)
{
    unsigned long i = (id * 2654435761UL) & (TERRAIN_SEEN - 1);
    while (tab[i] && tab[i] != id) i = (i + 1) & (TERRAIN_SEEN - 1);
    tab[i] = id;
}

/* Hysteresis: a block that was split last frame has its error multiplied by 1.43 (= 1 / 0.7), i.e. it
 * stays split until its error falls to 70 % of the threshold. Without it, a block whose error sits
 * right at the threshold would split and merge on alternate frames, which shows as flickering. */
static float biased_key(const Terrain *t, int level, int bx, int bz, float key)
{
    return seen_has(t->seen_prev, node_id(level, bx, bz)) ? key * KEEP_FACTOR : key;
}

/* Binary max-heap of node ids ordered by key, so the block with the biggest error is always split
 * first: when the triangle budget ends the splitting, the worst-looking blocks have been fixed. */
static void heap_push(Terrain *t, int id)
{
    int i = t->nheap++, p;
    while (i > 0) {
        p = (i - 1) / 2;
        if (t->pool[t->heap[p]].key >= t->pool[id].key) break;
        t->heap[i] = t->heap[p];
        i = p;
    }
    t->heap[i] = id;
}

/* Removes and returns the node with the largest key: take the root, move the last element to the
 * root and sift it down towards the larger child. */
static int heap_pop(Terrain *t)
{
    int top = t->heap[0], last, i = 0, c;
    last = t->heap[--t->nheap];
    while ((c = i * 2 + 1) < t->nheap) {
        if (c + 1 < t->nheap && t->pool[t->heap[c + 1]].key > t->pool[t->heap[c]].key) c++;
        if (t->pool[last].key >= t->pool[t->heap[c]].key) break;
        t->heap[i] = t->heap[c];
        i = c;
    }
    if (t->nheap > 0) t->heap[i] = last;
    return top;
}

/* Finds the node for block (bx, bz) of 'level' by walking down from the root, using the bits of the
 * block coordinates to pick the child at each step. If the tree is not that deep there (the area is
 * drawn coarser), the coarser leaf that covers it is returned. */
static int find_node(const Terrain *t, int level, int bx, int bz)
{
    int id = 0, sh;
    while (t->pool[id].level > level && t->pool[id].first >= 0) {
        sh = t->pool[id].level - 1 - level;
        id = t->pool[id].first + (((bz >> sh) & 1) * 2 + ((bx >> sh) & 1));
    }
    return id;
}

/* Neighbour block in direction d (0 = -x, 1 = +x, 2 = -z, 3 = +z) as found by find_node, or -1 at the
 * edge of the map. */
static int find_neighbour(const Terrain *t, const TerrainNode *n, int d)
{
    int bx = n->bx + (d == 1) - (d == 0), bz = n->bz + (d == 3) - (d == 2);
    if (bx < 0 || bz < 0 || bx >= t->nb[n->level] || bz >= t->nb[n->level]) return -1;
    return find_node(t, n->level, bx, bz);
}

#define MAXTODO 48

/* Splitting a block next to a block that is COARSER by one level would leave a two-level difference
 * and open a crack between them, so the coarse neighbour must be split as well (and, in turn, its own
 * coarse neighbours). collect() gathers that chain into 'todo' (marking nodes so none is added twice).
 * Returns 0 if the chain is longer than MAXTODO, in which case the split is not done at all. */
static int collect(Terrain *t, int id, int *todo, int *n)
{
    TerrainNode *nd = &t->pool[id];
    int d, m;
    if (nd->mark) return 1;
    if (*n >= MAXTODO) return 0;
    nd->mark = 1;
    todo[(*n)++] = id;
    for (d = 0; d < 4; d++) {
        m = find_neighbour(t, nd, d);
        if (m < 0) continue;
        if (t->pool[m].first < 0 && t->pool[m].level > nd->level && t->pool[m].vis)
            if (!collect(t, m, todo, n)) return 0;
    }
    return 1;
}

/* How many of the four children of a node are visible: the triangle cost of splitting it. */
static int child_count_vis(const Terrain *t, const TerrainView *v, const TerrainNode *nd)
{
    int q, c = 0;
    float k;
    for (q = 0; q < 4; q++)
        c += node_eval(t, v, nd->level - 1, nd->bx * 2 + (q & 1), nd->bz * 2 + (q >> 1), &k);
    return c;
}

/* Splits a leaf: allocates its four children in the pool, evaluates them, remembers the split for the
 * next frame's hysteresis, and queues every visible child that is still above the threshold (level 0
 * blocks cannot be split any further). */
static void do_split(Terrain *t, const TerrainView *v, int id, float thr)
{
    TerrainNode *nd = &t->pool[id], *c;
    int q, first = t->npool;
    nd->first = first;
    t->npool += 4;
    seen_add(t->seen, node_id(nd->level, nd->bx, nd->bz));
    for (q = 0; q < 4; q++) {
        c = &t->pool[first + q];
        c->first = -1; c->level = (short)(nd->level - 1);
        c->bx = (short)(nd->bx * 2 + (q & 1)); c->bz = (short)(nd->bz * 2 + (q >> 1));
        c->mark = 0;
        c->vis = (U8)node_eval(t, v, c->level, c->bx, c->bz, &c->key);
        c->key = biased_key(t, c->level, c->bx, c->bz, c->key);
        if (c->vis && c->level > 0 && c->key >= thr) heap_push(t, first + q);
    }
}

/* ------------------------------------------------------------------ */
/* triangles                                                           */

/* The colour depends only on the ground position (full-resolution height, slope and a smooth
 * noise), never on the LOD level, so a block that splits or merges keeps its colour.
 * Recipe (all colours are sand and brown, as the project asks, no green): start from sand; blend
 * towards a grey-brown rock with height (from 150 m, fully at 700 m); towards a paler rock above 1500 m
 * (fully at 2400 m); and darker where the ground is steep (normal.y under 0.88). Finally two layers of
 * smooth noise (90 m and 20 m wavelength, +-15 and +-5 levels) break up flat areas. The blends are in
 * integer percent, so the result is the same on every machine. */
static void tri_colour(const Terrain *t, U8 *col, float cx, float cz)
{
    int cc[3], k, val, base;
    float ha, gx, gz, ny, e = 2.0f * TERRAIN_CELL, noise;

    ha = height_at(t, cx, cz);
    gx = (height_at(t, cx + e, cz) - height_at(t, cx - e, cz)) / (2.0f * e);
    gz = (height_at(t, cx, cz + e) - height_at(t, cx, cz - e)) / (2.0f * e);
    ny = 1.0f / m_sqrt(1.0f + gx * gx + gz * gz);

    cc[0] = 198; cc[1] = 168; cc[2] = 118;                   /* sand */
    if (ha > 150.0f) {                                       /* rock at altitude */
        base = (int)(m_smooth(150.0f, 700.0f, ha) * 100.0f);
        cc[0] += (128 - cc[0]) * base / 100;
        cc[1] += (112 - cc[1]) * base / 100;
        cc[2] += (98  - cc[2]) * base / 100;
    }
    if (ha > 1500.0f) {                                      /* pale high rock */
        base = (int)(m_smooth(1500.0f, 2400.0f, ha) * 100.0f);
        cc[0] += (176 - cc[0]) * base / 100;
        cc[1] += (166 - cc[1]) * base / 100;
        cc[2] += (150 - cc[2]) * base / 100;
    }
    if (ny < 0.88f) {                                        /* darker on slopes */
        base = (int)(m_clampf((0.88f - ny) / 0.25f, 0.0f, 1.0f) * 100.0f);
        cc[0] += (118 - cc[0]) * base / 100;
        cc[1] += (104 - cc[1]) * base / 100;
        cc[2] += (92  - cc[2]) * base / 100;
    }
    noise = (vnoise((cx + 200000.0f) * (1.0f / 90.0f), (cz + 200000.0f) * (1.0f / 90.0f), t->seed + 900UL) - 0.5f) * 30.0f
          + (vnoise((cx + 200000.0f) * (1.0f / 20.0f), (cz + 200000.0f) * (1.0f / 20.0f), t->seed + 901UL) - 0.5f) * 10.0f;
    for (k = 0; k < 3; k++) {
        val = cc[k] + (int)noise;
        if (val < 0) val = 0;
        if (val > 255) val = 255;
        col[k] = (U8)val;
    }
    col[3] = 255;
}

/* Appends one triangle: three positions, the flat face normal (flat shading: the same normal on all
 * three vertices), and the colour looked up at the triangle's centre, repeated for the three vertices. */
static void emit_tri(Terrain *t, Vec3 a, Vec3 b, Vec3 c)
{
    int i = t->ntri;
    float *p = t->pos + i * 9, *q = t->nrm + i * 9;
    U8 *cl = t->col + i * 12;
    Vec3 n = v3_norm(v3_cross(v3_sub(b, a), v3_sub(c, a)));
    p[0] = a.x; p[1] = a.y; p[2] = a.z; p[3] = b.x; p[4] = b.y; p[5] = b.z;
    p[6] = c.x; p[7] = c.y; p[8] = c.z;
    q[0] = q[3] = q[6] = n.x; q[1] = q[4] = q[7] = n.y; q[2] = q[5] = q[8] = n.z;
    tri_colour(t, cl, (a.x + b.x + c.x) * (1.0f / 3.0f), (a.z + b.z + c.z) * (1.0f / 3.0f));
    memcpy(cl + 4, cl, 4);
    memcpy(cl + 8, cl, 4);
    t->ntri++;
}

/* Builds the 32 triangles of a leaf block (4 x 4 cells of 2^level samples each).
 * Crack prevention: if a neighbour on one side is coarser, its edge has only half as many vertices as
 * this block's edge. Each ODD vertex on that side is moved to the average of its two even neighbours
 * (the position the coarse edge passes through), so both blocks use exactly the same line along the
 * shared edge and no gap or T-junction shows (the "vertex snapping" of the project brief; no skirts).
 * The diagonal of each cell alternates in a checkerboard (parity of the cell index at this level) so
 * the surface has no preferred direction; height_at() uses the same rule. */
static void emit_leaf(Terrain *t, const TerrainNode *nd)
{
    float hv[TERRAIN_BLOCK + 1][TERRAIN_BLOCK + 1];     /* [j][i] */
    int coarse[4], d, m, i, j, gx, gz;
    long s = 1L << nd->level, x0 = (long)nd->bx * TERRAIN_BLOCK * s, z0 = (long)nd->bz * TERRAIN_BLOCK * s;
    Vec3 p00, p10, p01, p11;

    for (j = 0; j <= TERRAIN_BLOCK; j++)
        for (i = 0; i <= TERRAIN_BLOCK; i++)
            hv[j][i] = (float)hget(t, x0 + i * s, z0 + j * s) * t->scale;

    for (d = 0; d < 4; d++) {                           /* neighbour coarser by one level? */
        m = find_neighbour(t, nd, d);
        coarse[d] = (m >= 0 && t->pool[m].first < 0 && t->pool[m].level > nd->level);
    }
    for (i = 1; i < TERRAIN_BLOCK; i += 2) {            /* snap odd edge vertices to the coarse edge */
        if (coarse[2]) hv[0][i] = (hv[0][i - 1] + hv[0][i + 1]) * 0.5f;
        if (coarse[3]) hv[TERRAIN_BLOCK][i] = (hv[TERRAIN_BLOCK][i - 1] + hv[TERRAIN_BLOCK][i + 1]) * 0.5f;
        if (coarse[0]) hv[i][0] = (hv[i - 1][0] + hv[i + 1][0]) * 0.5f;
        if (coarse[1]) hv[i][TERRAIN_BLOCK] = (hv[i - 1][TERRAIN_BLOCK] + hv[i + 1][TERRAIN_BLOCK]) * 0.5f;
    }
    for (j = 0; j < TERRAIN_BLOCK; j++) {
        for (i = 0; i < TERRAIN_BLOCK; i++) {
            float xa = (float)(x0 + i * s - HALFN) * TERRAIN_CELL, xb = xa + (float)s * TERRAIN_CELL;
            float za = (float)(z0 + j * s - HALFN) * TERRAIN_CELL, zb = za + (float)s * TERRAIN_CELL;
            p00 = v3(xa, hv[j][i], za);         p10 = v3(xb, hv[j][i + 1], za);
            p01 = v3(xa, hv[j + 1][i], zb);     p11 = v3(xb, hv[j + 1][i + 1], zb);
            gx = (int)(x0 / s) + i; gz = (int)(z0 / s) + j;
            if (((gx + gz) & 1) == 0) {
                emit_tri(t, p00, p01, p11);
                emit_tri(t, p00, p11, p10);
            } else {
                emit_tri(t, p00, p01, p10);
                emit_tri(t, p10, p01, p11);
            }
        }
    }
}

/* The per-frame LOD: decides which blocks to draw and builds their triangles (no OpenGL). Steps:
 *  1. Swap the split-memory tables and start from the single root block (the whole map).
 *  2. Greedy refinement: pop the block with the biggest pixel error from the heap; if it is below the
 *     threshold 'thr' stop; otherwise split it together with the neighbours that must follow
 *     (collect) if the triangle count stays within the emergency limit. When the best split does not
 *     fit, stop altogether: skipping to a cheaper, worse one made the choice flip from frame to frame.
 *  3. Walk the tree and emit the triangles of the visible leaves.
 *  4. Controller: thr = pixel limit of the detail level x lod_scale. If the count is far above the
 *     target lod_scale grows (coarser), if far below it shrinks (finer), by small steps; inside a dead
 *     band it stays put, so a steady view always selects the same blocks (no flicker, even paused).
 * The hard cap TERRAIN_MAX_TRIS is only a safety net; the soft targets 2000 / 3000 / 4000 / 5000 are
 * what the controller aims at (a tight cap made blocks near the limit blink, which patch 30 fixed). */
int terrain_select(Terrain *t, const TerrainView *v)
{
    TerrainNode *r;
    int budget = DETAIL_LIMIT[t->detail], tris, id, todo[MAXTODO], n, k, q, cost, ok, stack[TERRAIN_POOL], sp;
    float thr = DETAIL_PX[t->detail] * t->lod_scale;

    { unsigned long *tmp = t->seen_prev; t->seen_prev = t->seen; t->seen = tmp; }
    memset(t->seen, 0, sizeof(unsigned long) * TERRAIN_SEEN);
    t->ntri = 0;
    t->npool = 1;
    t->nheap = 0;
    t->nleaf = 0;
    r = &t->pool[0];
    r->first = -1; r->level = TERRAIN_LEVELS - 1; r->bx = r->bz = 0; r->mark = 0;
    r->vis = (U8)node_eval(t, v, r->level, 0, 0, &r->key);
    r->key = biased_key(t, r->level, 0, 0, r->key);
    if (!r->vis) return 0;
    tris = TERRAIN_NODE_TRIS;
    if (r->key >= thr) heap_push(t, 0);

    while (t->nheap > 0) {
        id = heap_pop(t);
        if (t->pool[id].first >= 0 || t->pool[id].key < thr) continue;
        n = 0;
        ok = collect(t, id, todo, &n);
        cost = 0;
        if (ok) {
            for (k = 0; k < n; k++)
                cost += (child_count_vis(t, v, &t->pool[todo[k]]) - 1) * TERRAIN_NODE_TRIS;
            if (tris + cost > budget || t->npool + 4 * n > TERRAIN_POOL) ok = 0;
        }
        if (ok) {
            for (k = 0; k < n; k++) t->pool[todo[k]].mark = 0;
            for (k = 0; k < n; k++) do_split(t, v, todo[k], thr);
            tris += cost;
        } else {
            for (k = 0; k < n; k++) t->pool[todo[k]].mark = 0;
            break;      /* the best remaining split does not fit: stop (skipping to a cheaper, worse one
                         * makes the choice flip from frame to frame) */
        }
    }

    /* walk the tree, emit the visible leaves */
    sp = 0;
    stack[sp++] = 0;
    while (sp > 0) {
        TerrainNode *nd = &t->pool[stack[--sp]];
        if (!nd->vis) continue;
        if (nd->first < 0) {
            if (t->ntri + TERRAIN_NODE_TRIS <= TERRAIN_MAX_TRIS) {
                emit_leaf(t, nd);
                t->leaf[t->nleaf++] = node_id(nd->level, nd->bx, nd->bz);
            }
        } else {
            for (q = 0; q < 4; q++) stack[sp++] = nd->first + q;
        }
    }
    /* slow controller: keep the triangle count near the target without chasing it every frame
     * (inside the dead band the threshold stays put, so a steady view gives the same blocks) */
    {
        float ratio = (float)t->ntri / (float)DETAIL_TRIS[t->detail];
        if (ratio > 1.6f)       t->lod_scale *= 1.1f;
        else if (ratio > 1.25f) t->lod_scale *= 1.02f;
        else if (ratio < 0.8f)  t->lod_scale *= 0.985f;
        t->lod_scale = m_clampf(t->lod_scale, 0.15f, 40.0f);
    }
    return t->ntri;
}

#ifndef TERRAIN_NO_GL
/* Selects the blocks and draws all the triangles with three vertex arrays in one call (fast, and
 * the fixed-function pipeline lights and fogs them). Returns the number of triangles. */
int terrain_draw(Terrain *t, const TerrainView *v)
{
    int n = terrain_select(t, v);
    if (n <= 0) return 0;
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, t->pos);
    glNormalPointer(GL_FLOAT, 0, t->nrm);
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, t->col);
    glDrawArrays(GL_TRIANGLES, 0, n * 3);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    return n;
}
#endif
