#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <inttypes.h>

typedef struct {
    size_t capacity; // number of uint64_t allocated in items
    size_t count; // number of uint64_t actually used, 0 = value 0
    uint64_t *items; // little-endian limbs, items[0] = least significant
} BigNum;

// Create a BigNum with initial capacity
BigNum bn_new(size_t capacity) {
    BigNum n;
    n.capacity = capacity? capacity : 1;
    n.count = 0;
    n.items = (uint64_t *)calloc(n.capacity, sizeof(uint64_t));
    if (!n.items) {
        fprintf(stderr, "Memory allocation failed\n");
        exit(1);
    }
    return n;
}

// Free memory
void bn_free(BigNum *n) {
    free(n->items);
    n->items = NULL;
    n->capacity = n->count = 0;
}

// Ensure capacity >= needed, grow by ~1.5x
void bn_reserve(BigNum *n, size_t needed) {
    if (needed <= n->capacity) return;
    size_t new_cap = n->capacity;
    while (new_cap < needed) new_cap = new_cap + new_cap / 2 + 1;
    uint64_t *tmp = (uint64_t *)realloc(n->items, new_cap * sizeof(uint64_t));
    if (!tmp) {
        fprintf(stderr, "Memory reallocation failed\n");
        exit(1);
    }
    // zero new elements
    memset(tmp + n->capacity, 0, (new_cap - n->capacity) * sizeof(uint64_t));
    n->items = tmp;
    n->capacity = new_cap;
}

// Set BigNum to a small value
void bn_set_u64(BigNum *n, uint64_t val) {
    if (val == 0) {
        n->count = 0;
        return;
    }
    bn_reserve(n, 1);
    n->items[0] = val;
    n->count = 1;
}

// Copy src -> dst
void bn_copy(BigNum *dst, const BigNum *src) {
    bn_reserve(dst, src->count);
    memcpy(dst->items, src->items, src->count * sizeof(uint64_t));
    dst->count = src->count;
}

// dst = a + b. Works if dst aliases a or b.
void bn_add(BigNum *dst, const BigNum *a, const BigNum *b) {
    size_t max_count = a->count > b->count? a->count : b->count;
    bn_reserve(dst, max_count + 1);

    uint64_t carry = 0;
    size_t i = 0;
    for (; i < max_count; i++) {
        uint64_t av = i < a->count? a->items[i] : 0;
        uint64_t bv = i < b->count? b->items[i] : 0;
        // Use 128-bit temp if available, else do careful add
        #if defined(__SIZEOF_INT128__)
            unsigned __int128 sum = (unsigned __int128)av + bv + carry;
            dst->items[i] = (uint64_t)sum;
            carry = (uint64_t)(sum >> 64);
        #else
            uint64_t sum = av + carry;
            carry = sum < carry; // detect overflow
            sum += bv;
            carry += sum < bv; // detect overflow
            dst->items[i] = sum;
        #endif
    }
    if (carry) {
        dst->items[i++] = carry;
    }
    dst->count = i;
    // Trim leading zeros just in case
    while (dst->count > 0 && dst->items[dst->count - 1] == 0) dst->count--;
}

// Print BigNum in decimal
void bn_print_dec(const BigNum *n) {
    if (n->count == 0) {
        putchar('0');
        return;
    }
    // Convert base 2^64 -> base 10^19 for printing
    // Work on a copy since we do destructive division
    BigNum tmp;
    tmp = bn_new(n->count);
    bn_copy(&tmp, n);

    const uint64_t BASE_DEC = 10000000000000000000ULL; // 10^19
    size_t out_cap = n->count * 4; // generous
    uint64_t *dec_digits = (uint64_t *)malloc(out_cap * sizeof(uint64_t));
    size_t dec_count = 0;

    while (tmp.count > 0) {
        uint64_t remainder = 0;
        for (int i = (int)tmp.count - 1; i >= 0; i--) {
            #if defined(__SIZEOF_INT128__)
                unsigned __int128 cur = ((unsigned __int128)remainder << 64) | tmp.items[i];
                tmp.items[i] = (uint64_t)(cur / BASE_DEC);
                remainder = (uint64_t)(cur % BASE_DEC);
            #else
                // fallback: use double-word division algorithm
                uint64_t hi = remainder;
                uint64_t lo = tmp.items[i];
                // __udivti3 not portable, so do manual
                // For simplicity, assume __int128 on most 64-bit compilers
                // If not available, you'd implement double-word div here
                remainder = 0; // placeholder to avoid compile error
                tmp.items[i] = 0;
            #endif
        }
        dec_digits[dec_count++] = remainder;
        while (tmp.count > 0 && tmp.items[tmp.count - 1] == 0) tmp.count--;
    }

    // Print most significant group first
    printf("%" PRIu64, dec_digits[dec_count - 1]);
    for (int i = (int)dec_count - 2; i >= 0; i--) {
        printf("%019" PRIu64, dec_digits[i]); // pad with zeros
    }

    free(dec_digits);
    bn_free(&tmp);
}

// Compute Fibonacci(n) with infinite precision
void fib_bignum(uint64_t n, BigNum *result) {
    BigNum a = bn_new(1);
    BigNum b = bn_new(1);
    bn_set_u64(&a, 0); // F(0) = 0
    bn_set_u64(&b, 1); // F(1) = 1

    if (n == 0) {
        bn_set_u64(result, 0);
        bn_free(&a);
        bn_free(&b);
        return;
    }
    if (n == 1) {
        bn_set_u64(result, 1);
        bn_free(&a);
        bn_free(&b);
        return;
    }

    BigNum tmp = bn_new(1);
    for (uint64_t i = 2; i <= n; i++) {
        fprintf(stderr, "F(%" PRIu64 ")\n", i);
        bn_add(&tmp, &a, &b); // tmp = a + b
        // rotate: a = b, b = tmp
        BigNum swap = a;
        a = b;
        b = tmp;
        tmp = swap; // reuse old a as next tmp
    }
    bn_copy(result, &b);
    bn_free(&tmp);
    bn_free(&a);
    bn_free(&b);
}

int main(int argc, char **argv) {
    if (argc!= 2) {
        fprintf(stderr, "Usage: %s <n>\n", argv[0]);
        return 1;
    }

    uint64_t n = strtoull(argv[1], NULL, 10);
    BigNum fib = bn_new(2);
    fib_bignum(n, &fib);

    //printf("F(%" PRIu64 ") = ", n);
    bn_print_dec(&fib);
    printf("\n");

    bn_free(&fib);
    return 0;
}
