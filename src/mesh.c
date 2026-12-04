#include "glh.h"
#include "mesh.h"

void mesh_init(Mesh *m)
{
    m->ntri = 0;
    m->cap = 0;
    m->pos = NULL;
    m->nrm = NULL;
    m->uv = NULL;
    m->col = NULL;
}

void mesh_free(Mesh *m)
{
    SDL_free(m->pos);
    SDL_free(m->nrm);
    SDL_free(m->uv);
    SDL_free(m->col);
    mesh_init(m);
}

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

void mesh_tri(Mesh *m, Vec3 a, Vec3 b, Vec3 c, const unsigned char rgb[3])
{
    mesh_tri_uv(m, a, b, c, NULL, rgb);
}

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

void mesh_quad(Mesh *m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, const unsigned char rgb[3])
{
    mesh_tri(m, a, b, c, rgb);
    mesh_tri(m, a, c, d, rgb);
}

void mesh_hexa(Mesh *m, const Vec3 v[8], const unsigned char rgb[3])
{
    mesh_quad(m, v[4], v[7], v[6], v[5], rgb);  /* top    (+y) */
    mesh_quad(m, v[0], v[1], v[2], v[3], rgb);  /* bottom (-y) */
    mesh_quad(m, v[3], v[2], v[6], v[7], rgb);  /* rear   (+z) */
    mesh_quad(m, v[0], v[4], v[5], v[1], rgb);  /* front  (-z) */
    mesh_quad(m, v[1], v[5], v[6], v[2], rgb);  /* right  (+x) */
    mesh_quad(m, v[0], v[3], v[7], v[4], rgb);  /* left   (-x) */
}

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
