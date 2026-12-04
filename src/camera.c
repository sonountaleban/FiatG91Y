#include "camera.h"
#include "world.h"

void camera_init(Camera *c, const Aircraft *a)
{
    c->mode = CAM_CHASE;
    camera_default_view(c);
    c->az = c->t_az;
    c->el = c->t_el;
    c->dist = c->t_dist;
    c->look = c->t_look;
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

#define DEF_DIST  19.8f           /* the classic chase offset: 19 m back, 5.5 m up */
#define DEF_EL    0.2810f         /* atan(5.5 / 19) */
#define DEF_LOOK  14.0f           /* the default view looks 14 m ahead of the aircraft */

void camera_default_view(Camera *c)
{
    c->mode = CAM_CHASE;
    c->t_az = 0.0f;
    c->t_el = DEF_EL;
    c->t_dist = DEF_DIST;
    c->t_look = DEF_LOOK;
}

void camera_set_view(Camera *c, float az_deg, float el_deg)
{
    c->mode = CAM_CHASE;
    c->t_az = az_deg * 0.0174533f;
    c->t_el = el_deg * 0.0174533f;
    c->t_look = 0.0f;                         /* inspect views look at the aircraft itself */
}

void camera_zoom(Camera *c, float factor)
{
    c->t_dist = m_clampf(c->t_dist * factor, 8.0f, 90.0f);
}

/* angle difference wrapped to -pi..pi */
static float wrap_pi(float d)
{
    while (d > 3.14159265f) d -= 6.2831853f;
    while (d < -3.14159265f) d += 6.2831853f;
    return d;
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
        Vec3 cr, off, hint, away;
        float ce, se, ca, sa;

        k = 1.0f - m_exp(-dt * 4.0f);
        c->chase_fwd = blend_dir(c->chase_fwd, a->fwd, k);
        k = 1.0f - m_exp(-dt * 2.0f);
        c->chase_up = blend_dir(c->chase_up, a->up, k);

        /* glide to the requested orbit position */
        k = 1.0f - m_exp(-dt * 7.0f);
        c->az += wrap_pi(c->t_az - c->az) * k;
        c->el += (c->t_el - c->el) * k;
        c->dist += (c->t_dist - c->dist) * k;
        c->look += (c->t_look - c->look) * k;

        cr = v3_norm(v3_cross(c->chase_fwd, c->chase_up));
        ce = m_cos(c->el); se = m_sin(c->el);
        ca = m_cos(c->az); sa = m_sin(c->az);
        away = v3_sub(v3_scale(c->chase_fwd, ca), v3_scale(cr, sa));   /* horizontal, away from the camera */
        off = v3_add(v3_scale(away, -ce), v3_scale(c->chase_up, se));
        c->pos = v3_add(a->pos, v3_scale(off, c->dist));
        gh = world_ground_height(c->pos.x, c->pos.z) + 2.5f;
        if (c->pos.y < gh) c->pos.y = gh;           /* never dive under the terrain */

        target = v3_add(a->pos, v3_scale(a->fwd, c->look));
        f = v3_norm(v3_sub(target, c->pos));
        /* screen-up stays perpendicular to the view direction, even looking straight down */
        hint = v3_add(v3_scale(c->chase_up, ce), v3_scale(away, se));
        u = hint;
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
