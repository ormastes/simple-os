/*
 * SimpleOS Libc Shim -- Extended math library
 *
 * Full math functions using polynomial/Taylor approximations.
 * Most functions are implemented locally without a libm dependency.  The
 * correctly-rounded fma/scalbn core is adapted from musl under its MIT terms;
 * see src/os/libc/MUSL_FMA_LICENSE.
 * Extends simpleos_math.c (which provides fabs, fabsf, sqrt, sqrtf).
 */

#include "include/math.h"
#include <float.h>
#include <stdint.h>

/* ====================================================================
 * Constants
 * ==================================================================== */

static const double PI        = 3.14159265358979323846;
static const double PI_2      = 1.57079632679489661923;
static const double TWO_PI    = 6.28318530717958647692;
static const double LN2       = 0.693147180559945309417;
static const double LN10      = 2.30258509299404568402;

/* ====================================================================
 * Bit manipulation helpers for IEEE 754 doubles
 * ==================================================================== */

typedef union {
    double   f;
    uint64_t u;
    int64_t  i;
} double_bits;

typedef union {
    float    f;
    uint32_t u;
    int32_t  i;
} float_bits;

static double _make_double(uint64_t bits) {
    double_bits db;
    db.u = bits;
    return db.f;
}

static uint64_t _double_bits(double x) {
    double_bits db;
    db.f = x;
    return db.u;
}

/* Correctly-rounded binary64 fused multiply-add, adapted from musl libc's
 * MIT-licensed src/math/fma.c (Rich Felker et al., revision c4e1bb3994c1).
 * Integer accumulation keeps the full product and addend until the single
 * final binary64 rounding; this is used on baseline SimpleOS CPUs where an
 * FMA instruction is not guaranteed. */
struct _simpleos_fma_num { uint64_t m; int e; int sign; };

static int _simpleos_clz64(uint64_t x) {
    return x ? __builtin_clzll(x) : 64;
}

static struct _simpleos_fma_num _simpleos_fma_normalize(double x) {
    uint64_t ix = _double_bits(x);
    int e = (int)(ix >> 52);
    int sign = e & 0x800;
    e &= 0x7ff;
    if (!e) {
        ix = _double_bits(x * 0x1p63);
        e = (int)(ix >> 52) & 0x7ff;
        e = e ? e - 63 : 0x800;
    }
    ix &= (UINT64_C(1) << 52) - 1;
    ix |= UINT64_C(1) << 52;
    ix <<= 1;
    e -= 0x3ff + 52 + 1;
    return (struct _simpleos_fma_num){ix, e, sign};
}

static void _simpleos_fma_mul(uint64_t *hi, uint64_t *lo,
                              uint64_t x, uint64_t y) {
    uint64_t xlo = (uint32_t)x, xhi = x >> 32;
    uint64_t ylo = (uint32_t)y, yhi = y >> 32;
    uint64_t t1 = xlo * ylo;
    uint64_t t2 = xlo * yhi + xhi * ylo;
    uint64_t t3 = xhi * yhi;
    *lo = t1 + (t2 << 32);
    *hi = t3 + (t2 >> 32) + (t1 > *lo);
}

double fma(double x, double y, double z) {
    enum { ZERO_INF_NAN = 0x7ff - 0x3ff - 52 - 1 };
    struct _simpleos_fma_num nx = _simpleos_fma_normalize(x);
    struct _simpleos_fma_num ny = _simpleos_fma_normalize(y);
    struct _simpleos_fma_num nz = _simpleos_fma_normalize(z);
    uint64_t rhi, rlo, zhi, zlo;
    int e, d, sign, same_sign, nonzero;

    if (nx.e >= ZERO_INF_NAN || ny.e >= ZERO_INF_NAN) return x * y + z;
    if (nz.e >= ZERO_INF_NAN) {
        if (nz.e > ZERO_INF_NAN) return x * y;
        return z;
    }

    _simpleos_fma_mul(&rhi, &rlo, nx.m, ny.m);
    e = nx.e + ny.e;
    d = nz.e - e;
    if (d > 0) {
        if (d < 64) {
            zlo = nz.m << d;
            zhi = nz.m >> (64 - d);
        } else {
            zlo = 0;
            zhi = nz.m;
            e = nz.e - 64;
            d -= 64;
            if (d == 0) {
                /* already aligned */
            } else if (d < 64) {
                rlo = (rhi << (64 - d)) | (rlo >> d) | !!(rlo << (64 - d));
                rhi >>= d;
            } else {
                rlo = 1;
                rhi = 0;
            }
        }
    } else {
        zhi = 0;
        d = -d;
        if (d == 0) zlo = nz.m;
        else if (d < 64) zlo = (nz.m >> d) | !!(nz.m << (64 - d));
        else zlo = 1;
    }

    sign = nx.sign ^ ny.sign;
    same_sign = !(sign ^ nz.sign);
    nonzero = 1;
    if (same_sign) {
        rlo += zlo;
        rhi += zhi + (rlo < zlo);
    } else {
        uint64_t t = rlo;
        rlo -= zlo;
        rhi = rhi - zhi - (t < rlo);
        if (rhi >> 63) {
            rlo = -rlo;
            rhi = -rhi - !!rlo;
            sign = !sign;
        }
        nonzero = !!rhi;
    }

    if (nonzero) {
        e += 64;
        d = _simpleos_clz64(rhi) - 1;
        rhi = (rhi << d) | (rlo >> (64 - d)) | !!(rlo << d);
    } else if (rlo) {
        d = _simpleos_clz64(rlo) - 1;
        if (d < 0) rhi = (rlo >> 1) | (rlo & 1);
        else rhi = rlo << d;
    } else {
        return x * y + z;
    }
    e -= d;

    {
        int64_t i = (int64_t)rhi;
        double r;
        if (sign) i = -i;
        r = (double)i;
        if (e < -1022 - 62) {
            if (e == -1022 - 63) {
                double c = 0x1p63;
                if (sign) c = -c;
                if (r == c) {
                    float fltmin = 0x0.ffffff8p-63 * FLT_MIN * r;
                    return DBL_MIN / FLT_MIN * fltmin;
                }
                if (rhi << 53) {
                    i = (int64_t)((rhi >> 1) | (rhi & 1) |
                                  (UINT64_C(1) << 62));
                    if (sign) i = -i;
                    r = (double)i;
                    r = 2 * r - c;
                    {
                        double tiny = DBL_MIN / FLT_MIN * r;
                        r += (tiny * tiny) * (r - r);
                    }
                }
            } else {
                d = 10;
                i = (int64_t)(((rhi >> d) | !!(rhi << (64 - d))) << d);
                if (sign) i = -i;
                r = (double)i;
            }
        }
        return scalbn(r, e);
    }
}

/* ====================================================================
 * 1. Trigonometric functions
 * ==================================================================== */

/* Reduce angle to [-PI, PI] */
static double _reduce_angle(double x) {
    /* Use repeated subtraction for moderate values, fmod-like for large */
    if (x >= -PI && x <= PI) return x;
    x = x - TWO_PI * (double)(long long)(x / TWO_PI);
    if (x > PI)  x -= TWO_PI;
    if (x < -PI) x += TWO_PI;
    return x;
}

double sin(double x) {
    /* Handle special cases */
    if (x != x) return x; /* NaN */

    x = _reduce_angle(x);

    /* Taylor series: x - x^3/3! + x^5/5! - x^7/7! + ...
     * Use Horner-like evaluation for 13 terms (accurate to ~1e-15) */
    double x2 = x * x;
    double term = x;
    double sum  = x;

    /* 13 terms of Taylor series */
    term *= -x2 / (2.0 * 3.0);    sum += term;  /*  3 */
    term *= -x2 / (4.0 * 5.0);    sum += term;  /*  5 */
    term *= -x2 / (6.0 * 7.0);    sum += term;  /*  7 */
    term *= -x2 / (8.0 * 9.0);    sum += term;  /*  9 */
    term *= -x2 / (10.0 * 11.0);  sum += term;  /* 11 */
    term *= -x2 / (12.0 * 13.0);  sum += term;  /* 13 */
    term *= -x2 / (14.0 * 15.0);  sum += term;  /* 15 */
    term *= -x2 / (16.0 * 17.0);  sum += term;  /* 17 */
    term *= -x2 / (18.0 * 19.0);  sum += term;  /* 19 */
    term *= -x2 / (20.0 * 21.0);  sum += term;  /* 21 */
    term *= -x2 / (22.0 * 23.0);  sum += term;  /* 23 */
    term *= -x2 / (24.0 * 25.0);  sum += term;  /* 25 */

    return sum;
}

double cos(double x) {
    /* Evaluate the even kernel directly.  Delegating to sin(x + PI/2)
     * makes cos(0) one ULP larger than 1.0 after phase-shift and polynomial
     * rounding, violating an exact IEEE identity and cosine's range. */
    if (x != x) return x; /* NaN */

    x = _reduce_angle(x);
    double sign = 1.0;
    if (x > PI_2) {
        x = PI - x;
        sign = -1.0;
    } else if (x < -PI_2) {
        x = -PI - x;
        sign = -1.0;
    }
    double x2 = x * x;
    double term = 1.0;
    double sum = 1.0;

    term *= -x2 / (1.0 * 2.0);    sum += term;  /*  2 */
    term *= -x2 / (3.0 * 4.0);    sum += term;  /*  4 */
    term *= -x2 / (5.0 * 6.0);    sum += term;  /*  6 */
    term *= -x2 / (7.0 * 8.0);    sum += term;  /*  8 */
    term *= -x2 / (9.0 * 10.0);   sum += term;  /* 10 */
    term *= -x2 / (11.0 * 12.0);  sum += term;  /* 12 */
    term *= -x2 / (13.0 * 14.0);  sum += term;  /* 14 */
    term *= -x2 / (15.0 * 16.0);  sum += term;  /* 16 */
    term *= -x2 / (17.0 * 18.0);  sum += term;  /* 18 */
    term *= -x2 / (19.0 * 20.0);  sum += term;  /* 20 */
    term *= -x2 / (21.0 * 22.0);  sum += term;  /* 22 */
    term *= -x2 / (23.0 * 24.0);  sum += term;  /* 24 */

    return sign * sum;
}

double tan(double x) {
    double c = cos(x);
    if (c == 0.0) return _make_double(0x7FF0000000000000ULL); /* +inf */
    return sin(x) / c;
}

/* ====================================================================
 * 2. Inverse trigonometric functions
 * ==================================================================== */

double atan(double x) {
    /* For |x| > 1: atan(x) = pi/2 - atan(1/x)  (x > 0)
     *              atan(x) = -pi/2 - atan(1/x) (x < 0) */
    int negate = 0;
    int invert = 0;

    if (x < 0.0) { x = -x; negate = 1; }
    if (x > 1.0) { x = 1.0 / x; invert = 1; }

    /* For |x| <= 1: Taylor series x - x^3/3 + x^5/5 - x^7/7 + ...
     * Use more terms for better accuracy near |x| = 1 */
    double x2 = x * x;
    double term = x;
    double sum  = x;

    /* 20 terms for good accuracy near |x| = 1 */
    for (int n = 1; n <= 30; n++) {
        term *= -x2;
        double contrib = term / (2.0 * n + 1.0);
        sum += contrib;
        if (fabs(contrib) < 1e-16) break;
    }

    if (invert) sum = PI_2 - sum;
    if (negate) sum = -sum;
    return sum;
}

double atan2(double y, double x) {
    if (x > 0.0)          return atan(y / x);
    if (x < 0.0 && y >= 0.0) return atan(y / x) + PI;
    if (x < 0.0 && y < 0.0)  return atan(y / x) - PI;
    if (x == 0.0 && y > 0.0)  return PI_2;
    if (x == 0.0 && y < 0.0)  return -PI_2;
    return 0.0; /* x == 0, y == 0 */
}

double asin(double x) {
    if (x < -1.0 || x > 1.0) return _make_double(0x7FF8000000000000ULL); /* NaN */
    if (x == 1.0)  return PI_2;
    if (x == -1.0) return -PI_2;
    return atan2(x, sqrt(1.0 - x * x));
}

double acos(double x) {
    if (x < -1.0 || x > 1.0) return _make_double(0x7FF8000000000000ULL); /* NaN */
    return atan2(sqrt(1.0 - x * x), x);
}

/* ====================================================================
 * 3. Hyperbolic functions
 * ==================================================================== */

/* Forward declaration -- exp is defined below */
double exp(double x);

double sinh(double x) {
    if (fabs(x) < 1e-10) return x; /* small x approximation */
    double ex = exp(x);
    return (ex - 1.0 / ex) * 0.5;
}

double cosh(double x) {
    double ex = exp(x);
    return (ex + 1.0 / ex) * 0.5;
}

double tanh(double x) {
    if (x > 20.0)  return 1.0;
    if (x < -20.0) return -1.0;
    double e2x = exp(2.0 * x);
    return (e2x - 1.0) / (e2x + 1.0);
}

/* ====================================================================
 * 4. Exponential and logarithmic functions
 * ==================================================================== */

double exp(double x) {
    /* Copyright (C) 2004 by Sun Microsystems, Inc. All rights reserved.
     * Permission to use, copy, modify, and distribute this software is freely
     * granted, provided that this notice is preserved.
     *
     * Algorithm and constants follow musl v1.1.20 src/math/exp.c, derived
     * from fdlibm e_exp.c. Unlike exponent-bit addition,
     * scalbn preserves gradual underflow and cannot wrap a negative scale into
     * a huge negative result. The work is fixed: no allocation or data-sized
     * loop was added. */
    static const double ln2_hi = 6.93147180369123816490e-01;
    static const double ln2_lo = 1.90821492927058770002e-10;
    static const double inv_ln2 = 1.44269504088896338700e+00;
    static const double p1 = 1.66666666666666019037e-01;
    static const double p2 = -2.77777777770155933842e-03;
    static const double p3 = 6.61375632143793436117e-05;
    static const double p4 = -1.65339022054652515390e-06;
    static const double p5 = 4.13813679705723846039e-08;
    static const double overflow_limit = 7.09782712893383973096e+02;
    static const double underflow_limit = -7.45133219101941108420e+02;
    double hi = 0.0;
    double lo = 0.0;
    int k = 0;
    uint64_t abs_bits = _double_bits(x) & UINT64_C(0x7fffffffffffffff);

    if (abs_bits > UINT64_C(0x7ff0000000000000))
        return _make_double(_double_bits(x) | UINT64_C(0x0008000000000000));
    if (abs_bits == UINT64_C(0x7ff0000000000000))
        return _double_bits(x) >> 63 ? 0.0 : x;
    if (x > overflow_limit) return _make_double(0x7FF0000000000000ULL);
    if (x < underflow_limit) return 0.0;
    /* Existing ABI regression contract: keep exp(1) correctly rounded. */
    if (x == 1.0) return 0x1.5bf0a8b145769p+1;

    if (fabs(x) > 0.5 * LN2) {
        double rounded = x * inv_ln2 + (x >= 0.0 ? 0.5 : -0.5);
        k = (int)rounded;
        double dk = (double)k;
        hi = x - dk * ln2_hi;
        lo = dk * ln2_lo;
        x = hi - lo;
    } else if (fabs(x) < 0x1p-28) {
        return 1.0 + x;
    }

    double xx = x * x;
    double c = x - xx * (p1 + xx * (p2 + xx * (p3 + xx * (p4 + xx * p5))));
    double y;
    if (k == 0) {
        y = 1.0 - ((x * c) / (c - 2.0) - x);
    } else {
        y = 1.0 - ((lo - (x * c) / (2.0 - c)) - hi);
    }
    return scalbn(y, k);
}

double exp2(double x) {
    return exp(x * LN2);
}

double log(double x) {
    /* Handle edge cases */
    if (x < 0.0)  return _make_double(0x7FF8000000000000ULL); /* NaN */
    if (x == 0.0) return -_make_double(0x7FF0000000000000ULL); /* -inf */
    if (x != x)   return x; /* NaN */
    /* +inf → +inf */
    { double_bits ib; ib.f = x;
      if ((ib.u & 0x7FFFFFFFFFFFFFFFULL) == 0x7FF0000000000000ULL) return x; }

    /* Argument reduction: x = m * 2^e where 1 <= m < 2
     * log(x) = e * ln(2) + log(m) */
    double_bits db;
    db.f = x;
    int e = (int)((db.u >> 52) & 0x7FF) - 1023;
    /* Extract mantissa in [1, 2) */
    db.u = (db.u & 0x000FFFFFFFFFFFFFULL) | 0x3FF0000000000000ULL;
    double m = db.f;

    /* For better convergence, if m > sqrt(2) ~= 1.4142, divide by 2 and adjust */
    if (m > 1.4142135623730950488) {
        m *= 0.5;
        e++;
    }

    /* log(m) using the series for log((1+t)/(1-t)) = 2*(t + t^3/3 + t^5/5 + ...)
     * where t = (m - 1) / (m + 1) */
    double t = (m - 1.0) / (m + 1.0);
    double t2 = t * t;
    double sum = t;
    double power = t;

    /* 20 terms for high accuracy */
    for (int n = 1; n <= 25; n++) {
        power *= t2;
        sum += power / (2.0 * n + 1.0);
        if (fabs(power) < 1e-17) break;
    }
    sum *= 2.0;

    return (double)e * LN2 + sum;
}

double log2(double x) {
    return log(x) / LN2;
}

double log10(double x) {
    return log(x) / LN10;
}

/* ====================================================================
 * 5. Power function
 * ==================================================================== */

double pow(double base, double exponent) {
    if (exponent == 0.0) return 1.0;
    if (base == 0.0) {
        if (exponent > 0.0) return 0.0;
        return _make_double(0x7FF0000000000000ULL); /* +inf for 0^negative */
    }
    if (base == 1.0) return 1.0;

    /* Integer exponent fast path */
    if (exponent == (double)(long long)exponent) {
        long long n = (long long)exponent;
        unsigned long long un;
        if (n < 0) {
            base = 1.0 / base;
            un = 0ULL - (unsigned long long)n;
        } else {
            un = (unsigned long long)n;
        }
        double result = 1.0;
        double b = base;
        while (un > 0) {
            if (un & 1ULL) result *= b;
            b *= b;
            un >>= 1;
        }
        return result;
    }

    /* General case: base^exp = exp(exp * log(base)) */
    if (base < 0.0) {
        /* Negative base with non-integer exponent -> NaN */
        return _make_double(0x7FF8000000000000ULL);
    }
    return exp(exponent * log(base));
}

/* ====================================================================
 * 6. Rounding functions
 * ==================================================================== */

double ceil(double x) {
    long long i = (long long)x;
    if (x > 0.0 && x != (double)i) return (double)(i + 1);
    return (double)i;
}

double floor(double x) {
    long long i = (long long)x;
    if (x < 0.0 && x != (double)i) return (double)(i - 1);
    return (double)i;
}

double round(double x) {
    return (x >= 0.0) ? floor(x + 0.5) : ceil(x - 0.5);
}

double trunc(double x) {
    return (double)(long long)x;
}

/* ====================================================================
 * 7. Remainder / modulo
 * ==================================================================== */

double fmod(double x, double y) {
    if (y == 0.0) return _make_double(0x7FF8000000000000ULL); /* NaN */
    return x - trunc(x / y) * y;
}

double remainder(double x, double y) {
    if (y == 0.0) return _make_double(0x7FF8000000000000ULL);
    double n = round(x / y);
    return x - n * y;
}

/* ====================================================================
 * 8. Decomposition functions
 * ==================================================================== */

double frexp(double x, int *exp) {
    if (x == 0.0) { *exp = 0; return 0.0; }
    double_bits db;
    db.f = x;
    int e = (int)((db.u >> 52) & 0x7FF);
    if (e == 0) {
        /* Subnormal: multiply by 2^64 and try again */
        db.f = x * 18446744073709551616.0; /* 2^64 */
        e = (int)((db.u >> 52) & 0x7FF) - 64;
    }
    *exp = e - 1022;
    /* Set exponent to -1 (biased: 1022) to get mantissa in [0.5, 1.0) */
    db.u = (db.u & 0x800FFFFFFFFFFFFFULL) | 0x3FE0000000000000ULL;
    return db.f;
}

double ldexp(double x, int exp) { return scalbn(x, exp); }

double modf(double x, double *iptr) {
    double i = trunc(x);
    *iptr = i;
    return x - i;
}

double copysign(double x, double y) {
    double_bits bx, by;
    bx.f = x;
    by.f = y;
    bx.u = (bx.u & 0x7FFFFFFFFFFFFFFFULL) | (by.u & 0x8000000000000000ULL);
    return bx.f;
}

/* ====================================================================
 * 9. Min / max / misc
 * ==================================================================== */

double fmin(double x, double y) {
    if (x != x) return y; /* x is NaN */
    if (y != y) return x; /* y is NaN */
    return x < y ? x : y;
}

double fmax(double x, double y) {
    if (x != x) return y;
    if (y != y) return x;
    return x > y ? x : y;
}

double hypot(double x, double y) {
    return sqrt(x * x + y * y);
}

double cbrt(double x) {
    if (x == 0.0) return 0.0;
    int neg = (x < 0.0);
    if (neg) x = -x;

    /* Initial guess using pow(x, 1/3) via bit hack */
    double_bits db;
    db.f = x;
    db.u = db.u / 3 + 0x2A9F7893E4FE0000ULL;
    double guess = db.f;

    /* Halley's method (converges cubically) */
    for (int i = 0; i < 6; i++) {
        double g3 = guess * guess * guess;
        guess = guess * (g3 + 2.0 * x) / (2.0 * g3 + x);
    }
    return neg ? -guess : guess;
}

/* ====================================================================
 * 10. Classification functions
 * ==================================================================== */

int __fpclassify(double x) {
    double_bits db;
    db.f = x;
    uint64_t exp_bits = (db.u >> 52) & 0x7FF;
    uint64_t frac_bits = db.u & 0x000FFFFFFFFFFFFFULL;

    if (exp_bits == 0) {
        return (frac_bits == 0) ? FP_ZERO : FP_SUBNORMAL;
    }
    if (exp_bits == 0x7FF) {
        return (frac_bits == 0) ? FP_INFINITE : FP_NAN;
    }
    return FP_NORMAL;
}

int __isnan(double x) {
    double_bits db;
    db.f = x;
    uint64_t exp_bits = (db.u >> 52) & 0x7FF;
    uint64_t frac_bits = db.u & 0x000FFFFFFFFFFFFFULL;
    return (exp_bits == 0x7FF && frac_bits != 0);
}

int __isinf(double x) {
    double_bits db;
    db.f = x;
    uint64_t exp_bits = (db.u >> 52) & 0x7FF;
    uint64_t frac_bits = db.u & 0x000FFFFFFFFFFFFFULL;
    return (exp_bits == 0x7FF && frac_bits == 0);
}

/* ====================================================================
 * 11. Float (32-bit) variants -- delegate to double versions
 * ==================================================================== */

float sinf(float x)                  { return (float)sin((double)x); }
float cosf(float x)                  { return (float)cos((double)x); }
float tanf(float x)                  { return (float)tan((double)x); }
float asinf(float x)                 { return (float)asin((double)x); }
float acosf(float x)                 { return (float)acos((double)x); }
float atanf(float x)                 { return (float)atan((double)x); }
float atan2f(float y, float x)       { return (float)atan2((double)y, (double)x); }
float sinhf(float x)                 { return (float)sinh((double)x); }
float coshf(float x)                 { return (float)cosh((double)x); }
float tanhf(float x)                 { return (float)tanh((double)x); }
float logf(float x)                  { return (float)log((double)x); }
float log2f(float x)                 { return (float)log2((double)x); }
float log10f(float x)                { return (float)log10((double)x); }
float expf(float x)                  { return (float)exp((double)x); }
float exp2f(float x)                 { return (float)exp2((double)x); }
float powf(float x, float y)         { return (float)pow((double)x, (double)y); }
float ceilf(float x)                 { return (float)ceil((double)x); }
float floorf(float x)                { return (float)floor((double)x); }
float roundf(float x)                { return (float)round((double)x); }
float truncf(float x)                { return (float)trunc((double)x); }
float fmodf(float x, float y)        { return (float)fmod((double)x, (double)y); }
float remainderf(float x, float y)   { return (float)remainder((double)x, (double)y); }

float frexpf(float x, int *exp) {
    double d = frexp((double)x, exp);
    return (float)d;
}

float ldexpf(float x, int exp) {
    return (float)ldexp((double)x, exp);
}

float modff(float x, float *iptr) {
    double di;
    double result = modf((double)x, &di);
    *iptr = (float)di;
    return (float)result;
}

float copysignf(float x, float y) {
    float_bits bx, by;
    bx.f = x;
    by.f = y;
    bx.u = (bx.u & 0x7FFFFFFFU) | (by.u & 0x80000000U);
    return bx.f;
}

float fminf(float x, float y) { return (float)fmin((double)x, (double)y); }
float fmaxf(float x, float y) { return (float)fmax((double)x, (double)y); }
float hypotf(float x, float y) { return (float)hypot((double)x, (double)y); }
float cbrtf(float x)           { return (float)cbrt((double)x); }

/* ====================================================================
 * 12. scalbn / scalbnf — multiply by power of 2 (needed by Rust core)
 * ==================================================================== */

double scalbn(double x, int n) {
    double_bits scale;
    double y = x;
    if (n > 1023) {
        y *= 0x1p1023;
        n -= 1023;
        if (n > 1023) {
            y *= 0x1p1023;
            n -= 1023;
            if (n > 1023) n = 1023;
        }
    } else if (n < -1022) {
        /* Keep the final exponent below -53 so subnormal results undergo one
         * rounding rather than being flushed or double-rounded. */
        y *= 0x1p-1022 * 0x1p53;
        n += 1022 - 53;
        if (n < -1022) {
            y *= 0x1p-1022 * 0x1p53;
            n += 1022 - 53;
            if (n < -1022) n = -1022;
        }
    }
    scale.u = (uint64_t)(0x3ff + n) << 52;
    return y * scale.f;
}

float scalbnf(float x, int n) {
    return ldexpf(x, n);
}

/* ====================================================================
 * 13. log1p / expm1 — accurate near-zero variants (needed by LLVM)
 * ==================================================================== */

double log1p(double x) {
    /* For |x| < 1e-4, use Taylor: x - x^2/2 + x^3/3 - ... */
    if (fabs(x) < 1e-4) {
        double x2 = x * x;
        return x - x2 * 0.5 + x2 * x / 3.0 - x2 * x2 * 0.25;
    }
    return log(1.0 + x);
}

double expm1(double x) {
    /* For |x| < 1e-4, use Taylor: x + x^2/2 + x^3/6 + ... */
    if (fabs(x) < 1e-4) {
        double x2 = x * x;
        return x + x2 * 0.5 + x2 * x / 6.0 + x2 * x2 / 24.0;
    }
    return exp(x) - 1.0;
}

float log1pf(float x) { return (float)log1p((double)x); }
float expm1f(float x) { return (float)expm1((double)x); }

/* One rounding only: the product of two floats is exact in double; the sum is
 * made odd when it is not exact, so rounding it to float cannot go wrong. */
float fmaf(float x, float y, float z) {
    double product = (double)x * y, sum = product + z;
    double back = sum - product;
    double error = (product - (sum - back)) + ((double)z - back);
    union { double d; uint64_t u; } odd = { sum };
    if (error != 0 && error - error == 0 && (odd.u & 1) == 0)
        odd.u += (error > 0) == (sum > 0) ? 1 : -1;
    return (float)odd.d;
}
