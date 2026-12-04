/* atmos.h - air model: density, temperature and speed of sound against altitude.
 *
 * Troposphere with the standard lapse rate (6.5 K/km) starting from the ground
 * temperature of the day, constant temperature above the tropopause (11 km),
 * hydrostatic pressure, ideal gas for dry air plus the water-vapour share:
 * moist air is slightly lighter, and a hot desert day thins the air a lot more
 * than humidity does. Defaults describe a dry desert day (35 C, 10 % humidity,
 * 1013.25 hPa at sea level = ISA + 20 K). Altitude is metres above sea level. */
#ifndef ATMOS_H
#define ATMOS_H

typedef struct AirData {
    float temp_k;        /* static temperature, K */
    float pressure;      /* Pa */
    float rho;           /* density, kg/m^3 */
    float sound;         /* speed of sound, m/s */
    float sigma;         /* rho / standard sea-level density (1.225) */
} AirData;

/* Ground temperature (deg C), relative humidity at the ground (0..1) and sea-level
 * pressure (Pa; <= 0 keeps 101325). */
void atmos_set(float ground_temp_c, float rel_humidity, float sea_level_pa);
void atmos_get(float alt_m, AirData *out);

#endif
