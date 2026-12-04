#include <math.h>
#include "vmath.h"

float m_sin(float x)  { return (float)sin((double)x); }
float m_cos(float x)  { return (float)cos((double)x); }
float m_tan(float x)  { return (float)tan((double)x); }
float m_sqrt(float x) { return (float)sqrt((double)x); }
float m_fabs(float x) { return x < 0.0f ? -x : x; }
float m_atan2(float y, float x) { return (float)atan2((double)y, (double)x); }
float m_asin(float x)
{
    if (x > 1.0f) x = 1.0f;
    if (x < -1.0f) x = -1.0f;
    return (float)asin((double)x);
}
float m_exp(float x)  { return (float)exp((double)x); }
float m_pow(float x, float y) { return (float)pow((double)x, (double)y); }

float m_clampf(float x, float lo, float hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

float m_lerpf(float a, float b, float t)
{
    return a + (b - a) * t;
}

float m_smooth(float e0, float e1, float x)
{
    float t = m_clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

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

Vec3 v3_cross(Vec3 a, Vec3 b)
{
    return v3(a.y * b.z - a.z * b.y,
              a.z * b.x - a.x * b.z,
              a.x * b.y - a.y * b.x);
}

float v3_len(Vec3 a)
{
    return m_sqrt(v3_dot(a, a));
}

Vec3 v3_norm(Vec3 a)
{
    float l = v3_len(a);
    if (l < 1e-12f)
        return v3(0.0f, 1.0f, 0.0f);
    return v3_scale(a, 1.0f / l);
}
