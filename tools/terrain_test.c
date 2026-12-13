/* terrain_test.c - headless checks for terrain.c (no OpenGL).
 * gcc -std=c89 -O2 -DTERRAIN_NO_GL -Isrc tools/terrain_test.c src/terrain.c src/vmath.c -lm -o terrain_test */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "terrain.h"

static void view(TerrainView *v, Vec3 eye, float yaw, float pitch)
{
    float cp = m_cos(pitch), sp = m_sin(pitch);
    v->eye = eye;
    v->fwd = v3(m_sin(yaw) * cp, sp, -m_cos(yaw) * cp);
    v->right = v3_norm(v3_cross(v->fwd, v3(0, 1, 0)));
    v->up = v3_cross(v->right, v->fwd);
    v->tan_v = 0.57735f; v->aspect = 1.333f; v->vp_h = 480;
}

static int cracks(const Terrain *t)
{
    int i, j, k, bad = 0, n = t->ntri;
    for (i = 0; i < n * 3; i++) {                       /* vertex i */
        const float *p = t->pos + i * 3;
        for (j = 0; j < n; j++) {
            for (k = 0; k < 3; k++) {
                const float *a = t->pos + (j * 3 + k) * 3, *b = t->pos + (j * 3 + (k + 1) % 3) * 3;
                float dx = b[0] - a[0], dz = b[2] - a[2], l2 = dx * dx + dz * dz, u, ex, ez, y;
                if (l2 < 1e-3f) continue;
                u = ((p[0] - a[0]) * dx + (p[2] - a[2]) * dz) / l2;
                if (u <= 0.001f || u >= 0.999f) continue;
                ex = a[0] + dx * u - p[0]; ez = a[2] + dz * u - p[2];
                if (ex * ex + ez * ez > 0.0001f) continue;
                y = a[1] + (b[1] - a[1]) * u;
                if (y - p[1] > 0.02f || p[1] - y > 0.02f) bad++;
            }
        }
    }
    return bad;
}

int main(int argc, char **argv)
{
    static Terrain t, t2;
    clock_t c0 = clock();
    int r, d, i, hist[10], maxt = 0, bad = 0, nviews = 0;
    TerrainView v;
    float x, mx = 0, sum = 0;

    if (!terrain_generate(&t, 1UL)) { printf("gen failed\n"); return 1; }
    printf("generate: %.2f s\n", (double)(clock() - c0) / CLOCKS_PER_SEC);
    c0 = clock();
    terrain_make_current(&t);
    memset(hist, 0, sizeof(hist));
    for (i = 0; i < TERRAIN_N * TERRAIN_N; i += 7) {
        float h = t.h[i] * t.scale;
        hist[(int)(h / 250.0f) > 9 ? 9 : (int)(h / 250.0f)]++;
        sum += 1; if (h > mx) mx = h;
    }
    printf("max %.0f m; share per 250 m band:", mx);
    for (i = 0; i < 10; i++) printf(" %.1f%%", 100.0 * hist[i] / sum);
    printf("\n");
    printf("height at runway %.2f, at 5km %.2f\n", terrain_height(0, 0), terrain_height(5000, 0));

    if (argc > 1 && !strcmp(argv[1], "files")) {
        if (!terrain_save(&t, "/tmp/t.map") || !terrain_save_bmp(&t, "/tmp/t.bmp")) { printf("save failed\n"); return 1; }
        if (!terrain_load(&t2, "/tmp/t.map")) { printf("load failed\n"); return 1; }
        printf("load identical: %s\n", memcmp(t.h, t2.h, (size_t)TERRAIN_N * TERRAIN_N * 2) == 0 ? "yes" : "NO");
        terrain_free(&t2);
    }

    printf("pyramid+alloc time incl. above: %.2f s\n", (double)(clock() - c0) / CLOCKS_PER_SEC);
    for (r = 0; r < TERRAIN_RANGES; r++) {
        for (d = 0; d < TERRAIN_DETAILS; d++) {
            int worst = 0, wsum = 0, nn = 0;
            terrain_set_range(&t, r); terrain_set_detail(&t, d);
            for (x = 0; x < 12; x++) {
                Vec3 eye = v3(-3000.0f + 900.0f * x, 60.0f + 400.0f * (x - 4 > 0 ? x - 4 : 0), 1200.0f - 500.0f * x);
                view(&v, eye, 0.5f * x, -0.05f * x);
                terrain_select(&t, &v);
                if (t.ntri > worst) worst = t.ntri;
                wsum += t.ntri; nn++;
                if (t.ntri > maxt) maxt = t.ntri;
                nviews++;
                if (r == 1 && d == 2 && ((int)x % 4) == 0) bad += cracks(&t);
            }
            printf("range %-9s detail %-4s: budget %d, worst %d, mean %d\n", terrain_range_name(r),
                   terrain_detail_name(d), terrain_detail_tris(d), worst, wsum / nn);
        }
    }
    {   /* stability: fly a curved path at 250 m/s, 60 fps; count leaves that were not drawn last frame */
        unsigned long prev[TERRAIN_POOL];
        int np = 0, f, a, b, changed = 0, total = 0, flips = 0, since[TERRAIN_POOL * 2];
        terrain_set_range(&t, 3); terrain_set_detail(&t, 3);
        for (f = 0; f < 900; f++) {
            float ang = 0.004f * (float)f, px = -8000.0f + 250.0f * (float)f / 60.0f * 1.0f, pz = 3000.0f * m_sin(ang);
            Vec3 eye = v3(px, terrain_height(px, pz) + 150.0f + 100.0f * m_sin(ang * 3.0f), pz);
            view(&v, eye, 0.4f * m_sin(ang * 2.0f), -0.04f);
            terrain_select(&t, &v);
            if (f > 0) {
                for (a = 0; a < t.nleaf; a++) {
                    for (b = 0; b < np; b++) if (prev[b] == t.leaf[a]) break;
                    if (b == np) changed++;
                }
                total += t.nleaf;
            }
            np = t.nleaf;
            memcpy(prev, t.leaf, sizeof(unsigned long) * (size_t)np);
        }
        (void)since; (void)flips;
        printf("stability: %d of %d drawn leaves per run were new (%.2f%% per frame)\n", changed, total, 100.0 * changed / total);
    }
    printf("max tris in any view: %d (limit %d); crack count: %d\n", maxt, TERRAIN_MAX_TRIS, bad);
    terrain_free(&t);
    return 0;
}
