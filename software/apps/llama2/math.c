/* Small freestanding FP32 math for the inference workload. Basic arithmetic
 * is lowered to the RV64IM libgcc software helpers. No floating-point ISA. */
#include "llama.h"

static float from_bits(uint32_t bits) {
    union { uint32_t u; float f; } v = {.u=bits};
    return v.f;
}

float llama_sqrt(float x) {
    union { uint32_t u; float f; } v = {.f=x};
    if ((v.u & 0x7fffffff) == 0) return x;
    if (v.u >> 31) return from_bits(0x7fc00000);
    if (v.u >= 0x7f800000) return x;
    int exponent = (int)(v.u >> 23) - 127;
    uint32_t mantissa = v.u & 0x7fffff;
    if ((v.u >> 23) == 0) {
        exponent = -126;
        while (!(mantissa & 0x800000)) { mantissa <<= 1; --exponent; }
    } else mantissa |= 0x800000;
    if (exponent % 2) { mantissa <<= 1; --exponent; }
    uint64_t radicand = (uint64_t)mantissa << 23;
    uint64_t remainder = radicand, result = 0, bit = UINT64_C(1) << 46;
    while (bit) {
        if (remainder >= result + bit) {
            remainder -= result + bit;
            result = (result >> 1) + bit;
        } else result >>= 1;
        bit >>= 2;
    }
    /* Nearest integer sqrt; ties cannot occur for an integer radicand. */
    if (remainder > result) ++result;
    if (result == 0x1000000) { result >>= 1; exponent += 2; }
    return from_bits((uint32_t)(exponent / 2 + 127) << 23 | ((uint32_t)result & 0x7fffff));
}

float llama_exp(float x) {
    if (x != x) return x;
    if (x > 88.722831726f) return from_bits(0x7f800000);
    if (x < -103.972084046f) return 0.0f;
    /* Range reduction using split ln(2), then a degree-7 Taylor polynomial
     * on [-ln(2)/2, ln(2)/2]. Validate against libm and full-model logits. */
    float kf = x * 1.4426950408889634f;
    int k = (int)(kf + (kf >= 0 ? 0.5f : -0.5f));
    float r = (x - k * 0.693145751953125f) - k * 1.428606765330187e-6f;
    float y = 1.0f / 5040.0f;
    y = 1.0f / 720.0f + r * y;
    y = 1.0f / 120.0f + r * y;
    y = 1.0f / 24.0f + r * y;
    y = 1.0f / 6.0f + r * y;
    y = 0.5f + r * y;
    y = 1.0f + r * y;
    y = 1.0f + r * y;
    if (k > 127) return (y * 2.0f) * from_bits(254u << 23);
    if (k < -126) return (y * from_bits((uint32_t)(k + 64 + 127) << 23)) * 0x1p-64f;
    return y * from_bits((uint32_t)(k + 127) << 23);
}
