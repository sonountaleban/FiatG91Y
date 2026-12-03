/* camera.h - chase and cockpit cameras with a free orientation (roll included). */
#ifndef CAMERA_H
#define CAMERA_H

#include "vmath.h"
#include "flight.h"

typedef enum CamMode {
    CAM_CHASE,
    CAM_COCKPIT,
    CAM_MODES
} CamMode;

typedef struct Camera {
    int  mode;
    Vec3 pos;
    Vec3 fwd, up, right;      /* orthonormal, right = fwd x up */
    Vec3 chase_fwd, chase_up; /* smoothed attitude the chase camera follows */
} Camera;

void camera_init(Camera *c, const Aircraft *a);
void camera_next_mode(Camera *c);
void camera_update(Camera *c, const Aircraft *a, float dt);
/* Column-major 4x4 matrices for glMultMatrixf. */
void camera_view_matrix(const Camera *c, float m[16]);       /* rotation + translation */
void camera_rotation_matrix(const Camera *c, float m[16]);   /* rotation only (sky) */

#endif
