/* atmos.c - the air: temperature, pressure, density and speed of sound against altitude.
 *
 * Everything the flight model needs from the atmosphere comes from here: density sets lift, drag and
 * thrust, the speed of sound gives the Mach number (wave drag, ram effect). The model is the standard
 * atmosphere with one change: the ground temperature is a parameter (default a hot desert day, 35 C)
 * instead of the standard 15 C, because the game is set in the desert and hot air is thin air.
 *   - Troposphere (up to 11 km): temperature falls linearly with height (6.5 K per km), and the
 *     pressure follows from the hydrostatic equation for that temperature profile.
 *   - Above 11 km (the tropopause): constant temperature, pressure falls exponentially.
 *   - Density from the ideal gas law, with the small effect of water vapour (moist air is lighter).
 * Altitudes are metres above sea level; negative values are treated as 0. */
#include "vmath.h"
#include "atmos.h"

#define P_STD      101325.0f       /* standard sea-level pressure, Pa */
#define RHO_STD    1.225f          /* standard sea-level density, kg/m^3 (the reference for "sigma") */
#define LAPSE      0.0065f         /* temperature lapse rate in the troposphere, K per metre */
#define R_DRY      287.058f        /* specific gas constant of dry air, J/(kg K) */
#define R_VAP      461.495f        /* specific gas constant of water vapour, J/(kg K) */
#define G0         9.80665f        /* standard gravity, m/s^2 */
#define H_TROP     11000.0f        /* top of the troposphere, m */

/* The day's weather, changed by atmos_set(): defaults = a dry desert day. */
static float g_t0 = 308.15f;       /* ground temperature, K (35 C) */
static float g_rh = 0.10f;         /* relative humidity at the ground, 0..1 */
static float g_p0 = P_STD;         /* sea-level pressure, Pa */

/* Sets the weather of the day (ground temperature in deg C, relative humidity 0..1, sea-level
 * pressure in Pa; a pressure <= 0 leaves it unchanged). Anything that caches air values (the
 * particle table in world.c) must be refreshed afterwards: world_physics_refresh(). */
void atmos_set(float ground_temp_c, float rel_humidity, float sea_level_pa)
{
    g_t0 = ground_temp_c + 273.15f;
    g_rh = m_clampf(rel_humidity, 0.0f, 1.0f);
    if (sea_level_pa > 0.0f)
        g_p0 = sea_level_pa;
}

/* Temperature and pressure at height h, with the day's ground temperature as the base.
 *  Troposphere: T = T0 - L*h, and p = p0 * (T/T0)^(g / (R*L)). The exponent comes from integrating the
 *  hydrostatic equation dp = -rho*g*dh with rho = p/(R*T) while T falls linearly (about 5.26 for dry air).
 *  Above the tropopause: T stays at its value there and p = p_trop * exp(-g*dh / (R*T)). */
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

/* Fills in the air state at an altitude. Humidity: the saturation vapour pressure es comes from the
 * Magnus formula, the actual vapour pressure e is the relative humidity times es, and the humidity
 * is assumed to thin out with height (a scale height of 2.5 km), since moist air stays near the
 * ground. Density is the sum of the two gases, each obeying the ideal gas law at its partial
 * pressure: rho = (p - e)/(R_dry*T) + e/(R_vap*T). The speed of sound is sqrt(gamma*R*T) with gamma =
 * 1.4 and the dry-air R (the effect of humidity on it is negligible here). sigma = rho / 1.225 is the
 * density ratio that the engine model uses. */
void atmos_get(float alt_m, AirData *out)
{
    float t, p, tc, es, e, rho;
    float h = alt_m < 0.0f ? 0.0f : alt_m;

    tp(alt_m, &t, &p);
    /* saturation vapour pressure (Magnus, Pa); the humidity thins out with height */
    tc = t - 273.15f;
    es = 611.2f * m_exp(17.62f * tc / (243.12f + tc));
    e = g_rh * m_exp(-h / 2500.0f) * es;
    if (e > 0.5f * p) e = 0.5f * p;                /* safety limit for absurd temperatures */
    rho = (p - e) / (R_DRY * t) + e / (R_VAP * t);
    out->temp_k = t;
    out->pressure = p;
    out->rho = rho;
    out->sigma = rho / RHO_STD;
    out->sound = m_sqrt(1.4f * R_DRY * t);
}
