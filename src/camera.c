#include "camera.h"
#include "world.h"

void camera_init(Camera *c, const Aircraft *a)
{
    c->mode = CAM_CHASE;
    c->chase_fwd = a->fwd;
    c->chase_up = a->up;
    c->pos = a->pos;
    c->fwd = a->fwd;
    c->up = a->up;
    c->right = a->right;
    camera_update(c, a, 0.0f);
}

void camera_next_mode(Camera *c)
{
    c->mode = (c->mode + 1) % CAM_MODES;
}

static Vec3 blend_dir(Vec3 cur, Vec3 target, float k)
{
    return v3_norm(v3_add(v3_scale(cur, 1.0f - k), v3_scale(target, k)));
}

void camera_update(Camera *c, const Aircraft *a, float dt)
{
    Vec3 target, f, u, r;
    float gh, k;

    if (c->mode == CAM_COCKPIT) {
        c->pos = aircraft_point(a, v3(0.0f, 0.78f, -1.7f));
        f = a->fwd;
        u = a->up;
    } else {
        /* follow the aircraft's attitude with a little lag: the view trails
         * behind in turns and pitch changes */
        k = 1.0f - m_exp(-dt * 4.0f);
        c->chase_fwd = blend_dir(c->chase_fwd, a->fwd, k);
        k = 1.0f - m_exp(-dt * 2.0f);
        c->chase_up = blend_dir(c->chase_up, a->up, k);

        c->pos = v3_add(a->pos, v3_add(v3_scale(c->chase_fwd, -19.0f),
                                       v3_scale(c->chase_up, 5.5f)));
        gh = world_ground_height(c->pos.x, c->pos.z) + 2.5f;
        if (c->pos.y < gh) c->pos.y = gh;           /* never dive under the terrain */

        target = v3_add(a->pos, v3_scale(a->fwd, 14.0f));
        f = v3_norm(v3_sub(target, c->pos));
        u = c->chase_up;
    }
    r = v3_norm(v3_cross(f, u));
    u = v3_cross(r, f);
    c->fwd = f;
    c->up = u;
    c->right = r;
}

void camera_rotation_matrix(const Camera *c, float m[16])
{
    m[0] = c->right.x; m[4] = c->right.y; m[8]  = c->right.z; m[12] = 0.0f;
    m[1] = c->up.x;    m[5] = c->up.y;    m[9]  = c->up.z;    m[13] = 0.0f;
    m[2] = -c->fwd.x;  m[6] = -c->fwd.y;  m[10] = -c->fwd.z;  m[14] = 0.0f;
    m[3] = 0.0f;       m[7] = 0.0f;       m[11] = 0.0f;       m[15] = 1.0f;
}

void camera_view_matrix(const Camera *c, float m[16])
{
    camera_rotation_matrix(c, m);
    m[12] = -v3_dot(c->right, c->pos);
    m[13] = -v3_dot(c->up, c->pos);
    m[14] = v3_dot(c->fwd, c->pos);
}
