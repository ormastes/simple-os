/* Host test of the x86_64 kernel's f64 math ABI, linked against the function
 * bodies extracted from arch/x86_64/boot/baremetal_stubs.c. libm is the
 * reference, as it is for the hosted runtime. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>

double rt_math_pow(double, double);
double rt_math_exp(double);
double rt_math_log(double);
double rt_math_round(double);
double rt_math_min(double, double);
double rt_math_max(double, double);

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int same(double a, double b) {
    if (isnan(a) || isnan(b)) return isnan(a) && isnan(b);
    return a == b;
}
static int near(double a, double b, double rel) {
    if (isnan(a) || isnan(b) || isinf(a) || isinf(b) || b == 0.0) return same(a, b);
    return fabs(a - b) <= rel * fabs(b);
}

#ifdef BOX_ONLY
/* The prototypes of runtime_sffi.rs. volatile + the integer call in between
 * keep a stale xmm0 or rdi from making a wrong-register body look right. */
int64_t rt_value_float(double f);
double rt_value_as_float(int64_t v);
static double __attribute__((noinline)) scrub(int64_t i, double d) { return (double)i + d; }

int main(void) {
    static const double v[] = {0.0, 1.0, -1.0, 0.125, 22.4, 6.272, -13.0625, 1e300, -1e-300};
    enum { N = sizeof v / sizeof *v };
    int64_t box[N];
    volatile double sink = 0.0;
    for (int i = 0; i < N; i++) {
        sink = scrub(0x5a5a5a5a + i, 3.0);
        box[i] = rt_value_float(v[i]);
        CHECK((box[i] & 7) == 2);
    }
    for (int i = N - 1; i >= 0; i--) {
        sink = scrub(0x5a5a5a5a + i, 3.0);
        double got = rt_value_as_float(box[i]);
        /* the inline tag costs the low 3 mantissa bits */
        if (!near(got, v[i], 2e-15)) printf("  box %g -> %g\n", v[i], got);
        CHECK(near(got, v[i], 2e-15));
    }
    CHECK(rt_value_as_float(3 /* nil */) == 0.0);
    (void)sink;
    printf("box checks=%d failures=%d\n", checks, failures);
    return failures != 0;
}
#else
/* src/lib/gc_async_mut/gpu/engine2d/helpers/lcd_s32_tables.spl
 * _engine2d_lcd_preblend, the caller that halted the desktop. */
static int preblend(double (*p)(double, double), int bits, int a) {
    double gamma = 76.0 / 64.0, src = ((bits << 5) | (bits << 2) | (bits >> 1)) / 255.0, dst = 1.0 - src;
    double lin_src = p(src, gamma), lin_dst = p(dst, gamma), contrast = 51.0 / 255.0 * lin_dst;
    double c = a / 255.0, srca = c + (1.0 - c) * contrast * c, result = srca;
    if (!(src - dst < 1.0 / 256.0 && dst - src < 1.0 / 256.0))
        result = (p(lin_src * srca + (1.0 - srca) * lin_dst, 1.0 / gamma) - dst) / (src - dst);
    int v = (int)(255.0 * result + 0.5);
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

int main(void) {
    int differ = 0;
    for (int bits = 0; bits < 8; bits++)
        for (int a = 0; a < 256; a++) differ += preblend(rt_math_pow, bits, a) != preblend(pow, bits, a);
    CHECK(differ == 0);
    CHECK(preblend(rt_math_pow, 0, 0) == 0 && preblend(rt_math_pow, 0, 255) == 255);

    CHECK(rt_math_pow(2.0, 3.0) == 8.0);
    CHECK(rt_math_pow(2.0, -2.0) == 0.25);
    static const double v[] = {0.0, -0.0, 1.0, -1.0, 0.5, -0.5, 2.0, -2.0, 3.0, -3.0, 1.1875, 1e-300, 1e300,
                               70.0, 71.0, -71.0, 9007199254740993.0, INFINITY, -INFINITY, NAN};
    enum { N = sizeof v / sizeof *v };
    for (int i = 0; i < N; i++) {
        for (int j = 0; j < N; j++) {
            double got = rt_math_pow(v[i], v[j]), want = pow(v[i], v[j]);
            int zero_base_sign = v[i] == 0.0 || want == 0.0;
            checks++;
            if (!near(zero_base_sign ? fabs(got) : got, zero_base_sign ? fabs(want) : want, 2e-13)) {
                failures++;
                printf("FAIL pow(%g, %g) = %.17g want %.17g\n", v[i], v[j], got, want);
            }
            CHECK(same(rt_math_min(v[i], v[j]), fmin(v[i], v[j])));
            CHECK(same(rt_math_max(v[i], v[j]), fmax(v[i], v[j])));
        }
        CHECK(near(rt_math_log(v[i]), log(v[i]), 1e-14));
        CHECK(same(rt_math_round(v[i]), round(v[i])));
    }
    CHECK(near(rt_math_log(5e-324), log(5e-324), 1e-14));
    for (double x = -700.0; x < 709.0; x += 0.37) CHECK(near(rt_math_exp(x), exp(x), 1e-13));
    CHECK(rt_math_exp(-800.0) == 0.0 && isinf(rt_math_exp(800.0)) && isnan(rt_math_exp(NAN)));
    for (double x = -9.0; x <= 9.0; x += 0.125) CHECK(rt_math_round(x) == round(x));
    CHECK(rt_math_round(0.49999999999999994) == 0.0);
    CHECK(rt_math_round(4503599627370497.5) == round(4503599627370497.5));

    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
#endif
