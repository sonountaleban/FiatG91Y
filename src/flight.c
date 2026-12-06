#include "flight.h"
#include "atmos.h"
#include "world.h"

#define GRAVITY 9.81f
#define RHO0    1.225f      /* ISA sea-level density, reference for sigma */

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
    a->thr_gate = 0;
    a->fuel = def->fuel_cap;
    a->payload = 0.0f;
    a->chute = 0;
    a->chute_open = 0.0f;
    a->chute_refused = 0;
    a->rounds = def->ngun * def->gun_rounds;
    a->fuel_flow = 0.0f;
    a->flameout = 0;
    a->engine = 0.0f;
    a->afterburner = 0;
    a->ab_level = 0.0f;
    a->mach = 0.0f;
    a->thrust_pct = 0.0f;
    a->rho = RHO0;
    a->gear_down = 1;
    a->flap_down = 1;                         /* flaps set for the takeoff */
    a->flap_pos = 1.0f;
    a->flap_msg = 0;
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
    float vn, vlong, vlat, dv, steer, vh, elev;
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
            /* the elevator takes over from the weight on the nosewheel as the speed builds:
             * full back stick rotates the nose from about 60 m/s (215 km/h) on */
            elev = (c->pitch > 0.0f ? c->pitch : 0.0f) * m_smooth(35.0f, 60.0f, v3_len(a->vel));
            wow *= 1.0f - elev;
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
/* engine: spool lag, afterburner light-up, density and ram effects     */

#define IDLE_FRAC   0.05f      /* idle thrust, fraction of max dry */
#define IDLE_FLOW   0.10f      /* idle fuel flow, fraction of max dry flow (engines burn more at idle) */

float aircraft_mass(const Aircraft *a)
{
    return a->def->mass + a->fuel + a->payload + (float)a->rounds * a->def->round_mass;
}

static float engine_thrust(Aircraft *a, const AircraftDef *d, const AirData *air, float dt)
{
    float target, rate, ab_target, ram, lapse, thr_max, t_dry, t_ab, sfc_ab_inc, flow, idle;

    thr_max = d->thrust_ab > 0.0f ? d->thrust_ab / d->thrust : 1.0f;

    /* spool: slow to accelerate, quicker to decelerate; no fuel, no power */
    if (a->fuel <= 0.0f) {
        a->flameout = 1;
        a->fuel = 0.0f;
    }
    target = a->flameout ? 0.0f : (a->throttle < 1.0f ? a->throttle : 1.0f);
    rate = target > a->engine ? 0.30f : 0.60f;
    if (a->flameout) rate = 0.25f;                   /* windmilling down */
    if (m_fabs(target - a->engine) < rate * dt)
        a->engine = target;
    else
        a->engine += (target > a->engine ? rate : -rate) * dt;

    /* afterburner: throttle 1.0..1.5 is the 0..100 % afterburner range; it lights in
     * about 0.7 s, cuts out in 0.3 s and needs the engines at full power */
    ab_target = 0.0f;
    if (a->throttle > 1.0f && a->engine > 0.95f && !a->flameout && thr_max > 1.0f)
        ab_target = m_clampf((a->throttle - 1.0f) / (thr_max - 1.0f), 0.0f, 1.0f);
    if (ab_target > a->ab_level)
        a->ab_level = m_clampf(a->ab_level + dt / 0.7f, 0.0f, ab_target);
    else
        a->ab_level = m_clampf(a->ab_level - dt / 0.3f, ab_target, 1.0f);

    /* thrust lapse: proportional to air density (hot desert air costs thrust), plus
     * a ram term that first costs thrust and then gives it back near Mach 1 */
    ram = 1.0f - 0.35f * a->mach + 0.55f * a->mach * a->mach;
    ram = m_clampf(ram, 0.6f, 1.3f);
    lapse = m_pow(air->sigma, 0.85f) * ram;
    idle = a->flameout ? 0.0f : IDLE_FRAC;            /* a dead engine has no idle thrust */
    t_dry = d->thrust * (idle + (1.0f - idle) * a->engine) * lapse;
    t_ab = (d->thrust_ab - d->thrust) * a->ab_level * lapse;
    a->thrust_pct = 100.0f * (idle + (1.0f - idle) * a->engine
                              + (thr_max - 1.0f) * a->ab_level);

    /* fuel: flow follows thrust; the afterburner part is thirstier. SFC figures are
     * for a full-afterburner thrust, so derive the SFC of the extra thrust from them. */
    if (d->thrust_ab > d->thrust)
        sfc_ab_inc = (d->sfc_ab * d->thrust_ab - d->sfc_dry * d->thrust) / (d->thrust_ab - d->thrust);
    else
        sfc_ab_inc = d->sfc_dry;
    flow = d->sfc_dry * t_dry + sfc_ab_inc * t_ab;
    if (!a->flameout && a->engine > 0.0f) {
        float idle_flow = IDLE_FLOW * d->sfc_dry * d->thrust * air->sigma;
        if (flow < idle_flow) flow = idle_flow;
    } else if (a->flameout) {
        flow = 0.0f;
    }
    a->fuel_flow = flow;
    a->fuel -= flow * dt;
    if (a->fuel < 0.0f) a->fuel = 0.0f;
    return t_dry + t_ab;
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
    AirData air;
    float thr_max, mass;
    int i;
    (void)i;

    if (a->crashed)
        return;

    if (c->gear_toggle) {
        if (a->gear_down) { if (a->agl > 4.0f) a->gear_down = 0; }
        else a->gear_down = 1;
    }
    /* flaps: one position (40 deg), separate from the gear; they take about 4 s to move, cannot be
     * lowered above the flap speed limit, and are blown back in if the speed climbs past it */
    a->flap_msg = 0;
    if (c->flap_toggle) {
        if (a->flap_down)
            a->flap_down = 0;
        else if (v3_len(a->vel) > d->flap_max_speed)
            a->flap_msg = 1;
        else
            a->flap_down = 1;
    }
    if (a->flap_down && v3_len(a->vel) > d->flap_max_speed * 1.12f) {
        a->flap_down = 0;
        a->flap_msg = 2;
    }
    {
        float fstep = dt * (a->flap_down ? 0.25f : 0.5f);
        if (a->flap_down) a->flap_pos = m_clampf(a->flap_pos + fstep, 0.0f, 1.0f);
        else              a->flap_pos = m_clampf(a->flap_pos - fstep, 0.0f, 1.0f);
    }
    /* throttle: 0..100 % dry, then the afterburner range up to ~150 %. Holding the key
     * stops at the 100 % detent; release and press it again to go on into the
     * afterburner range (it then increases continuously, so 110 % etc. can be set) */
    thr_max = d->thrust_ab > 0.0f ? d->thrust_ab / d->thrust : 1.0f;
    if (c->throttle_set >= 0.0f) {
        a->throttle = c->throttle_set;
    } else {
        float step = c->throttle_rate * dt, nt;
        if (c->throttle_rate <= 0.0f)
            a->thr_gate = 0;
        if (c->ab_request && a->throttle >= 0.999f)
            a->thr_gate = 1;
        nt = a->throttle + step;
        if (step > 0.0f && !a->thr_gate && a->throttle <= 1.0f && nt > 1.0f)
            nt = 1.0f;
        a->throttle = nt;
    }
    if (c->ab_toggle && thr_max > 1.0f)
        a->throttle = a->throttle > 1.001f ? 1.0f : thr_max;
    a->throttle = m_clampf(a->throttle, 0.0f, thr_max);
    a->afterburner = a->throttle > 1.001f;

    /* drag chute: a one-shot device for the landing roll. It can only be deployed on the
     * ground, while moving and below its speed limit, and once out it stays out until
     * the aircraft is restarted (R). */
    a->chute_refused = 0;
    if (c->chute_toggle && d->chute_cda > 0.0f && !a->chute) {
        if (!a->on_ground || v3_len(a->vel) < 2.0f)
            a->chute_refused = 2;
        else if (v3_len(a->vel) > d->chute_max_speed)
            a->chute_refused = 1;
        else
            a->chute = 1;
    }
    if (a->chute) a->chute_open = m_clampf(a->chute_open + dt / 1.2f, 0.0f, 1.0f);
    else          a->chute_open = 0.0f;

    /* air data */
    speed = v3_len(a->vel);
    atmos_get(a->pos.y, &air);
    rho = air.rho;
    a->rho = rho;
    a->mach = speed / air.sound;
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
    cl += d->flap_cl * a->flap_pos * (1.0f - w);

    /* drag, with a transonic rise */
    cd0 = d->cd0;
    if (a->mach > 0.8f) {                     /* wave drag from Mach 0.8 */
        sb = (a->mach - 0.8f) / 0.15f;
        if (sb > 3.0f) sb = 3.0f;
        cd0 *= 1.0f + sb * sb;
    }
    sb = m_sin(alpha);
    cd = cd0 + d->k_induced * cl * cl + 0.8f * sb * sb;
    sb = m_sin(beta);
    cd += 0.8f * sb * sb;
    if (a->gear_down)
        cd += d->gear_cd;
    cd += d->flap_cd * a->flap_pos;

    /* forces */
    thrust = engine_thrust(a, d, &air, dt);
    ldir = v3_sub(a->up, v3_scale(vhat, v3_dot(a->up, vhat)));
    if (v3_len(ldir) > 0.05f) ldir = v3_norm(ldir); else ldir = a->up;
    lift = v3_scale(ldir, qdyn * d->wing_area * cl);
    drag = v3_scale(vhat, -qdyn * (d->wing_area * cd + d->chute_cda * a->chute_open));
    side = v3_scale(a->right, -qdyn * d->wing_area * m_clampf(0.8f * beta, -0.5f, 0.5f));
    force = v3_add(v3_add(lift, drag), side);
    force = v3_add(force, v3_scale(a->fwd, thrust));
    mass = aircraft_mass(a);
    force.y -= mass * GRAVITY;

    wgt = mass * GRAVITY;
    lift_mag = v3_len(lift);
    a->g_load = v3_dot(lift, a->up) / wgt;
    a->vel = v3_add(a->vel, v3_scale(force, dt / mass));

    /* attitude: the stick commands angle of attack (g-limited), 1 g is trimmed */
    eff = m_smooth(25.0f, 100.0f, speed);
    eff_p = m_smooth(15.0f, 70.0f, speed);
    eff_r = m_smooth(20.0f, 80.0f, speed) * (1.0f - 0.6f * m_smooth(as, as + 0.15f, aabs));

    /* trim: lift = weight * cos(flight path angle), so a hands-off climb stays a climb */
    cosg = m_sqrt(m_clampf(1.0f - vhat.y * vhat.y, 0.0f, 1.0f));
    cl_req = qdyn > 1.0f ? wgt * cosg / (qdyn * d->wing_area) : 10.0f;
    cl_req -= d->flap_cl * a->flap_pos;
    ag = cl_req / d->cl_alpha;                       /* unclamped alpha for 1 g */
    a1g = m_clampf(ag, -0.05f, as * 0.95f);
    ahi = as * 0.97f;                                /* the stick alone stops just short of the stall angle */
    if (ag > 0.01f && d->g_max * ag * 1.2f < ahi)
        ahi = d->g_max * ag * 1.2f;                  /* g limit (with lag allowance) */
    if (ahi < a1g + 0.02f) ahi = a1g + 0.02f;
    alo = m_fabs(ag) > 0.01f ? -m_fabs(ag) : -0.05f;
    if (alo < -0.6f * as) alo = -0.6f * as;
    acmd = c->pitch >= 0.0f ? a1g + c->pitch * (ahi - a1g)
                            : a1g - c->pitch * (alo - a1g);

    /* Stall: the wing stalls when the angle of attack, which also grows when the speed
     * is too low to hold the flight path, passes the stall angle. It stays stalled
     * until the stick is released (no more than 30 % back) and the angle is back
     * well below the stall, so holding the stick back never makes it flicker. */
    if (speed > 20.0f) {
        if (alpha > as * 1.03f) a->stall_lock = 1;
        else if (alpha < as * 0.8f && c->pitch < 0.3f) a->stall_lock = 0;
    } else {
        a->stall_lock = 0;
    }
    if (a->on_ground)                                /* on the wheels the stick only rotates the nose */
        acmd = c->pitch > 0.0f ? c->pitch * ahi : 0.0f;
    if (a->stall_lock && acmd > 0.0f)
        acmd = 0.0f;                                 /* stalled: nose falls through */

    qlim = d->g_max * GRAVITY * 1.3f / (speed > 60.0f ? speed : 60.0f);
    if (qlim > d->pitch_rate) qlim = d->pitch_rate;
    if (a->on_ground && qlim > 0.15f) qlim = 0.15f;          /* rotation on the runway: about 8 deg/s */
    qrate = m_clampf(7.0f * (acmd - alpha), -qlim, qlim) * eff_p;
    if (alpha > as)
        qrate -= 0.8f * m_smooth(as, as + 0.15f, alpha);   /* nose drops in a stall */
    prate = c->roll * d->roll_rate * eff_r;
    rrate = (c->yaw * d->yaw_rate + 3.0f * beta) * eff;

    a->stalled = a->stall_lock;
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
