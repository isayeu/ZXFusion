#include "include/zx48_fp.h"

static int all_zero(const zx48_fp *value) {
    for (unsigned int i = 0; i < 5; ++i)
        if (value->bytes[i] != 0) return 0;
    return 1;
}

static int short_integer(const zx48_fp *value) {
    return value->bytes[0] == 0 &&
           (value->bytes[1] == 0 || value->bytes[1] == 0xff);
}

static int short_value(const zx48_fp *value) {
    unsigned int raw = (unsigned int)value->bytes[2] |
                       ((unsigned int)value->bytes[3] << 8);
    unsigned int magnitude = value->bytes[1] == 0xff ? (0u - raw) & 0xffffu : raw;
    return value->bytes[1] == 0xff ? -(int)magnitude : (int)magnitude;
}

static void store_short(zx48_fp *value, int number) {
    unsigned int word = (unsigned int)number & 0xffffu;
    value->bytes[0] = 0;
    value->bytes[1] = number < 0 ? 0xff : 0;
    value->bytes[2] = (uint8_t)word;
    value->bytes[3] = (uint8_t)(word >> 8);
    value->bytes[4] = 0;
}

void zx48_fp_from_bytes(zx48_fp *value, const uint8_t bytes[5]) {
    for (unsigned int i = 0; i < 5; ++i) value->bytes[i] = bytes[i];
}

void zx48_fp_to_bytes(const zx48_fp *value, uint8_t bytes[5]) {
    for (unsigned int i = 0; i < 5; ++i) bytes[i] = value->bytes[i];
}

static uint64_t mantissa(const zx48_fp *value) {
    return 0x80000000ULL |
        ((uint64_t)(value->bytes[1] & 0x7f) << 24) |
        ((uint64_t)value->bytes[2] << 16) |
        ((uint64_t)value->bytes[3] << 8) | value->bytes[4];
}

static int sign(const zx48_fp *value) { return (value->bytes[1] & 0x80) != 0; }

static int64_t shift_addend(int64_t value, unsigned int distance) {
    if (!distance) return value;
    if (distance >= 63u) return 0;
    int64_t divisor = (int64_t)(UINT64_C(1) << distance);
    int64_t remainder = value % divisor;
    int64_t shifted = value / divisor;
    /* SRA's final carry is exactly original bit (distance - 1), not an OR
     * of every discarded bit. ROM calls ADD_BACK only when that guard bit is
     * set. Arithmetic shift floors negative values before this correction. */
    if (remainder < 0) --shifted;
    if (((uint64_t)value >> (distance - 1u)) & 1u) ++shifted;
    return shifted;
}

static int pack(zx48_fp *out, int negative, int exponent, uint64_t magnitude) {
    for (unsigned int i = 0; i < 5; ++i) out->bytes[i] = 0;
    if (magnitude == 0) return ZX48_FP_OK;
    while (magnitude >= 0x100000000ULL) {
        magnitude >>= 1;
        ++exponent;
    }
    while (magnitude < 0x80000000ULL) {
        magnitude <<= 1;
        --exponent;
    }
    /* TEST_NORM's near-underflow path returns the smallest normalized
     * number when the unnormalised exponent is exactly zero and the hidden
     * high bit is present. A lower exponent is flushed to ROM zero. */
    if (exponent < 0) return ZX48_FP_OK;
    if (exponent == 0) {
        if (magnitude < 0x80000000ULL) return ZX48_FP_OK;
        exponent = 1;
        magnitude = 0x80000000ULL;
    }
    if (exponent > 255) return ZX48_FP_OVERFLOW;
    out->bytes[0] = (uint8_t)exponent;
    out->bytes[1] = (uint8_t)((magnitude >> 24) & 0x7f);
    if (negative) out->bytes[1] |= 0x80;
    out->bytes[2] = (uint8_t)(magnitude >> 16);
    out->bytes[3] = (uint8_t)(magnitude >> 8);
    out->bytes[4] = (uint8_t)magnitude;
    return ZX48_FP_OK;
}

/* INT_FETCH returns an unsigned magnitude plus a separate 00/FF sign. The
 * two-byte field itself is stored in two's-complement form for negatives. */
static int to_float(const zx48_fp *source, zx48_fp *out) {
    if (!short_integer(source)) { *out = *source; return ZX48_FP_OK; }
    int number = short_value(source);
    if (!number) {
        for (unsigned int i = 0; i < 5; ++i) out->bytes[i] = 0;
        return ZX48_FP_OK;
    }
    uint64_t magnitude = number < 0 ? (uint64_t)(-(int64_t)number) : (uint64_t)number;
    int top = 0;
    for (uint64_t scan = magnitude; scan >>= 1; ++top) { }
    uint64_t mant = magnitude << (31 - top);
    return pack(out, number < 0, top + 129, mant);
}

int zx48_fp_restack(const zx48_fp *source, zx48_fp *result) {
    if (!source || !result) return ZX48_FP_OVERFLOW;
    return to_float(source, result);
}

void zx48_fp_negate(zx48_fp *value) {
    if (short_integer(value)) {
        int number = short_value(value);
        if (number != -32768) {
            store_short(value, -number);
            return;
        }
        zx48_fp full;
        (void)to_float(value, &full);
        full.bytes[1] ^= 0x80;
        *value = full;
        return;
    }
    if (!all_zero(value)) value->bytes[1] ^= 0x80;
}

static int add_float(const zx48_fp *left, const zx48_fp *right, zx48_fp *result) {
    if (all_zero(left)) { *result = *right; return ZX48_FP_OK; }
    if (all_zero(right)) { *result = *left; return ZX48_FP_OK; }
    int exponent = left->bytes[0] > right->bytes[0] ? left->bytes[0] : right->bytes[0];
    unsigned int dl = (unsigned int)(exponent - left->bytes[0]);
    unsigned int dr = (unsigned int)(exponent - right->bytes[0]);
    int64_t lm = sign(left) ? -(int64_t)mantissa(left) : (int64_t)mantissa(left);
    int64_t rm = sign(right) ? -(int64_t)mantissa(right) : (int64_t)mantissa(right);
    /* SHIFT_FP (2FDD) carries a lost low bit back through ADD_BACK (3004). */
    lm = shift_addend(lm, dl);
    rm = shift_addend(rm, dr);
    int64_t sum = lm + rm;
    if (sum == 0) { for (unsigned int i = 0; i < 5; ++i) result->bytes[i] = 0; return ZX48_FP_OK; }
    int negative = sum < 0;
    uint64_t magnitude = negative ? (uint64_t)(-(sum + 1)) + 1 : (uint64_t)sum;
    return pack(result, negative, exponent, magnitude);
}

int zx48_fp_add(const zx48_fp *left, const zx48_fp *right, zx48_fp *result) {
    if (short_integer(left) && short_integer(right)) {
        int64_t sum = (int64_t)short_value(left) + short_value(right);
        /* The ROM's short ADD has a documented historical exception: -65536
         * remains on the stack as 00 FF 00 00 00 (an invalid minus-zero
         * encoding), even though all later INT_FETCH users read it as zero. */
        if (sum >= -65536 && sum <= 65535) {
            store_short(result, (int)sum);
            return ZX48_FP_OK;
        }
    }
    zx48_fp full_left, full_right;
    int status = to_float(left, &full_left);
    if (status) return status;
    status = to_float(right, &full_right);
    if (status) return status;
    return add_float(&full_left, &full_right, result);
}

int zx48_fp_sub(const zx48_fp *left, const zx48_fp *right, zx48_fp *result) {
    if (short_integer(left) && short_integer(right)) {
        int64_t difference = (int64_t)short_value(left) - short_value(right);
        if (difference >= -65535 && difference <= 65535) {
            store_short(result, (int)difference);
            return ZX48_FP_OK;
        }
    }
    zx48_fp full_left, full_right;
    int status = to_float(left, &full_left);
    if (status) return status;
    status = to_float(right, &full_right);
    if (status) return status;
    if (!all_zero(&full_right)) full_right.bytes[1] ^= 0x80;
    return add_float(&full_left, &full_right, result);
}

int zx48_fp_mul(const zx48_fp *left, const zx48_fp *right, zx48_fp *result) {
    if (short_integer(left) && short_integer(right)) {
        int64_t product = (int64_t)short_value(left) * short_value(right);
        if (product >= -65535 && product <= 65535) {
            store_short(result, (int)product);
            return ZX48_FP_OK;
        }
    }
    zx48_fp full_left, full_right;
    int status = to_float(left, &full_left);
    if (status) return status;
    status = to_float(right, &full_right);
    if (status) return status;
    if (all_zero(&full_left) || all_zero(&full_right)) {
        for (unsigned int i = 0; i < 5; ++i) result->bytes[i] = 0;
        return ZX48_FP_OK;
    }
    __uint128_t product = (__uint128_t)mantissa(&full_left) * mantissa(&full_right);
    unsigned int shift = (product & (((__uint128_t)1) << 63)) ? 32u : 31u;
    uint64_t magnitude = (uint64_t)(product >> shift);
    /* MUL runs 33 shift/add passes. The extra low result bit survives in A
     * until NORMALISE, where ADD_BACK rounds the retained 32-bit mantissa up
     * when that guard bit is set (L3186-L318B). Dropping it here made some
     * ordinary products one ROM ULP too small, e.g. COS(PI/3)'s first range
     * reduction multiply. */
    unsigned int guard = (unsigned int)((product >> (shift - 1u)) & 1u);
    magnitude += guard;
    int exponent = (int)full_left.bytes[0] + (int)full_right.bytes[0] - 160 + (int)shift;
    return pack(result, sign(&full_left) != sign(&full_right), exponent, magnitude);
}

int zx48_fp_div(const zx48_fp *left, const zx48_fp *right, zx48_fp *result) {
    zx48_fp full_left, full_right;
    int status = to_float(left, &full_left);
    if (status) return status;
    status = to_float(right, &full_right);
    if (status) return status;
    if (all_zero(&full_right)) return ZX48_FP_DIVIDE_BY_ZERO;
    if (all_zero(&full_left)) {
        for (unsigned int i = 0; i < 5; ++i) result->bytes[i] = 0;
        return ZX48_FP_OK;
    }

    /* DIVISION (31AF) forms a 32-bit quotient with restoring division, then
     * enters the common exponent/normalisation path used by MUL. The ROM has
     * a documented bad branch at 31FF: it retries DIV_START rather than
     * DIV_34TH, so the final rounding bit can be absent. Match the retained
     * 32-bit quotient here; the 34th-bit quirk remains a separately measured
     * ROM-compatibility edge and must not be hidden behind host / or libm. */
    uint64_t numerator = mantissa(&full_left);
    uint64_t denominator = mantissa(&full_right);
    int exponent = (int)full_left.bytes[0] - (int)full_right.bytes[0];
    unsigned int shift = 31u;
    if (numerator < denominator) {
        shift = 32u;
        --exponent;
    }
    /* Reproduce the ROM's restoring quotient loop instead of relying on a
     * host integer divide. For numerator >= denominator the leading quotient
     * bit is produced by the initial trial subtraction; otherwise the first
     * bit arrives after one dividend shift. The loop then emits exactly the
     * 32 retained mantissa bits. The ROM's later 31FF branch is intentionally
     * not corrected here: it attempts its 34th-bit trial without shifting the
     * dividend, so that bit is zero for a normalized remainder. */
    uint64_t remainder = numerator;
    uint64_t quotient = 0;
    if (remainder >= denominator) {
        remainder -= denominator;
        quotient = 1;
    }
    for (unsigned int bit = 0; bit < shift; ++bit) {
        remainder <<= 1;
        quotient <<= 1;
        if (remainder >= denominator) {
            remainder -= denominator;
            quotient |= 1;
        }
    }
    return pack(result, sign(&full_left) != sign(&full_right),
                exponent + 129, quotient);
}
