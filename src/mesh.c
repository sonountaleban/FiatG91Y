/* mesh.c - the game's one model format in memory: flat-shaded triangles.
 *
 * Every triangle stores its own three vertices (position, normal, UV, colour) instead of sharing
 * vertices through an index list. That costs memory but gives exact flat shading (each face has one
 * normal) and per-face colours, which is how the camouflage and the low-poly look are made. It also
 * makes drawing a single glDrawArrays call over four arrays, which is cheap on software renderers.
 * Meshes are built by the OBJ loader (objload.c), the runway builder (models.c) and, for the terrain,
 * by terrain.c with the same layout. */
#include "glh.h"
#include "mesh.h"

/* An empty mesh, no memory yet. */
void mesh_init(Mesh *m)
{
    m->ntri = 0;
    m->cap = 0;
    m->pos = NULL;
    m->nrm = NULL;
    m->uv = NULL;
    m->col = NULL;
}

/* Releases the arrays and leaves an empty (reusable) mesh. */
void mesh_free(Mesh *m)
{
    SDL_free(m->pos);
    SDL_free(m->nrm);
    SDL_free(m->uv);
    SDL_free(m->col);
    mesh_init(m);
}

/* Doubles the capacity (64 triangles to start) of all four arrays. Returns 0 if memory ran out. */
static int mesh_grow(Mesh *m)
{
    int ncap = m->cap ? m->cap * 2 : 64;
    float *p, *n, *u;
    unsigned char *c;

    p = (float *)SDL_realloc(m->pos, (size_t)ncap * 9 * sizeof(float));
    if (!p) return 0;
    m->pos = p;
    n = (float *)SDL_realloc(m->nrm, (size_t)ncap * 9 * sizeof(float));
    if (!n) return 0;
    m->nrm = n;
    u = (float *)SDL_realloc(m->uv, (size_t)ncap * 6 * sizeof(float));
    if (!u) return 0;
    m->uv = u;
    c = (unsigned char *)SDL_realloc(m->col, (size_t)ncap * 12);
    if (!c) return 0;
    m->col = c;
    m->cap = ncap;
    return 1;
}

/* Adds a triangle with one flat colour and no texture coordinates. */
void mesh_tri(Mesh *m, Vec3 a, Vec3 b, Vec3 c, const unsigned char rgb[3])
{
    mesh_tri_uv(m, a, b, c, NULL, rgb);
}

/* The basic builder everything else uses. The face normal is computed from the winding: the cross
 * product of two edges points out of the face when the vertices are counter-clockwise seen from
 * outside, which is why the models must follow that rule (OpenGL also culls back faces by it). The
 * same normal and colour are stored for all three vertices; alpha is always opaque. UVs are stored
 * for later texturing but are not used yet. If memory runs out the triangle is silently dropped. */
void mesh_tri_uv(Mesh *m, Vec3 a, Vec3 b, Vec3 c, const float *uv, const unsigned char rgb[3])
{
    Vec3 n;
    float *p, *nn, *u;
    unsigned char *k;
    int i;

    if (m->ntri >= m->cap && !mesh_grow(m))
        return;

    n = v3_norm(v3_cross(v3_sub(b, a), v3_sub(c, a)));

    p = m->pos + m->ntri * 9;
    nn = m->nrm + m->ntri * 9;
    u = m->uv + m->ntri * 6;
    k = m->col + m->ntri * 12;

    p[0] = a.x; p[1] = a.y; p[2] = a.z;
    p[3] = b.x; p[4] = b.y; p[5] = b.z;
    p[6] = c.x; p[7] = c.y; p[8] = c.z;
    for (i = 0; i < 3; i++) {
        nn[i * 3 + 0] = n.x;
        nn[i * 3 + 1] = n.y;
        nn[i * 3 + 2] = n.z;
        k[i * 4 + 0] = rgb[0];
        k[i * 4 + 1] = rgb[1];
        k[i * 4 + 2] = rgb[2];
        k[i * 4 + 3] = 255;
    }
    for (i = 0; i < 6; i++)
        u[i] = uv ? uv[i] : 0.0f;
    m->ntri++;
}

/* A quad as two triangles sharing the diagonal a-c. */
void mesh_quad(Mesh *m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, const unsigned char rgb[3])
{
    mesh_tri(m, a, b, c, rgb);
    mesh_tri(m, a, c, d, rgb);
}

/* A six-sided solid from 8 corners (bottom 0..3 then the matching top 4..7, see mesh.h). The comment
 * on each face names its side in the model's axes (+Y up, nose -Z). The corner order inside every
 * mesh_quad call is the counter-clockwise order seen from outside. */
void mesh_hexa(Mesh *m, const Vec3 v[8], const unsigned char rgb[3])
{
    mesh_quad(m, v[4], v[7], v[6], v[5], rgb);  /* top    (+y) */
    mesh_quad(m, v[0], v[1], v[2], v[3], rgb);  /* bottom (-y) */
    mesh_quad(m, v[3], v[2], v[6], v[7], rgb);  /* rear   (+z) */
    mesh_quad(m, v[0], v[4], v[5], v[1], rgb);  /* front  (-z) */
    mesh_quad(m, v[1], v[5], v[6], v[2], rgb);  /* right  (+x) */
    mesh_quad(m, v[0], v[3], v[7], v[4], rgb);  /* left   (-x) */
}

/* Same solid with separate colours for the top, the four sides and the bottom. */
void mesh_hexa3(Mesh *m, const Vec3 v[8], const unsigned char top[3],
                const unsigned char side[3], const unsigned char bottom[3])
{
    mesh_quad(m, v[4], v[7], v[6], v[5], top);
    mesh_quad(m, v[0], v[1], v[2], v[3], bottom);
    mesh_quad(m, v[3], v[2], v[6], v[7], side);
    mesh_quad(m, v[0], v[4], v[5], v[1], side);
    mesh_quad(m, v[1], v[5], v[6], v[2], side);
    mesh_quad(m, v[0], v[3], v[7], v[4], side);
}

/* An axis-aligned box from its centre and half sizes (the 8 corners, then mesh_hexa). */
void mesh_box(Mesh *m, Vec3 c, Vec3 h, const unsigned char rgb[3])
{
    Vec3 v[8];
    v[0] = v3(c.x - h.x, c.y - h.y, c.z - h.z);
    v[1] = v3(c.x + h.x, c.y - h.y, c.z - h.z);
    v[2] = v3(c.x + h.x, c.y - h.y, c.z + h.z);
    v[3] = v3(c.x - h.x, c.y - h.y, c.z + h.z);
    v[4] = v3(c.x - h.x, c.y + h.y, c.z - h.z);
    v[5] = v3(c.x + h.x, c.y + h.y, c.z - h.z);
    v[6] = v3(c.x + h.x, c.y + h.y, c.z + h.z);
    v[7] = v3(c.x - h.x, c.y + h.y, c.z + h.z);
    mesh_hexa(m, v, rgb);
}

/* Draws the mesh with vertex arrays: one glDrawArrays call for all triangles. The caller sets the
 * transform, lighting and fog state. Client states are enabled only for the duration of the call. */
void mesh_draw(const Mesh *m)
{
    if (m->ntri <= 0)
        return;
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, m->pos);
    glNormalPointer(GL_FLOAT, 0, m->nrm);
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, m->col);
    glDrawArrays(GL_TRIANGLES, 0, m->ntri * 3);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
}
