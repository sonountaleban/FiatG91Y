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
    /* orbit around the aircraft (chase mode), radians / metres; the t_ values are the
     * targets the camera glides to */
    float az, el, dist, look;
    float t_az, t_el, t_dist, t_look;
} Camera;

void camera_init(Camera *c, const Aircraft *a);
void camera_next_mode(Camera *c);
/* Orbit position seen from the aircraft: az 0 = behind, 90 = right side, 180 = in front;
 * el = degrees above the horizon of the aircraft. Switches to the chase camera. */
void camera_set_view(Camera *c, float az_deg, float el_deg);
void camera_default_view(Camera *c);                 /* the normal chase view */
void camera_zoom(Camera *c, float factor);           /* multiplies the orbit distance */
void camera_update(Camera *c, const Aircraft *a, float dt);
/* Column-major 4x4 matrices for glMultMatrixf. */
void camera_view_matrix(const Camera *c, float m[16]);       /* rotation + translation */
void camera_rotation_matrix(const Camera *c, float m[16]);   /* rotation only (sky) */

#endif
