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
    float x, mx = 0, sum = 0, peakx = 0, peaky = 0, peakz = 0;

    if (!terrain_generate(&t, 1UL)) { printf("gen failed\n"); return 1; }
    printf("generate: %.2f s\n", (double)(clock() - c0) / CLOCKS_PER_SEC);
    c0 = clock();
    terrain_make_current(&t);
    memset(hist, 0, sizeof(hist));
    for (i = 0; i < TERRAIN_N * TERRAIN_N; i += 7) {
        float h = t.h[i] * t.scale;
        hist[(int)(h / 250.0f) > 9 ? 9 : (int)(h / 250.0f)]++;
        sum += 1;
        if (h > mx) { mx = h; peakx = (float)(i % TERRAIN_N - TERRAIN_N / 2) * TERRAIN_CELL; peakz = (float)(i / TERRAIN_N - TERRAIN_N / 2) * TERRAIN_CELL; peaky = 0; }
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
            for (x = 0; x < 24; x++) {
                Vec3 eye;
                if (x < 12) {
                    eye = v3(-3000.0f + 900.0f * x, 60.0f + 400.0f * (x - 4 > 0 ? x - 4 : 0), 1200.0f - 500.0f * x);
                    view(&v, eye, 0.5f * x, -0.05f * x);
                } else {                         /* looking at the highest peak from 4 distances, low and high */
                    float dist = 4000.0f * (float)(1 << ((int)x % 4)), alt = ((int)x % 8) < 4 ? 200.0f : 3500.0f;
                    eye = v3(peakx - dist * 0.7f, peaky + alt, peakz + dist * 0.7f);
                    view(&v, eye, 0.7854f, -0.05f);
                    eye.y = terrain_height(eye.x, eye.z) + alt;
                    v.eye = eye;
                }
                for (i = 0; i < 200; i++) terrain_select(&t, &v);          /* let the controller settle */
                if (t.ntri > worst) worst = t.ntri;
                wsum += t.ntri; nn++;
                if (t.ntri > maxt) maxt = t.ntri;
                nviews++;
                if (r == 1 && d == 2 && ((int)x % 4) == 0) bad += cracks(&t);
            }
            printf("range %-9s detail %-4s: target %d, limit %d, worst %d, mean %d (settled)\n", terrain_range_name(r),
                   terrain_detail_name(d), terrain_detail_tris(d), terrain_detail_limit(d), worst, wsum / nn);
        }
    }
    {   /* stability: static view must not change; flight path: count leaves that come back within 10 frames */
        static unsigned long hist[10][TERRAIN_POOL];
        int hn[10], f, a, b, k, changed = 0, total = 0, flips = 0, stat_changes = 0, tmin = 99999, tmax = 0;
        memset(hn, 0, sizeof(hn));
        terrain_set_range(&t, 3); terrain_set_detail(&t, 3);
        view(&v, v3(6000.0f, terrain_height(6000.0f, -9000.0f) + 250.0f, -9000.0f), 0.5f, -0.1f);
        for (f = 0; f < 200; f++) terrain_select(&t, &v);    /* settle the controller */
        for (f = 0; f < 30; f++) {                       /* static view */
            terrain_select(&t, &v);
            if (f > 0) for (a = 0; a < t.nleaf; a++) {
                for (b = 0; b < hn[0]; b++) if (hist[0][b] == t.leaf[a]) break;
                if (b == hn[0]) stat_changes++;
            }
            for (k = 9; k > 0; k--) { memcpy(hist[k], hist[k - 1], sizeof(hist[0])); hn[k] = hn[k - 1]; }
            memcpy(hist[0], t.leaf, sizeof(unsigned long) * (size_t)t.nleaf); hn[0] = t.nleaf;
        }
        memset(hn, 0, sizeof(hn));
        for (f = 0; f < 900; f++) {                      /* curved flight at 250 m/s, 60 fps */
            float ang = 0.004f * (float)f, px = -8000.0f + 250.0f * (float)f / 60.0f, pz = 3000.0f * m_sin(ang);
            Vec3 eye = v3(px, terrain_height(px, pz) + 150.0f + 100.0f * m_sin(ang * 3.0f), pz);
            view(&v, eye, 0.4f * m_sin(ang * 2.0f), -0.04f);
            terrain_select(&t, &v);
            if (t.ntri < tmin) tmin = t.ntri;
            if (t.ntri > tmax) tmax = t.ntri;
            if (f > 0) {
                for (a = 0; a < t.nleaf; a++) {
                    for (b = 0; b < hn[0]; b++) if (hist[0][b] == t.leaf[a]) break;
                    if (b == hn[0]) {
                        changed++;
                        for (k = 1; k < 10 && !(b < hn[k]); k++) ;
                        for (k = 1; k < 10; k++) {
                            for (b = 0; b < hn[k]; b++) if (hist[k][b] == t.leaf[a]) break;
                            if (b < hn[k]) { flips++; break; }
                        }
                    }
                }
                total += t.nleaf;
            }
            for (k = 9; k > 0; k--) { memcpy(hist[k], hist[k - 1], sizeof(hist[0])); hn[k] = hn[k - 1]; }
            memcpy(hist[0], t.leaf, sizeof(unsigned long) * (size_t)t.nleaf); hn[0] = t.nleaf;
        }
        printf("static view: %d leaf changes in 29 frames; flight: %d new leaves of %d (%.2f%%/frame), %d came back within 10 frames; triangles %d..%d\n",
               stat_changes, changed, total, 100.0 * changed / total, flips, tmin, tmax);
    }
    {   /* switching the detail level: the count must move smoothly and never overshoot the limit */
        int from, to, f, tmin, tmax, lim_hit = 0;
        int pairs[4][2] = { {0, 3}, {3, 0}, {1, 2}, {2, 3} };
        for (i = 0; i < 4; i++) {
            from = pairs[i][0]; to = pairs[i][1];
            terrain_set_detail(&t, from);
            view(&v, v3(-2000.0f, terrain_height(-2000.0f, 3000.0f) + 400.0f, 3000.0f), 0.8f, -0.1f);
            for (f = 0; f < 300; f++) terrain_select(&t, &v);
            tmin = tmax = t.ntri;
            lim_hit = 0;
            terrain_set_detail(&t, to);
            for (f = 0; f < 300; f++) {
                terrain_select(&t, &v);
                if (t.ntri < tmin) tmin = t.ntri;
                if (t.ntri > tmax) tmax = t.ntri;
                if (t.ntri >= terrain_detail_limit(to) - TERRAIN_NODE_TRIS) lim_hit++;
            }
            printf("detail %s -> %s: count range during switch %d..%d, settled %d (target %d), limit hit %d frames\n",
                   terrain_detail_name(from), terrain_detail_name(to), tmin, tmax, t.ntri, terrain_detail_tris(to), lim_hit);
        }
    }
    printf("max tris in any view: %d (limit %d); crack count: %d\n", maxt, TERRAIN_MAX_TRIS, bad);
    terrain_free(&t);
    return 0;
}
