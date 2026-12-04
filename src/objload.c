#include <stdlib.h>
#include <string.h>
#include "glh.h"
#include "assets.h"
#include "objload.h"

#define MAX_MATS     128
#define MAX_FACE_V   64
#define NAME_LEN     64

typedef struct Material {
    char name[NAME_LEN];
    unsigned char rgb[3];
} Material;

typedef struct ObjData {
    Vec3  *v;   int nv, capv;
    float *vt;  int nvt, capvt;     /* 2 floats each */
    Material mat[MAX_MATS];
    int nmat;
} ObjData;

static const unsigned char DEFAULT_RGB[3] = { 190, 190, 190 };

/* ------------------------------------------------------------------ */
/* small parsing helpers                                               */

static const char *skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\t')
        p++;
    return p;
}

static const char *parse_float(const char *p, float *out)
{
    char *end;
    double d;
    p = skip_ws(p);
    d = strtod(p, &end);
    if (end == p)
        return NULL;
    *out = (float)d;
    return end;
}

/* copies the rest of the line (trimmed) into dst */
static void rest_of_line(const char *p, char *dst, int n)
{
    int len;
    p = skip_ws(p);
    len = 0;
    while (p[len] && p[len] != '\n' && p[len] != '\r')
        len++;
    while (len > 0 && (p[len - 1] == ' ' || p[len - 1] == '\t'))
        len--;
    if (len >= n) len = n - 1;
    memcpy(dst, p, (size_t)len);
    dst[len] = '\0';
}

static int keyword(const char *line, const char *key)
{
    size_t n = strlen(key);
    return strncmp(line, key, n) == 0 && (line[n] == ' ' || line[n] == '\t');
}

/* ------------------------------------------------------------------ */
/* MTL                                                                 */

static void load_mtl(ObjData *d, const char *objname, const char *mtlname)
{
    char path[256], dir[256], *buf, *line, *next;
    const char *slash, *p;
    float r, g, b;
    int cur = -1, k;
    size_t n;

    slash = strrchr(objname, '/');
    n = slash ? (size_t)(slash - objname) + 1 : 0;
    if (n >= sizeof(dir)) n = sizeof(dir) - 1;
    memcpy(dir, objname, n);
    dir[n] = '\0';
    SDL_snprintf(path, sizeof(path), "%s%s", dir, mtlname);

    buf = assets_read(path, NULL);
    if (!buf) {
        SDL_Log("OBJ: material file '%s' not found (using grey)", path);
        return;
    }
    for (line = buf; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) { *next = '\0'; next++; }
        p = skip_ws(line);
        if (keyword(p, "newmtl")) {
            if (d->nmat >= MAX_MATS) { cur = -1; continue; }
            cur = d->nmat++;
            rest_of_line(p + 6, d->mat[cur].name, NAME_LEN);
            memcpy(d->mat[cur].rgb, DEFAULT_RGB, 3);
        } else if (keyword(p, "Kd") && cur >= 0) {
            p += 2;
            p = parse_float(p, &r);
            if (p) p = parse_float(p, &g);
            if (p) p = parse_float(p, &b);
            if (p) {
                float c[3];
                c[0] = r; c[1] = g; c[2] = b;
                for (k = 0; k < 3; k++)
                    d->mat[cur].rgb[k] = (unsigned char)(m_clampf(c[k], 0.0f, 1.0f) * 255.0f + 0.5f);
            }
        }
    }
    assets_free(buf);
}

static int find_mat(const ObjData *d, const char *name)
{
    int i;
    for (i = 0; i < d->nmat; i++)
        if (strcmp(d->mat[i].name, name) == 0)
            return i;
    return -1;
}

/* ------------------------------------------------------------------ */
/* faces                                                               */

/* parses one "v", "v/vt", "v//vn" or "v/vt/vn" token; returns end or NULL */
static const char *parse_face_vertex(const char *p, int nv, int nvt, int *vi, int *ti)
{
    char *end;
    long a;

    *vi = -1;
    *ti = -1;
    a = strtol(p, &end, 10);
    if (end == p)
        return NULL;
    *vi = (int)(a > 0 ? a - 1 : nv + a);
    p = end;
    if (*p == '/') {
        p++;
        if (*p != '/') {
            a = strtol(p, &end, 10);
            if (end != p) {
                *ti = (int)(a > 0 ? a - 1 : nvt + a);
                p = end;
            }
        }
        if (*p == '/') {                       /* skip the normal index */
            p++;
            strtol(p, &end, 10);
            p = end;
        }
    }
    if (*vi < 0 || *vi >= nv)
        return NULL;
    if (*ti < 0 || *ti >= nvt)
        *ti = -1;
    return p;
}

static void add_face(ObjData *d, Mesh *out, const char *p, const unsigned char *rgb,
                     float scale, ObjInfo *info)
{
    int vi[MAX_FACE_V], ti[MAX_FACE_V], n = 0, i, k;
    Vec3 a, b, c;
    float uv[6];

    p = skip_ws(p);
    while (*p && *p != '\n' && *p != '\r' && n < MAX_FACE_V) {
        p = parse_face_vertex(p, d->nv, d->nvt, &vi[n], &ti[n]);
        if (!p) return;                        /* malformed face: skip it */
        n++;
        p = skip_ws(p);
    }
    for (i = 1; i + 1 < n; i++) {              /* fan triangulation */
        a = d->v[vi[0]];
        b = d->v[vi[i]];
        c = d->v[vi[i + 1]];
        a = v3_scale(a, scale); b = v3_scale(b, scale); c = v3_scale(c, scale);
        for (k = 0; k < 6; k++) uv[k] = 0.0f;
        if (ti[0] >= 0)     { uv[0] = d->vt[ti[0] * 2];     uv[1] = d->vt[ti[0] * 2 + 1]; }
        if (ti[i] >= 0)     { uv[2] = d->vt[ti[i] * 2];     uv[3] = d->vt[ti[i] * 2 + 1]; }
        if (ti[i + 1] >= 0) { uv[4] = d->vt[ti[i + 1] * 2]; uv[5] = d->vt[ti[i + 1] * 2 + 1]; }
        mesh_tri_uv(out, a, b, c, uv, rgb);
        if (info) {
            Vec3 q[3];
            q[0] = a; q[1] = b; q[2] = c;
            for (k = 0; k < 3; k++) {
                if (info->ntri == 0 && k == 0) { info->bmin = q[0]; info->bmax = q[0]; }
                if (q[k].x < info->bmin.x) info->bmin.x = q[k].x;
                if (q[k].y < info->bmin.y) info->bmin.y = q[k].y;
                if (q[k].z < info->bmin.z) info->bmin.z = q[k].z;
                if (q[k].x > info->bmax.x) info->bmax.x = q[k].x;
                if (q[k].y > info->bmax.y) info->bmax.y = q[k].y;
                if (q[k].z > info->bmax.z) info->bmax.z = q[k].z;
            }
            info->ntri++;
        }
    }
}

/* ------------------------------------------------------------------ */

static int push_vertex(ObjData *d, Vec3 p)
{
    if (d->nv >= d->capv) {
        int nc = d->capv ? d->capv * 2 : 1024;
        Vec3 *nvp = (Vec3 *)SDL_realloc(d->v, (size_t)nc * sizeof(Vec3));
        if (!nvp) return 0;
        d->v = nvp;
        d->capv = nc;
    }
    d->v[d->nv++] = p;
    return 1;
}

static int push_uv(ObjData *d, float u, float v)
{
    if (d->nvt >= d->capvt) {
        int nc = d->capvt ? d->capvt * 2 : 1024;
        float *np = (float *)SDL_realloc(d->vt, (size_t)nc * 2 * sizeof(float));
        if (!np) return 0;
        d->vt = np;
        d->capvt = nc;
    }
    d->vt[d->nvt * 2] = u;
    d->vt[d->nvt * 2 + 1] = v;
    d->nvt++;
    return 1;
}

int obj_load(const char *name, float scale, Mesh *out, ObjInfo *info)
{
    ObjData d;
    ObjInfo local;
    char *buf, *line, *next, tmp[NAME_LEN * 2];
    const char *p;
    const unsigned char *rgb = DEFAULT_RGB;
    float x, y, z;
    int m, first_tri = out->ntri;

    buf = assets_read(name, NULL);
    if (!buf) {
        SDL_Log("OBJ: cannot find '%s' (use --data DIR to point at the data folder)", name);
        return 0;
    }
    memset(&d, 0, sizeof(d));
    if (!info) info = &local;
    memset(info, 0, sizeof(*info));

    for (line = buf; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) { *next = '\0'; next++; }
        p = skip_ws(line);
        if (p[0] == 'v' && (p[1] == ' ' || p[1] == '\t')) {
            p = parse_float(p + 1, &x);
            if (p) p = parse_float(p, &y);
            if (p) p = parse_float(p, &z);
            if (p) push_vertex(&d, v3(x, y, z));
        } else if (p[0] == 'v' && p[1] == 't' && (p[2] == ' ' || p[2] == '\t')) {
            p = parse_float(p + 2, &x);
            if (p) p = parse_float(p, &y);
            if (p) push_uv(&d, x, y);
        } else if (p[0] == 'f' && (p[1] == ' ' || p[1] == '\t')) {
            add_face(&d, out, p + 1, rgb, scale, info);
        } else if (keyword(p, "mtllib")) {
            rest_of_line(p + 6, tmp, sizeof(tmp));
            load_mtl(&d, name, tmp);
        } else if (keyword(p, "usemtl")) {
            rest_of_line(p + 6, tmp, sizeof(tmp));
            m = find_mat(&d, tmp);
            rgb = m >= 0 ? d.mat[m].rgb : DEFAULT_RGB;
        }
    }
    info->nmat = d.nmat;
    SDL_free(d.v);
    SDL_free(d.vt);
    assets_free(buf);
    if (out->ntri == first_tri) {
        SDL_Log("OBJ: '%s' contains no faces", name);
        return 0;
    }
    DBG(("OBJ %s: %d tris, %d materials, size %.1f x %.1f x %.1f m", name, info->ntri, info->nmat,
         (double)(info->bmax.x - info->bmin.x), (double)(info->bmax.y - info->bmin.y),
         (double)(info->bmax.z - info->bmin.z)));
    return 1;
}
