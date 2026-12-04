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

/* ------------------------------------------------------------------ */
/* terrain                                                             */

#define T_CELLS 128
#define T_SIZE  96.0f
#define T_CHUNK (T_CELLS / TERRAIN_CHUNKS_SIDE)       /* cells per chunk side */

float terrain_height(float x, float z)
{
    float dz, d, flat, h, t;

    /* flat airfield: distance to the runway segment (x = 0, z = -1100..1100) */
    dz = m_fabs(z) - 1100.0f;
    if (dz < 0.0f) dz = 0.0f;
    d = m_sqrt(x * x + dz * dz);
    flat = m_smooth(300.0f, 1500.0f, d);

    h = 4.0f * m_sin(x * 0.011f) * m_cos(z * 0.013f)
      + 2.0f * m_sin(x * 0.037f + z * 0.021f);        /* low dunes */

    t = m_sin(x * 0.0021f + 0.6f) * m_sin(z * 0.0017f - 0.4f);
    if (t < 0.0f) t = 0.0f;
    h += t * t * 170.0f;                              /* mountain masses */

    t = m_sin(x * 0.0007f + 1.3f) * m_sin(z * 0.0009f + 0.2f);
    if (t < 0.0f) t = 0.0f;
    h += t * t * 260.0f;                              /* big ranges */

    t = m_sin(x * 0.0009f - z * 0.0013f + 2.0f);
    if (t < 0.3f) t = 0.3f;
    h += (t - 0.3f) * 60.0f;                          /* long low ridges */

    return flat * h;
}

static void terrain_tri(Mesh *m, Vec3 a, Vec3 b, Vec3 c, int ix, int iz, int tri)
{
    U8 col[3];
    int cc[3], base, noise, k, val;
    float ha, ny;
    Vec3 n;

    n = v3_norm(v3_cross(v3_sub(b, a), v3_sub(c, a)));
    ny = n.y;
    ha = (a.y + b.y + c.y) / 3.0f;

    cc[0] = 198; cc[1] = 168; cc[2] = 118;            /* sand */
    if (ha > 30.0f) {                                 /* rock at altitude */
        base = (int)(m_smooth(30.0f, 120.0f, ha) * 100.0f);
        cc[0] += (128 - cc[0]) * base / 100;
        cc[1] += (112 - cc[1]) * base / 100;
        cc[2] += (98  - cc[2]) * base / 100;
    }
    if (ny < 0.88f) {                                 /* and on slopes */
        base = (int)(m_clampf((0.88f - ny) / 0.25f, 0.0f, 1.0f) * 100.0f);
        cc[0] += (118 - cc[0]) * base / 100;
        cc[1] += (104 - cc[1]) * base / 100;
        cc[2] += (92  - cc[2]) * base / 100;
    }
    noise = ((ix * 73 + iz * 151 + tri * 37) % 13 - 6) * 2;
    for (k = 0; k < 3; k++) {
        val = cc[k] + noise;
        if (val < 0) val = 0;
        if (val > 255) val = 255;
        col[k] = (U8)val;
    }
    mesh_tri(m, a, b, c, col);
}

void terrain_build(Terrain *t)
{
    static float hgt[T_CELLS + 1][T_CELLS + 1];
    int ix, iz, cxi, czi, d, idx;
    float x0, z0, x1, z1, half;
    Vec3 p00, p10, p11, p01;

    half = T_CELLS * 0.5f;
    for (iz = 0; iz <= T_CELLS; iz++)
        for (ix = 0; ix <= T_CELLS; ix++)
            hgt[iz][ix] = terrain_height(((float)ix - half) * T_SIZE,
                                         ((float)iz - half) * T_SIZE);

    t->total_tris = 0;
    t->radius = (float)T_CHUNK * T_SIZE * 0.7072f + 300.0f;
    for (czi = 0; czi < TERRAIN_CHUNKS_SIDE; czi++) {
        for (cxi = 0; cxi < TERRAIN_CHUNKS_SIDE; cxi++) {
            idx = czi * TERRAIN_CHUNKS_SIDE + cxi;
            mesh_init(&t->chunk[idx]);
            t->cx[idx] = ((float)(cxi * T_CHUNK) + T_CHUNK * 0.5f - half) * T_SIZE;
            t->cz[idx] = ((float)(czi * T_CHUNK) + T_CHUNK * 0.5f - half) * T_SIZE;
            for (iz = czi * T_CHUNK; iz < (czi + 1) * T_CHUNK; iz++) {
                for (ix = cxi * T_CHUNK; ix < (cxi + 1) * T_CHUNK; ix++) {
                    x0 = ((float)ix - half) * T_SIZE;
                    z0 = ((float)iz - half) * T_SIZE;
                    x1 = x0 + T_SIZE;
                    z1 = z0 + T_SIZE;
                    p00 = v3(x0, hgt[iz][ix],         z0);
                    p10 = v3(x1, hgt[iz][ix + 1],     z0);
                    p11 = v3(x1, hgt[iz + 1][ix + 1], z1);
                    p01 = v3(x0, hgt[iz + 1][ix],     z1);
                    for (d = 0; d < 2; d++) {
                        if (((ix + iz) & 1) == 0) {   /* alternate the diagonal */
                            if (d == 0) terrain_tri(&t->chunk[idx], p00, p01, p11, ix, iz, d);
                            else        terrain_tri(&t->chunk[idx], p00, p11, p10, ix, iz, d);
                        } else {
                            if (d == 0) terrain_tri(&t->chunk[idx], p00, p01, p10, ix, iz, d);
                            else        terrain_tri(&t->chunk[idx], p10, p01, p11, ix, iz, d);
                        }
                    }
                }
            }
            t->total_tris += t->chunk[idx].ntri;
        }
    }
}

void terrain_free(Terrain *t)
{
    int i;
    for (i = 0; i < TERRAIN_NCHUNKS; i++)
        mesh_free(&t->chunk[i]);
}

int terrain_draw(const Terrain *t, Vec3 eye, Vec3 fwd, float max_dist)
{
    int i, tris = 0;
    float wx, wz, dist, along, cosang, margin;
    Vec3 w;

    for (i = 0; i < TERRAIN_NCHUNKS; i++) {
        wx = t->cx[i] - eye.x;
        wz = t->cz[i] - eye.z;
        w = v3(wx, 0.0f - eye.y, wz);
        dist = v3_len(w);
        if (dist - t->radius > max_dist)
            continue;                                   /* beyond the fog */
        if (dist > t->radius) {                         /* outside: test against the view cone */
            along = v3_dot(w, fwd);
            cosang = along / dist;
            margin = m_asin(t->radius / dist);
            if (cosang < m_cos(1.10f + margin))         /* cone half-angle ~63 deg */
                continue;
        }
        mesh_draw(&t->chunk[i]);
        tris += t->chunk[i].ntri;
    }
    return tris;
}
