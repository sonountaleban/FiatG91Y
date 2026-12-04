#include "vmath.h"
#include "atmos.h"

#define P_STD      101325.0f
#define RHO_STD    1.225f
#define LAPSE      0.0065f
#define R_DRY      287.058f
#define R_VAP      461.495f
#define G0         9.80665f
#define H_TROP     11000.0f

static float g_t0 = 308.15f;       /* ground temperature, K (35 C) */
static float g_rh = 0.10f;
static float g_p0 = P_STD;

void atmos_set(float ground_temp_c, float rel_humidity, float sea_level_pa)
{
    g_t0 = ground_temp_c + 273.15f;
    g_rh = m_clampf(rel_humidity, 0.0f, 1.0f);
    if (sea_level_pa > 0.0f)
        g_p0 = sea_level_pa;
}

/* temperature and pressure with the day's ground temperature as the base */
static void tp(float h, float *t, float *p)
{
    float ht = h < 0.0f ? 0.0f : h;
    float t_trop = g_t0 - LAPSE * H_TROP;
    float p_trop;

    if (ht <= H_TROP) {
        *t = g_t0 - LAPSE * ht;
        *p = g_p0 * m_pow(*t / g_t0, G0 / (R_DRY * LAPSE));
    } else {
        p_trop = g_p0 * m_pow(t_trop / g_t0, G0 / (R_DRY * LAPSE));
        *t = t_trop;
        *p = p_trop * m_exp(-G0 * (ht - H_TROP) / (R_DRY * t_trop));
    }
}

void atmos_get(float alt_m, AirData *out)
{
    float t, p, tc, es, e, rho;
    float h = alt_m < 0.0f ? 0.0f : alt_m;

    tp(alt_m, &t, &p);
    /* saturation vapour pressure (Magnus, Pa); the humidity thins out with height */
    tc = t - 273.15f;
    es = 611.2f * m_exp(17.62f * tc / (243.12f + tc));
    e = g_rh * m_exp(-h / 2500.0f) * es;
    if (e > 0.5f * p) e = 0.5f * p;
    rho = (p - e) / (R_DRY * t) + e / (R_VAP * t);
    out->temp_k = t;
    out->pressure = p;
    out->rho = rho;
    out->sigma = rho / RHO_STD;
    out->sound = m_sqrt(1.4f * R_DRY * t);
}
