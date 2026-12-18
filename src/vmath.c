/* vmath.c - the small math layer: float wrappers around libm and a few Vec3 operations.
 *
 * Why wrappers: C89 libm only has the double versions (sin, cos...). Every call in the game goes
 * through m_*() so the cast to and from double lives in ONE place; a port to a libc with different
 * math (or with float versions such as sinf) only has to edit this file. The Vec3 functions are plain
 * functions returning structs (no operators in C), which keeps the physics code readable
 * (v3_add(v3_scale(a, s), b)) at the cost of a few extra copies the compiler can usually remove. */
#include <math.h>
#include "vmath.h"

float m_sin(float x)  { return (float)sin((double)x); }
float m_cos(float x)  { return (float)cos((double)x); }
float m_tan(float x)  { return (float)tan((double)x); }
float m_sqrt(float x) { return (float)sqrt((double)x); }
float m_fabs(float x) { return x < 0.0f ? -x : x; }
float m_atan2(float y, float x) { return (float)atan2((double)y, (double)x); }
/* asin with the argument clamped to -1..1: rounding can push a dot product of two unit vectors
 * slightly outside that range, and asin() would then return NaN. */
float m_asin(float x)
{
    if (x > 1.0f) x = 1.0f;
    if (x < -1.0f) x = -1.0f;
    return (float)asin((double)x);
}
float m_exp(float x)  { return (float)exp((double)x); }
float m_pow(float x, float y) { return (float)pow((double)x, (double)y); }

/* x limited to the range lo..hi (lo must not be greater than hi). */
float m_clampf(float x, float lo, float hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

/* Linear interpolation: a at t = 0, b at t = 1 (t is not clamped). */
float m_lerpf(float a, float b, float t)
{
    return a + (b - a) * t;
}

/* "Smoothstep": 0 below e0, 1 above e1, and an S-shaped curve (3t^2 - 2t^3) in between, with zero
 * slope at both ends. Used all over the flight model to fade an effect in or out over a speed or
 * angle range without a sudden jump (a jump in a force would show up as a jolt). e0 < e1 required. */
float m_smooth(float e0, float e1, float x)
{
    float t = m_clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

/* Builds a vector (C89 has no compound literals, so this is the constructor). */
Vec3 v3(float x, float y, float z)
{
    Vec3 r;
    r.x = x; r.y = y; r.z = z;
    return r;
}

Vec3 v3_add(Vec3 a, Vec3 b)   { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
Vec3 v3_sub(Vec3 a, Vec3 b)   { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
Vec3 v3_scale(Vec3 a, float s){ return v3(a.x * s, a.y * s, a.z * s); }
float v3_dot(Vec3 a, Vec3 b)  { return a.x * b.x + a.y * b.y + a.z * b.z; }

/* Cross product a x b (right-handed: x cross y = z). The orientation bases of aircraft, objects and the
 * camera are all built with it, e.g. right = fwd x up. */
Vec3 v3_cross(Vec3 a, Vec3 b)
{
    return v3(a.y * b.z - a.z * b.y,
              a.z * b.x - a.x * b.z,
              a.x * b.y - a.y * b.x);
}

/* Length of the vector. */
float v3_len(Vec3 a)
{
    return m_sqrt(v3_dot(a, a));
}

/* Unit vector in the direction of a. A (nearly) zero vector has no direction: instead of dividing by
 * zero and spreading NaNs through the simulation, +Y is returned as a harmless default. */
Vec3 v3_norm(Vec3 a)
{
    float l = v3_len(a);
    if (l < 1e-12f)
        return v3(0.0f, 1.0f, 0.0f);
    return v3_scale(a, 1.0f / l);
}
