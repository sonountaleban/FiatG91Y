/* objload.h - Wavefront OBJ (+ MTL) loader for flat-shaded meshes.
 *
 * Supported: v, vt, f (any polygon is fan-triangulated; v, v/vt, v//vn, v/vt/vn;
 * negative indices), usemtl/mtllib, Kd colours from the .mtl. Normals in the file
 * are ignored (flat shading recomputes them per face), so the winding must be
 * counter-clockwise seen from outside - which is what Blender exports.
 *
 * Blender export settings: Forward = -Z, Up = Y (the defaults), Scale 1.0 (metres),
 * Triangulate Faces optional, Write Materials on. Model axes: +Y up, nose -Z. */
#ifndef OBJLOAD_H
#define OBJLOAD_H

#include "mesh.h"

typedef struct ObjInfo {
    Vec3 bmin, bmax;      /* bounding box of the loaded geometry (after scaling) */
    int  ntri;
    int  nmat;
} ObjInfo;

/* name is relative to the data folder, e.g. "aircraft/g91y.obj". The mesh is
 * appended to *out (initialise it with mesh_init first). info may be NULL.
 * Returns 1 on success, 0 if the file is missing or has no faces. */
int obj_load(const char *name, float scale, Mesh *out, ObjInfo *info);

#endif
