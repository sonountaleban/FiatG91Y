/* objload.c - reads Wavefront OBJ models (and their MTL colours) into a Mesh.
 *
 * OBJ is a plain-text format every modelling tool (Blender) can export, which is why it is the game's
 * model format: aircraft, vehicles and buildings are data files, not code. The loader reads the file
 * line by line and handles only what the game needs:
 *   v x y z               vertex positions (collected in a table),
 *   vt u v                texture coordinates (kept for later, not used yet),
 *   f a b c ...           faces (indices into the tables; 1-based, or negative = counted from the end),
 *   mtllib / usemtl       material file and the current material,
 * and, in the MTL file, "newmtl" and "Kd r g b" (the diffuse colour). Everything else (normals, smoothing
 * groups, textures, ...) is skipped. Faces get the colour of the material in force when they appear;
 * polygons are cut into triangles as a fan. Normals are recomputed per face by mesh_tri_uv. */
#include <stdlib.h>
#include <string.h>
#include "glh.h"
#include "assets.h"
#include "objload.h"

#define MAX_MATS     128
#define MAX_FACE_V   64          /* most corners of one face that are read */
#define NAME_LEN     64

/* A material is just a name and an 8-bit RGB colour. */
typedef struct Material {
    char name[NAME_LEN];
    unsigned char rgb[3];
} Material;

/* Scratch tables for one load: all vertices and UVs of the file, and its materials. */
typedef struct ObjData {
    Vec3  *v;   int nv, capv;
    float *vt;  int nvt, capvt;     /* 2 floats each */
    Material mat[MAX_MATS];
    int nmat;
} ObjData;

static const unsigned char DEFAULT_RGB[3] = { 190, 190, 190 };

/* ------------------------------------------------------------------ */
/* small parsing helpers                                               */

/* Steps over spaces and tabs. */
static const char *skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\t')
        p++;
    return p;
}

/* Reads one number (strtod accepts "1", "-0.5", "1e-3"...). Returns the position after it, or NULL
 * if there is no number. */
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

/* True if the line starts with the word 'key' followed by a space or tab (so "v" does not match
 * "vt", and "Kd" does not match "Kds"). */
static int keyword(const char *line, const char *key)
{
    size_t n = strlen(key);
    return strncmp(line, key, n) == 0 && (line[n] == ' ' || line[n] == '\t');
}

/* ------------------------------------------------------------------ */
/* MTL                                                                 */

/* Reads the material library named by "mtllib". It is looked up in the same folder as the OBJ file
 * (the folder part of the OBJ name is put in front). Only the diffuse colour Kd (floats 0..1) is used,
 * converted to 8 bits. A missing file is not fatal: faces then get a default grey and a message
 * says so. */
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

/* Index of a material by name, or -1 (the face then gets the default grey). */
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

/* Parses one face corner: "v", "v/vt", "v//vn" or "v/vt/vn". A positive index counts from 1, a negative
 * one from the end of the table so far (-1 = the last vertex defined). The normal index is skipped
 * because the normals are recomputed. Returns the position after the token, or NULL if the token is
 * malformed or the vertex index is out of range (then the whole face is dropped). *ti = -1 if the corner
 * has no texture coordinate. */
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

/* Reads a face line and adds its triangles. Corners 0, i, i+1 for i = 1.. make a fan, which is correct
 * for convex polygons (quads, the usual case). Vertices are scaled here (the 'scale' argument of
 * obj_load). Also grows the bounding box in 'info'. */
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

/* Append to the vertex / UV tables (doubling, starting at 1024). Return 0 if memory ran out. */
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

/* Appends one texture coordinate to the growing list (capacity doubles, starting at 1024). Returns
 * 1 on success, 0 if memory ran out. UVs are kept for later texturing even though meshes are flat coloured. */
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

/* Loads 'name' (relative to the data folder) and APPENDS its triangles to 'out', so several files can
 * be merged into one mesh. 'scale' multiplies every coordinate (1.0 = the file is in metres). The
 * file is read whole and cut into lines in place (each newline is overwritten by a NUL), which
 * needs no extra memory. Returns 1 on success, 0 if the file is missing or contains no faces
 * (both are reported with SDL_Log). 'info' (optional) receives the bounding box and counts. */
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
