#include "effects.h"
#include "world.h"

static int on_paved(Vec3 p)             /* the runway and its apron */
{
    return m_fabs(p.x) < 26.0f && m_fabs(p.z) < 1060.0f;
}

void effects_init(Effects *e)
{
    e->was_crashed = 0;
    e->smoke_time = 0.0f;
    e->crash_pos = v3(0.0f, 0.0f, 0.0f);
    e->dust_acc = 0.0f;
    e->blast_acc = 0.0f;
}

void effects_update(Effects *e, const Aircraft *a, ParticleSystem *ps, float dt)
{
    const AircraftDef *d = a->def;
    Vec3 w, v, g;
    int i, n;
    float rate, gh;

    if (a->crashed && !e->was_crashed) {                  /* the moment of the crash */
        e->was_crashed = 1;
        e->crash_pos = a->pos;
        e->smoke_time = 40.0f;
        particles_explosion(ps, a->pos, 1.6f);
    } else if (!a->crashed && e->was_crashed) {
        e->was_crashed = 0;
        e->smoke_time = 0.0f;
    }
    if (e->smoke_time > 0.0f) {
        e->smoke_time -= dt;
        e->blast_acc += dt * 8.0f;
        n = (int)e->blast_acc;
        e->blast_acc -= (float)n;
        for (i = 0; i < n; i++) {
            particles_spawn(ps, PK_SMOKE, v3_add(e->crash_pos, v3(0.0f, 1.0f, 0.0f)), v3(0.0f, 1.0f, 0.0f), 1.4f);
            if (e->smoke_time > 25.0f)
                particles_spawn(ps, PK_FIRE, v3_add(e->crash_pos, v3(0.0f, 0.8f, 0.0f)), v3(0.0f, 1.0f, 0.0f), 1.0f);
        }
        return;
    }
    if (a->crashed)
        return;

    /* dust from the main wheels while rolling on dirt */
    if (a->on_ground && a->speed > 10.0f && d->ngear >= 3) {
        rate = m_clampf(a->speed / 10.0f, 0.0f, 8.0f);
        e->dust_acc += rate * dt;
        n = (int)e->dust_acc;
        e->dust_acc -= (float)n;
        for (i = 0; i < n; i++) {
            w = aircraft_point(a, d->gear[1 + (i & 1)]);
            if (on_paved(w))
                continue;
            v = v3_add(v3_scale(a->fwd, -a->speed * 0.12f), v3(0.0f, 1.5f, 0.0f));
            particles_dust(ps, v3(w.x, world_ground_height(w.x, w.z), w.z), v, 0.8f + a->speed / 70.0f, 1);
        }
    }
    /* jet blast: low and with power on, the exhaust throws dust up behind the aircraft */
    if (!a->on_ground && a->agl < 20.0f && a->thrust_pct > 50.0f) {
        rate = (a->thrust_pct / 150.0f) * (1.0f - a->agl / 20.0f) * 10.0f;
        e->blast_acc += rate * dt;
        n = (int)e->blast_acc;
        e->blast_acc -= (float)n;
        for (i = 0; i < n; i++) {
            g = aircraft_point(a, v3(0.0f, 0.0f, 12.0f + 6.0f * (float)i));
            gh = world_ground_height(g.x, g.z);
            if (on_paved(g))
                continue;
            particles_dust(ps, v3(g.x, gh, g.z), v3_scale(a->fwd, -4.0f), 1.5f, 1);
        }
    }
}
