#include "flight.h"
#include "world.h"

#define GRAVITY 9.81f
#define RHO0    1.225f

/* ------------------------------------------------------------------ */
/* helpers                                                             */

Vec3 aircraft_point(const Aircraft *a, Vec3 b)
{
    Vec3 p = a->pos;
    p = v3_add(p, v3_scale(a->right, b.x));
    p = v3_add(p, v3_scale(a->up, b.y));
    p = v3_add(p, v3_scale(a->fwd, -b.z));
    return p;
}

void aircraft_matrix(const Aircraft *a, float m[16])
{
    m[0] = a->right.x; m[1] = a->right.y; m[2] = a->right.z; m[3] = 0.0f;
    m[4] = a->up.x;    m[5] = a->up.y;    m[6] = a->up.z;    m[7] = 0.0f;
    m[8] = -a->fwd.x;  m[9] = -a->fwd.y;  m[10] = -a->fwd.z; m[11] = 0.0f;
    m[12] = a->pos.x;  m[13] = a->pos.y;  m[14] = a->pos.z;  m[15] = 1.0f;
}

/* Rotate vector a towards vector b by ang: a' = a cos + b sin, b' = b cos - a sin.
 * pitch up = (fwd, up), roll right = (up, right), yaw right = (fwd, right). */
static void rotate_pair(Vec3 *a, Vec3 *b, float ang)
{
    float c = m_cos(ang), s = m_sin(ang);
    Vec3 na = v3_add(v3_scale(*a, c), v3_scale(*b, s));
    Vec3 nb = v3_sub(v3_scale(*b, c), v3_scale(*a, s));
    *a = na;
    *b = nb;
}

static void orthonormalize(Aircraft *a)
{
    a->fwd = v3_norm(a->fwd);
    a->right = v3_norm(v3_cross(a->fwd, a->up));
    a->up = v3_cross(a->right, a->fwd);
}

void aircraft_init(Aircraft *a, const AircraftDef *def, Vec3 pos, float heading)
{
    float lowest = 0.0f;
    int i;

    a->def = def;
    a->fwd = v3(m_sin(heading), 0.0f, -m_cos(heading));
    a->up = v3(0.0f, 1.0f, 0.0f);
    a->right = v3_cross(a->fwd, a->up);
    for (i = 0; i < def->ngear; i++)
        if (def->gear[i].y < lowest) lowest = def->gear[i].y;
    a->pos = v3(pos.x, world_ground_height(pos.x, pos.z) - lowest, pos.z);
    a->vel = v3(0.0f, 0.0f, 0.0f);
    a->throttle = 0.0f;
    a->gear_down = 1;
    a->on_ground = 1;
    a->crashed = 0;
    a->crash_reason = "";
    a->speed = a->alpha = a->beta = a->g_load = a->agl = a->vsi = 0.0f;
    a->stalled = 0;
    a->stall_lock = 0;
}

static void crash(Aircraft *a, const char *why)
{
    if (a->crashed) return;
    a->crashed = 1;
    a->crash_reason = why;
    a->vel = v3(0.0f, 0.0f, 0.0f);
}

/* ------------------------------------------------------------------ */
/* ground contact: wheels, friction, brakes, steering, crash tests     */

static void resolve_ground(Aircraft *a, const Controls *c, float dt, float lift_frac)
{
    const AircraftDef *d = a->def;
    float pen[MAX_GEAR], maxpen, pen_m, delta, gap, ang, wow, track, wb;
    float vn, vlong, vlat, dv, steer, vh;
    int i, j, iter, was = a->on_ground, touching = 0;
    Vec3 p, n, fh, rh;

    /* crash points: anything other than the wheels touching the ground or an object */
    for (j = 0; j < d->nhit; j++) {
        p = aircraft_point(a, d->hit[j]);
        if (world_ground_height(p.x, p.z) - p.y > 0.05f) { crash(a, "Hit the ground"); return; }
        if (world_point_solid(p)) { crash(a, "Collided with an object"); return; }
    }
    for (i = 0; i < d->ngear; i++) {
        p = aircraft_point(a, d->gear[i]);
        if (world_point_solid(p)) { crash(a, "Collided with an object"); return; }
    }

    a->on_ground = 0;
    if (!a->gear_down || d->ngear < 3)
        return;

    for (iter = 0; iter < 2; iter++) {
        maxpen = -1.0e9f;
        for (i = 0; i < 3; i++) {
            p = aircraft_point(a, d->gear[i]);
            pen[i] = world_ground_height(p.x, p.z) - p.y;
            if (pen[i] > maxpen) maxpen = pen[i];
        }
        if (maxpen < -0.05f)                        /* wheels within 5 cm still count as down */
            break;
        touching = 1;
        p = aircraft_point(a, d->gear[1]);
        n = world_ground_normal(p.x, p.z);

        if (!was && iter == 0 && maxpen > 0.0f) {   /* first touchdown: check the landing */
            fh = v3_norm(v3(a->fwd.x, 0.0f, a->fwd.z));
            rh = v3_norm(v3(a->right.x, 0.0f, a->right.z));
            vh = m_sqrt(a->vel.x * a->vel.x + a->vel.z * a->vel.z);
            if (-v3_dot(a->vel, n) > 5.5f)            { crash(a, "Hard landing"); return; }
            if (m_fabs(a->right.y) > 0.26f)           { crash(a, "Landed with too much bank"); return; }
            if (a->fwd.y < -0.14f)                    { crash(a, "Nose gear first, too steep"); return; }
            if (m_fabs(v3_dot(a->vel, rh)) > 7.0f)    { crash(a, "Landed sideways"); return; }
            if (vh > 110.0f)                          { crash(a, "Landing gear collapsed (too fast)"); return; }
            (void)fh;
        }

        if (maxpen > 0.0f) {
            a->pos.y += maxpen;                     /* lift out of the ground */
            vn = v3_dot(a->vel, n);
            if (vn < 0.0f)
                a->vel = v3_sub(a->vel, v3_scale(n, vn));
        }

        /* pitch: nose wheel vs the mains */
        pen_m = 0.5f * (pen[1] + pen[2]);
        wb = d->gear[1].z - d->gear[0].z;           /* wheelbase */
        if (wb < 0.5f) wb = 0.5f;
        delta = pen[0] - pen_m;                     /* > 0: nose lower than the mains */
        if (delta > 0.0f) {
            ang = delta / wb;
            if (ang > 0.3f) ang = 0.3f;
            rotate_pair(&a->fwd, &a->up, ang);
        } else {
            gap = -delta;
            wow = m_clampf(1.0f - lift_frac, 0.0f, 1.0f);
            ang = gap / wb;
            if (ang > wow * 0.45f * dt) ang = wow * 0.45f * dt;
            rotate_pair(&a->fwd, &a->up, -ang);     /* nose settles onto the wheel */
        }

        /* roll: level the wings on the mains */
        if (pen[1] > -0.02f || pen[2] > -0.02f) {
            track = d->gear[2].x - d->gear[1].x;
            if (track < 0.5f) track = 0.5f;
            ang = m_clampf((pen[1] - pen[2]) / track, -0.15f, 0.15f);
            rotate_pair(&a->up, &a->right, ang);
        }
        orthonormalize(a);
    }

    if (!touching)
        return;
    a->on_ground = 1;

    /* tyre friction, rolling resistance and brakes */
    fh = v3_norm(v3(a->fwd.x, 0.0f, a->fwd.z));
    rh = v3_norm(v3(a->right.x, 0.0f, a->right.z));
    vlong = v3_dot(a->vel, fh);
    vlat = v3_dot(a->vel, rh);
    a->vel = v3_sub(a->vel, v3_scale(rh, vlat * m_clampf(8.0f * dt, 0.0f, 1.0f)));
    wow = m_clampf(1.0f - lift_frac, 0.0f, 1.0f);
    dv = (0.03f + 0.5f * c->brake) * GRAVITY * wow * dt;
    if (m_fabs(vlong) <= dv)
        a->vel = v3_sub(a->vel, v3_scale(fh, vlong));
    else
        a->vel = v3_sub(a->vel, v3_scale(fh, vlong > 0.0f ? dv : -dv));

    /* nosewheel steering */
    pen[0] = world_ground_height(aircraft_point(a, d->gear[0]).x,
                                 aircraft_point(a, d->gear[0]).z)
             - aircraft_point(a, d->gear[0]).y;
    if (pen[0] > -0.05f) {
        steer = c->yaw * 0.6f * m_smooth(0.0f, 6.0f, m_fabs(vlong))
                / (1.0f + m_fabs(vlong) / 30.0f);
        rotate_pair(&a->fwd, &a->right, steer * dt);
        orthonormalize(a);
    }
}

/* ------------------------------------------------------------------ */
/* main step                                                           */

void aircraft_step(Aircraft *a, const Controls *c, float dt)
{
    const AircraftDef *d = a->def;
    float speed, rho, qdyn, vF, vU, vR, alpha, beta, as, eff, eff_p, eff_r;
    float cl, cd, cl_att, cl_plate, w, cl_req, a1g, ahi, alo, acmd, thrust;
    float qrate, prate, rrate, qlim, aabs, wgt, lift_mag, ag, sb, cd0, cosg;
    Vec3 vhat, ldir, lift, drag, side, force;
    int i;
    (void)i;

    if (a->crashed)
        return;

    if (c->gear_toggle) {
        if (a->gear_down) { if (a->agl > 4.0f) a->gear_down = 0; }
        else a->gear_down = 1;
    }
    if (c->throttle_set >= 0.0f)
        a->throttle = c->throttle_set;
    else
        a->throttle += c->throttle_rate * dt;
    a->throttle = m_clampf(a->throttle, 0.0f, 1.0f);

    /* air data */
    speed = v3_len(a->vel);
    rho = RHO0 * m_exp(-(a->pos.y > 0.0f ? a->pos.y : 0.0f) / 8500.0f);
    qdyn = 0.5f * rho * speed * speed;
    vhat = speed > 0.5f ? v3_scale(a->vel, 1.0f / speed) : a->fwd;
    vF = v3_dot(a->vel, a->fwd);
    vU = v3_dot(a->vel, a->up);
    vR = v3_dot(a->vel, a->right);
    alpha = 0.0f;
    beta = 0.0f;
    if (speed > 2.0f && vF > 1.0f) {
        alpha = m_atan2(-vU, vF);
        beta = m_atan2(vR, vF);
    }
    as = d->alpha_stall;
    aabs = m_fabs(alpha);

    /* lift coefficient: linear, stall roll-off, then flat-plate behaviour */
    cl_att = d->cl_alpha * m_clampf(alpha, -as, as);
    cl_att *= 1.0f - 0.5f * m_smooth(as, as + 0.25f, aabs);
    cl_plate = 0.9f * m_sin(2.0f * alpha);
    w = m_smooth(as + 0.1f, as + 0.5f, aabs);
    cl = m_lerpf(cl_att, cl_plate, w);
    if (a->gear_down)
        cl += d->flap_cl * (1.0f - w);       /* landing configuration */

    /* drag, with a transonic rise */
    cd0 = d->cd0;
    if (speed > 270.0f) {
        sb = (speed - 270.0f) / 70.0f;
        cd0 *= 1.0f + sb * sb;
    }
    sb = m_sin(alpha);
    cd = cd0 + d->k_induced * cl * cl + 0.8f * sb * sb;
    sb = m_sin(beta);
    cd += 0.8f * sb * sb;
    if (a->gear_down)
        cd += d->gear_cd;

    /* forces */
    thrust = a->throttle * d->thrust * (0.3f + 0.7f * rho / RHO0)
             * (1.0f - 0.2f * m_clampf(speed / 300.0f, 0.0f, 1.0f));
    ldir = v3_sub(a->up, v3_scale(vhat, v3_dot(a->up, vhat)));
    if (v3_len(ldir) > 0.05f) ldir = v3_norm(ldir); else ldir = a->up;
    lift = v3_scale(ldir, qdyn * d->wing_area * cl);
    drag = v3_scale(vhat, -qdyn * d->wing_area * cd);
    side = v3_scale(a->right, -qdyn * d->wing_area * m_clampf(0.8f * beta, -0.5f, 0.5f));
    force = v3_add(v3_add(lift, drag), side);
    force = v3_add(force, v3_scale(a->fwd, thrust));
    force.y -= d->mass * GRAVITY;

    wgt = d->mass * GRAVITY;
    lift_mag = v3_len(lift);
    a->g_load = v3_dot(lift, a->up) / wgt;
    a->vel = v3_add(a->vel, v3_scale(force, dt / d->mass));

    /* attitude: the stick commands angle of attack (g-limited), 1 g is trimmed */
    eff = m_smooth(25.0f, 100.0f, speed);
    eff_p = m_smooth(15.0f, 70.0f, speed);
    eff_r = m_smooth(20.0f, 80.0f, speed) * (1.0f - 0.6f * m_smooth(as, as + 0.15f, aabs));

    /* trim: lift = weight * cos(flight path angle), so a hands-off climb stays a climb */
    cosg = m_sqrt(m_clampf(1.0f - vhat.y * vhat.y, 0.0f, 1.0f));
    cl_req = qdyn > 1.0f ? wgt * cosg / (qdyn * d->wing_area) : 10.0f;
    if (a->gear_down) cl_req -= d->flap_cl;
    ag = cl_req / d->cl_alpha;                       /* unclamped alpha for 1 g */
    a1g = m_clampf(ag, -0.05f, as * 0.95f);
    ahi = as * 1.30f;                                /* full pull can exceed the stall angle */
    if (ag > 0.01f && d->g_max * ag * 1.2f < ahi)
        ahi = d->g_max * ag * 1.2f;                  /* g limit (with lag allowance) */
    if (ahi < a1g + 0.02f) ahi = a1g + 0.02f;
    alo = m_fabs(ag) > 0.01f ? -m_fabs(ag) : -0.05f;
    if (alo < -0.6f * as) alo = -0.6f * as;
    acmd = c->pitch >= 0.0f ? a1g + c->pitch * (ahi - a1g)
                            : a1g - c->pitch * (alo - a1g);

    if (speed > 20.0f) {
        if (alpha > as * 1.05f) a->stall_lock = 1;
        else if (alpha < as * 0.7f) a->stall_lock = 0;
    } else {
        a->stall_lock = 0;
    }
    if (a->on_ground)                                /* on the wheels the stick only rotates the nose */
        acmd = c->pitch > 0.0f ? c->pitch * ahi : 0.0f;
    if (a->stall_lock && acmd > 0.0f)
        acmd = 0.0f;                                 /* stalled: nose falls through */

    qlim = d->g_max * GRAVITY * 1.3f / (speed > 60.0f ? speed : 60.0f);
    if (qlim > d->pitch_rate) qlim = d->pitch_rate;
    if (a->on_ground && qlim > 0.25f) qlim = 0.25f;
    qrate = m_clampf(7.0f * (acmd - alpha), -qlim, qlim) * eff_p;
    if (alpha > as)
        qrate -= 0.8f * m_smooth(as, as + 0.15f, alpha);   /* nose drops in a stall */
    prate = c->roll * d->roll_rate * eff_r;
    rrate = (c->yaw * d->yaw_rate + 3.0f * beta) * eff;

    a->stalled = a->stall_lock || (aabs > as && speed > 20.0f);
    rotate_pair(&a->fwd, &a->up, qrate * dt);
    rotate_pair(&a->up, &a->right, prate * dt);
    rotate_pair(&a->fwd, &a->right, rrate * dt);
    orthonormalize(a);

    a->pos = v3_add(a->pos, v3_scale(a->vel, dt));

    resolve_ground(a, c, dt, lift_mag / wgt);

    /* telemetry */
    a->speed = v3_len(a->vel);
    a->alpha = alpha;
    a->beta = beta;
    a->vsi = a->vel.y;
    a->agl = a->pos.y - world_ground_height(a->pos.x, a->pos.z) - 1.55f;
    if (a->agl < 0.0f) a->agl = 0.0f;
    if (a->on_ground) a->g_load = 1.0f;
}
