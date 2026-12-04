#pragma once

#include <base/types.h>

// Fast, self-contained memcpy and memset implementations shared by base/mem.c
// and platform/platform_linux.c. Zero dependency on host libc / system headers
// (-nostdinc safe).
//
// Compiler loop-idiom recognition safety:
//   * Clang/GCC at -O3 / -flto can recognise a plain byte or word copy/fill
//     loop and rewrite it into a call to memcpy()/memset() itself, causing
//     infinite recursion when these functions ARE the binary's memcpy/memset.
//   * We guard against that in two independent ways on GCC/Clang:
//       1. COREC_NO_BUILTIN_MEM disables builtin/loop-idiom replacement on the
//          function itself.
//       2. COREC_MEM_BARRIER(p) places a zero-cost empty inline-asm barrier
//          once per 64- or 128-byte vector iteration, which breaks loop-idiom
//          matching even across LTO / single-TU unity inlining without blocking
//          wide SIMD loads/stores inside the iteration.

#if defined(__clang__)
#  ifdef __has_attribute
#    if __has_attribute(no_builtin)
#      define COREC_NO_BUILTIN_MEM __attribute__((no_builtin("memcpy", "memset", "memmove")))
#    endif
#  endif
#elif defined(__GNUC__) && !defined(__TINYC__)
#  define COREC_NO_BUILTIN_MEM __attribute__((optimize("no-tree-loop-distribute-patterns")))
#endif
#ifndef COREC_NO_BUILTIN_MEM
#  define COREC_NO_BUILTIN_MEM
#endif

#if (defined(__clang__) || defined(__GNUC__)) && !defined(__TINYC__) && !defined(__wasm__)

typedef uint16_t corec_u16_u __attribute__((aligned(1), may_alias));
typedef uint32_t corec_u32_u __attribute__((aligned(1), may_alias));
typedef uint64_t corec_u64_u __attribute__((aligned(1), may_alias));
typedef unsigned char corec_v16u8 __attribute__((vector_size(16), aligned(1), may_alias));
#if defined(__AVX2__)
typedef unsigned char corec_v32u8 __attribute__((vector_size(32), aligned(1), may_alias));
#endif
#define COREC_MEM_BARRIER(p) __asm__ volatile("" : "+r"(p) :: "memory")

static inline COREC_NO_BUILTIN_MEM void *corec_fast_memcpy(void *dest, const void *src, size_t n) {
    unsigned char *d = (unsigned char *)dest;
    const unsigned char *s = (const unsigned char *)src;
    if (n <= 16) {
        if (n >= 8) {
            corec_u64_u a = *(const corec_u64_u *)s;
            corec_u64_u b = *(const corec_u64_u *)(s + n - 8);
            *(corec_u64_u *)d = a;
            *(corec_u64_u *)(d + n - 8) = b;
            return dest;
        }
        if (n >= 4) {
            corec_u32_u a = *(const corec_u32_u *)s;
            corec_u32_u b = *(const corec_u32_u *)(s + n - 4);
            *(corec_u32_u *)d = a;
            *(corec_u32_u *)(d + n - 4) = b;
            return dest;
        }
        if (n >= 2) {
            corec_u16_u a = *(const corec_u16_u *)s;
            unsigned char b = s[n - 1];
            *(corec_u16_u *)d = a;
            d[n - 1] = b;
            return dest;
        }
        if (n == 1) *d = *s;
        return dest;
    }
    if (n <= 32) {
        corec_v16u8 a = *(const corec_v16u8 *)s;
        corec_v16u8 b = *(const corec_v16u8 *)(s + n - 16);
        *(corec_v16u8 *)d = a;
        *(corec_v16u8 *)(d + n - 16) = b;
        return dest;
    }
    if (n <= 64) {
        corec_v16u8 a = *(const corec_v16u8 *)s;
        corec_v16u8 b = *(const corec_v16u8 *)(s + 16);
        corec_v16u8 c = *(const corec_v16u8 *)(s + n - 32);
        corec_v16u8 e = *(const corec_v16u8 *)(s + n - 16);
        *(corec_v16u8 *)d = a;
        *(corec_v16u8 *)(d + 16) = b;
        *(corec_v16u8 *)(d + n - 32) = c;
        *(corec_v16u8 *)(d + n - 16) = e;
        return dest;
    }
#if defined(__AVX2__)
    corec_v32u8 head = *(const corec_v32u8 *)s;
    *(corec_v32u8 *)d = head;
    size_t off = 32 - ((uintptr_t)d & 31);
    unsigned char *p = d + off;
    const unsigned char *q = s + off;
    unsigned char *end = d + n;
    while (p + 128 <= end) {
        corec_v32u8 v0 = *(const corec_v32u8 *)(q);
        corec_v32u8 v1 = *(const corec_v32u8 *)(q + 32);
        corec_v32u8 v2 = *(const corec_v32u8 *)(q + 64);
        corec_v32u8 v3 = *(const corec_v32u8 *)(q + 96);
        *(corec_v32u8 *)(p) = v0;
        *(corec_v32u8 *)(p + 32) = v1;
        *(corec_v32u8 *)(p + 64) = v2;
        *(corec_v32u8 *)(p + 96) = v3;
        p += 128;
        q += 128;
        COREC_MEM_BARRIER(p);
    }
    while (p + 32 <= end) {
        *(corec_v32u8 *)p = *(const corec_v32u8 *)q;
        p += 32;
        q += 32;
        COREC_MEM_BARRIER(p);
    }
    corec_v32u8 tail = *(const corec_v32u8 *)(s + n - 32);
    *(corec_v32u8 *)(end - 32) = tail;
    return dest;
#elif defined(__aarch64__)
    corec_v16u8 head = *(const corec_v16u8 *)s;
    *(corec_v16u8 *)d = head;
    size_t off = 16 - ((uintptr_t)d & 15);
    unsigned char *p = d + off;
    const unsigned char *q = s + off;
    unsigned char *end = d + n;
    while (p + 128 <= end) {
        corec_v16u8 v0 = *(const corec_v16u8 *)(q);
        corec_v16u8 v1 = *(const corec_v16u8 *)(q + 16);
        corec_v16u8 v2 = *(const corec_v16u8 *)(q + 32);
        corec_v16u8 v3 = *(const corec_v16u8 *)(q + 48);
        corec_v16u8 v4 = *(const corec_v16u8 *)(q + 64);
        corec_v16u8 v5 = *(const corec_v16u8 *)(q + 80);
        corec_v16u8 v6 = *(const corec_v16u8 *)(q + 96);
        corec_v16u8 v7 = *(const corec_v16u8 *)(q + 112);
        *(corec_v16u8 *)(p) = v0;
        *(corec_v16u8 *)(p + 16) = v1;
        *(corec_v16u8 *)(p + 32) = v2;
        *(corec_v16u8 *)(p + 48) = v3;
        *(corec_v16u8 *)(p + 64) = v4;
        *(corec_v16u8 *)(p + 80) = v5;
        *(corec_v16u8 *)(p + 96) = v6;
        *(corec_v16u8 *)(p + 112) = v7;
        p += 128;
        q += 128;
        COREC_MEM_BARRIER(p);
    }
    while (p + 32 <= end) {
        corec_v16u8 v0 = *(const corec_v16u8 *)(q);
        corec_v16u8 v1 = *(const corec_v16u8 *)(q + 16);
        *(corec_v16u8 *)(p) = v0;
        *(corec_v16u8 *)(p + 16) = v1;
        p += 32;
        q += 32;
        COREC_MEM_BARRIER(p);
    }
    corec_v16u8 t0 = *(const corec_v16u8 *)(s + n - 32);
    corec_v16u8 t1 = *(const corec_v16u8 *)(s + n - 16);
    *(corec_v16u8 *)(end - 32) = t0;
    *(corec_v16u8 *)(end - 16) = t1;
    return dest;
#else
    corec_v16u8 head = *(const corec_v16u8 *)s;
    *(corec_v16u8 *)d = head;
    size_t off = 16 - ((uintptr_t)d & 15);
    unsigned char *p = d + off;
    const unsigned char *q = s + off;
    unsigned char *end = d + n;
    while (p + 64 <= end) {
        corec_v16u8 v0 = *(const corec_v16u8 *)(q);
        corec_v16u8 v1 = *(const corec_v16u8 *)(q + 16);
        corec_v16u8 v2 = *(const corec_v16u8 *)(q + 32);
        corec_v16u8 v3 = *(const corec_v16u8 *)(q + 48);
        *(corec_v16u8 *)(p) = v0;
        *(corec_v16u8 *)(p + 16) = v1;
        *(corec_v16u8 *)(p + 32) = v2;
        *(corec_v16u8 *)(p + 48) = v3;
        p += 64;
        q += 64;
        COREC_MEM_BARRIER(p);
    }
    while (p + 16 <= end) {
        *(corec_v16u8 *)p = *(const corec_v16u8 *)q;
        p += 16;
        q += 16;
        COREC_MEM_BARRIER(p);
    }
    corec_v16u8 tail = *(const corec_v16u8 *)(s + n - 16);
    *(corec_v16u8 *)(end - 16) = tail;
    return dest;
#endif
}

static inline COREC_NO_BUILTIN_MEM void *corec_fast_memset(void *dest, int c, size_t n) {
    unsigned char *d = (unsigned char *)dest;
    unsigned char b = (unsigned char)c;
    uint64_t w64 = (uint64_t)b * 0x0101010101010101ULL;
    if (n <= 16) {
        if (n >= 8) {
            *(corec_u64_u *)d = w64;
            *(corec_u64_u *)(d + n - 8) = w64;
            return dest;
        }
        if (n >= 4) {
            uint32_t w32 = (uint32_t)w64;
            *(corec_u32_u *)d = w32;
            *(corec_u32_u *)(d + n - 4) = w32;
            return dest;
        }
        if (n >= 2) {
            uint16_t w16 = (uint16_t)w64;
            *(corec_u16_u *)d = w16;
            d[n - 1] = b;
            return dest;
        }
        if (n == 1) *d = b;
        return dest;
    }
    corec_v16u8 v16 = { b,b,b,b, b,b,b,b, b,b,b,b, b,b,b,b };
    if (n <= 32) {
        *(corec_v16u8 *)d = v16;
        *(corec_v16u8 *)(d + n - 16) = v16;
        return dest;
    }
    if (n <= 64) {
        *(corec_v16u8 *)d = v16;
        *(corec_v16u8 *)(d + 16) = v16;
        *(corec_v16u8 *)(d + n - 32) = v16;
        *(corec_v16u8 *)(d + n - 16) = v16;
        return dest;
    }
#if defined(__AVX2__)
    corec_v32u8 v32 = { b,b,b,b, b,b,b,b, b,b,b,b, b,b,b,b,
                        b,b,b,b, b,b,b,b, b,b,b,b, b,b,b,b };
    *(corec_v32u8 *)d = v32;
    size_t off = 32 - ((uintptr_t)d & 31);
    unsigned char *p = d + off;
    unsigned char *end = d + n;
    while (p + 128 <= end) {
        *(corec_v32u8 *)(p) = v32;
        *(corec_v32u8 *)(p + 32) = v32;
        *(corec_v32u8 *)(p + 64) = v32;
        *(corec_v32u8 *)(p + 96) = v32;
        p += 128;
        COREC_MEM_BARRIER(p);
    }
    while (p + 32 <= end) {
        *(corec_v32u8 *)p = v32;
        p += 32;
        COREC_MEM_BARRIER(p);
    }
    *(corec_v32u8 *)(end - 32) = v32;
    return dest;
#elif defined(__aarch64__)
    *(corec_v16u8 *)d = v16;
    size_t off = 16 - ((uintptr_t)d & 15);
    unsigned char *p = d + off;
    unsigned char *end = d + n;
    while (p + 128 <= end) {
        *(corec_v16u8 *)(p) = v16;
        *(corec_v16u8 *)(p + 16) = v16;
        *(corec_v16u8 *)(p + 32) = v16;
        *(corec_v16u8 *)(p + 48) = v16;
        *(corec_v16u8 *)(p + 64) = v16;
        *(corec_v16u8 *)(p + 80) = v16;
        *(corec_v16u8 *)(p + 96) = v16;
        *(corec_v16u8 *)(p + 112) = v16;
        p += 128;
        COREC_MEM_BARRIER(p);
    }
    while (p + 32 <= end) {
        *(corec_v16u8 *)(p) = v16;
        *(corec_v16u8 *)(p + 16) = v16;
        p += 32;
        COREC_MEM_BARRIER(p);
    }
    *(corec_v16u8 *)(end - 32) = v16;
    *(corec_v16u8 *)(end - 16) = v16;
    return dest;
#else
    *(corec_v16u8 *)d = v16;
    size_t off = 16 - ((uintptr_t)d & 15);
    unsigned char *p = d + off;
    unsigned char *end = d + n;
    while (p + 64 <= end) {
        *(corec_v16u8 *)(p) = v16;
        *(corec_v16u8 *)(p + 16) = v16;
        *(corec_v16u8 *)(p + 32) = v16;
        *(corec_v16u8 *)(p + 48) = v16;
        p += 64;
        COREC_MEM_BARRIER(p);
    }
    while (p + 16 <= end) {
        *(corec_v16u8 *)p = v16;
        p += 16;
        COREC_MEM_BARRIER(p);
    }
    *(corec_v16u8 *)(end - 16) = v16;
    return dest;
#endif
}

#else

// Portable 64-bit word path for tinyC self-hosting, WebAssembly, and MSVC.
#if (defined(__clang__) || defined(__GNUC__)) && !defined(__TINYC__)
typedef uint64_t corec_u64_u __attribute__((aligned(1), may_alias));
#else
typedef uint64_t corec_u64_u;
#endif

static inline COREC_NO_BUILTIN_MEM void *corec_fast_memcpy(void *dest, const void *src, size_t n) {
    unsigned char *d = (unsigned char *)dest;
    const unsigned char *s = (const unsigned char *)src;
    size_t i = 0;
    while (i + 32 <= n) {
        corec_u64_u v0 = *(const corec_u64_u *)(s + i);
        corec_u64_u v1 = *(const corec_u64_u *)(s + i + 8);
        corec_u64_u v2 = *(const corec_u64_u *)(s + i + 16);
        corec_u64_u v3 = *(const corec_u64_u *)(s + i + 24);
        *(corec_u64_u *)(d + i) = v0;
        *(corec_u64_u *)(d + i + 8) = v1;
        *(corec_u64_u *)(d + i + 16) = v2;
        *(corec_u64_u *)(d + i + 24) = v3;
        i += 32;
    }
    while (i + 8 <= n) {
        *(corec_u64_u *)(d + i) = *(const corec_u64_u *)(s + i);
        i += 8;
    }
    while (i < n) {
        d[i] = s[i];
        i++;
    }
    return dest;
}

static inline COREC_NO_BUILTIN_MEM void *corec_fast_memset(void *dest, int c, size_t n) {
    unsigned char *d = (unsigned char *)dest;
    unsigned char b = (unsigned char)c;
    uint64_t w64 = (uint64_t)b * 0x0101010101010101ULL;
    size_t i = 0;
    while (i + 32 <= n) {
        *(corec_u64_u *)(d + i) = w64;
        *(corec_u64_u *)(d + i + 8) = w64;
        *(corec_u64_u *)(d + i + 16) = w64;
        *(corec_u64_u *)(d + i + 24) = w64;
        i += 32;
    }
    while (i + 8 <= n) {
        *(corec_u64_u *)(d + i) = w64;
        i += 8;
    }
    while (i < n) {
        d[i] = b;
        i++;
    }
    return dest;
}

#endif
