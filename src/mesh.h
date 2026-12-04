/* mesh.h - flat-shaded triangle soup. Every triangle owns its 3 vertices
 * (position, face normal, UV, RGBA colour), so flat shading is exact and
 * texture coordinates are ready for later (UVs are stored but unused for now).
 * Model convention: +Y up, nose points to -Z, units are metres. */
#ifndef MESH_H
#define MESH_H

#include "vmath.h"

typedef struct Mesh {
    int ntri;
    int cap;
    float *pos;            /* 9 floats per triangle */
    float *nrm;            /* 9 floats per triangle */
    float *uv;             /* 6 floats per triangle */
    unsigned char *col;    /* 12 bytes per triangle (RGBA x3) */
} Mesh;

void mesh_init(Mesh *m);
void mesh_free(Mesh *m);

/* Triangle with counter-clockwise winding seen from outside. */
void mesh_tri(Mesh *m, Vec3 a, Vec3 b, Vec3 c, const unsigned char rgb[3]);
/* Same with per-vertex texture coordinates: uv = {ua,va, ub,vb, uc,vc} (NULL = zeros). */
void mesh_tri_uv(Mesh *m, Vec3 a, Vec3 b, Vec3 c, const float *uv, const unsigned char rgb[3]);
/* Quad a,b,c,d (CCW) -> triangles (a,b,c) and (a,c,d). */
void mesh_quad(Mesh *m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, const unsigned char rgb[3]);
/* Hexahedron. Corners 0..3 = bottom face in the order (-x,-z) (+x,-z) (+x,+z)
 * (-x,+z); 4..7 = the matching top corners. Tapered/swept shapes are fine as
 * long as that topology is kept. */
void mesh_hexa(Mesh *m, const Vec3 v[8], const unsigned char rgb[3]);
void mesh_box(Mesh *m, Vec3 centre, Vec3 half, const unsigned char rgb[3]);
/* Hexahedron with separate colours for the top (+y), the sides and the bottom
 * (-y): handy for camouflage (dark upper surfaces, light undersides). */
void mesh_hexa3(Mesh *m, const Vec3 v[8], const unsigned char top[3],
                const unsigned char side[3], const unsigned char bottom[3]);

void mesh_draw(const Mesh *m);

#endif
