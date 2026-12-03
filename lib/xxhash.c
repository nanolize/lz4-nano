/*
*  xxHash - Fast Hash algorithm
*  Copyright (C) 2012-2016, Yann Collet
*
*  BSD 2-Clause License (http://www.opensource.org/licenses/bsd-license.php)
*
*  Redistribution and use in source and binary forms, with or without
*  modification, are permitted provided that the following conditions are
*  met:
*
*  * Redistributions of source code must retain the above copyright
*  notice, this list of conditions and the following disclaimer.
*  * Redistributions in binary form must reproduce the above
*  copyright notice, this list of conditions and the following disclaimer
*  in the documentation and/or other materials provided with the
*  distribution.
*
*  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
*  "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
*  LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
*  A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
*  OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
*  SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
*  LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
*  DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
*  THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
*  (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
*  OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*
*  You can contact the author at :
*  - xxHash homepage: http://www.xxhash.com
*  - xxHash source repository : https://github.com/Cyan4973/xxHash
*/

/* XXH_FORCE_MEMORY_ACCESS : how unaligned memory is read.
 * 0 (default) : memcpy(). 1 : packed type (compiler extension). 2 : direct access (violates the C standard). */
#ifndef XXH_FORCE_MEMORY_ACCESS
#  if defined(__GNUC__) && ( defined(__ARM_ARCH_6__) || defined(__ARM_ARCH_6J__) \
                        || defined(__ARM_ARCH_6K__) || defined(__ARM_ARCH_6Z__) \
                        || defined(__ARM_ARCH_6ZK__) || defined(__ARM_ARCH_6T2__) )
#    define XXH_FORCE_MEMORY_ACCESS 2
#  elif (defined(__INTEL_COMPILER) && !defined(_WIN32)) || \
  (defined(__GNUC__) && ( defined(__ARM_ARCH_7__) || defined(__ARM_ARCH_7A__) \
                    || defined(__ARM_ARCH_7R__) || defined(__ARM_ARCH_7M__) \
                    || defined(__ARM_ARCH_7S__) ))
#    define XXH_FORCE_MEMORY_ACCESS 1
#  endif
#endif

/* 1 : a NULL input is hashed as an empty one, instead of being an error (update) or a crash (one-shot) */
#ifndef XXH_ACCEPT_NULL_INPUT_POINTER
#  define XXH_ACCEPT_NULL_INPUT_POINTER 0
#endif

/* 1 : read input in native byte order : faster on big-endian cpus, where results then differ from the specification */
#ifndef XXH_FORCE_NATIVE_FORMAT
#  define XXH_FORCE_NATIVE_FORMAT 0
#endif

/* 1 : one-shot functions read aligned input directly : only useful where unaligned reads are slow */
#ifndef XXH_FORCE_ALIGN_CHECK
#  if defined(__i386) || defined(_M_IX86) || defined(__x86_64__) || defined(_M_X64)
#    define XXH_FORCE_ALIGN_CHECK 0
#  else
#    define XXH_FORCE_ALIGN_CHECK 1
#  endif
#endif


#include <stdlib.h>
#include <string.h>

#define XXH_STATIC_LINKING_ONLY
#include "xxhash.h"

#if defined (_MSC_VER) && !defined (__clang__)
#  pragma warning(disable : 4127)      /* conditional expression is constant */
#  define FORCE_INLINE static __forceinline
#else
#  if defined (__cplusplus) || defined (__STDC_VERSION__) && __STDC_VERSION__ >= 199901L
#    if defined (__GNUC__) || defined (__clang__)
#      define FORCE_INLINE static inline __attribute__((always_inline))
#    else
#      define FORCE_INLINE static inline
#    endif
#  else
#    define FORCE_INLINE static
#  endif
#endif

#if !defined (__VMS) \
  && (defined (__cplusplus) \
  || (defined (__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L)) )
#  include <stdint.h>
   typedef uint8_t  xxh_u8;
   typedef uint32_t xxh_u32;
#  ifndef XXH_NO_LONG_LONG
   typedef uint64_t xxh_u64;
#  endif
#else
   typedef unsigned char xxh_u8;
   typedef unsigned int  xxh_u32;
#  ifndef XXH_NO_LONG_LONG
   typedef unsigned long long xxh_u64;
#  endif
#endif

#if (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS==2))
static xxh_u32 XXH_read32(const void* memPtr) { return *(const xxh_u32*) memPtr; }
#elif (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS==1))
typedef union { xxh_u32 u32; } __attribute__((packed)) xxh_unalign32;
static xxh_u32 XXH_read32(const void* ptr) { return ((const xxh_unalign32*)ptr)->u32; }
#else
static xxh_u32 XXH_read32(const void* memPtr)
{
    xxh_u32 val;
    memcpy(&val, memPtr, sizeof(val));
    return val;
}
#endif

#if defined(_MSC_VER)
#  define XXH_rotl32(x,r) _rotl(x,r)
#  define XXH_rotl64(x,r) _rotl64(x,r)
#else
#  define XXH_rotl32(x,r) (((x) << (r)) | ((x) >> (32 - (r))))
#  define XXH_rotl64(x,r) (((x) << (r)) | ((x) >> (64 - (r))))
#endif

#if defined(_MSC_VER)
#  define XXH_swap32 _byteswap_ulong
#  define XXH_swap64 _byteswap_uint64
#elif defined(__GNUC__) && (__GNUC__ * 100 + __GNUC_MINOR__ >= 403)
#  define XXH_swap32 __builtin_bswap32
#  define XXH_swap64 __builtin_bswap64
#else
static xxh_u32 XXH_swap32 (xxh_u32 x)
{
    return (x << 24) | ((x << 8) & 0x00ff0000) | ((x >> 8) & 0x0000ff00) | (x >> 24);
}
#  ifndef XXH_NO_LONG_LONG
static xxh_u64 XXH_swap64 (xxh_u64 x)
{
    return ((xxh_u64)XXH_swap32((xxh_u32)x) << 32) | XXH_swap32((xxh_u32)(x >> 32));
}
#  endif
#endif

/* XXH_CPU_LITTLE_ENDIAN can be set externally, to skip the detection */
#ifndef XXH_CPU_LITTLE_ENDIAN
static int XXH_isLittleEndian(void)
{
    const union { xxh_u32 u; xxh_u8 c[4]; } one = { 1 };
    return one.c[0];
}
#   define XXH_CPU_LITTLE_ENDIAN   XXH_isLittleEndian()
#endif

/* input is read as little-endian values, as the specification requires */
#define XXH_NATIVE_INPUT (XXH_CPU_LITTLE_ENDIAN || XXH_FORCE_NATIVE_FORMAT)

/* aligned : ptr is known to be aligned on 4 bytes (compile-time constant at call sites) */
FORCE_INLINE xxh_u32 XXH_get32(const void* ptr, int aligned)
{
    xxh_u32 const v = aligned ? *(const xxh_u32*)ptr : XXH_read32(ptr);
    return XXH_NATIVE_INPUT ? v : XXH_swap32(v);
}

#define XXH_STATIC_ASSERT(c)  { enum { XXH_sa = 1/(int)(!!(c)) }; }  /* use after variable declarations */

XXH_PUBLIC_API unsigned XXH_versionNumber (void) { return XXH_VERSION_NUMBER; }


/* ===== XXH32 ===== */

static const xxh_u32 PRIME32_1 = 2654435761U;
static const xxh_u32 PRIME32_2 = 2246822519U;
static const xxh_u32 PRIME32_3 = 3266489917U;
static const xxh_u32 PRIME32_4 =  668265263U;
static const xxh_u32 PRIME32_5 =  374761393U;

static xxh_u32 XXH32_round(xxh_u32 acc, xxh_u32 input)
{
    acc += input * PRIME32_2;
    acc  = XXH_rotl32(acc, 13);
    acc *= PRIME32_1;
#if defined(__GNUC__) && (defined(__SSE2__) || defined(__aarch64__) || defined(__wasm_simd128__))
    /* keeps the compiler from vectorizing the 4 accumulators, which is slower */
    __asm__ ("" : "+r" (acc));
#endif
    return acc;
}

/* acc : the 4 accumulators */
static void XXH32_initAcc(xxh_u32* acc, xxh_u32 seed)
{
    acc[0] = seed + PRIME32_1 + PRIME32_2;
    acc[1] = seed + PRIME32_2;
    acc[2] = seed;
    acc[3] = seed - PRIME32_1;
}

/* consumes one stripe of 16 bytes */
FORCE_INLINE void XXH32_stripe(xxh_u32* acc, const xxh_u8* p, int aligned)
{
    int i;
    for (i = 0; i < 4; i++) acc[i] = XXH32_round(acc[i], XXH_get32(p + 4*i, aligned));
}

static xxh_u32 XXH32_mergeAcc(const xxh_u32* acc)
{
    return XXH_rotl32(acc[0], 1) + XXH_rotl32(acc[1], 7) + XXH_rotl32(acc[2], 12) + XXH_rotl32(acc[3], 18);
}

/* h32 : accumulators merged, total length added. Consumes the last (len & 15) bytes at p. */
FORCE_INLINE xxh_u32 XXH32_finalize(xxh_u32 h32, const xxh_u8* p, size_t len, int aligned)
{
    for (len &= 15; len >= 4; len -= 4, p += 4) {
        h32 += XXH_get32(p, aligned) * PRIME32_3;
        h32  = XXH_rotl32(h32, 17) * PRIME32_4;
    }
    for ( ; len > 0; len--) {
        h32 += (*p++) * PRIME32_5;
        h32  = XXH_rotl32(h32, 11) * PRIME32_1;
    }
    h32 ^= h32 >> 15;
    h32 *= PRIME32_2;
    h32 ^= h32 >> 13;
    h32 *= PRIME32_3;
    h32 ^= h32 >> 16;
    return h32;
}

FORCE_INLINE xxh_u32 XXH32_oneShot(const xxh_u8* p, size_t len, xxh_u32 seed, int aligned)
{
    size_t remaining = len;
    xxh_u32 h32 = seed + PRIME32_5;
    if (len >= 16) {
        xxh_u32 acc[4];
        XXH32_initAcc(acc, seed);
        do {
            XXH32_stripe(acc, p, aligned);
            p += 16; remaining -= 16;
        } while (remaining >= 16);
        h32 = XXH32_mergeAcc(acc);
    }
    return XXH32_finalize(h32 + (xxh_u32)len, p, remaining, aligned);
}

XXH_PUBLIC_API unsigned int XXH32 (const void* input, size_t len, unsigned int seed)
{
    const xxh_u8* p = (const xxh_u8*)input;
#if defined(XXH_ACCEPT_NULL_INPUT_POINTER) && (XXH_ACCEPT_NULL_INPUT_POINTER>=1)
    if (p == NULL) return XXH32_oneShot((const xxh_u8*)&seed, 0, seed, 0);
#endif
    if (XXH_FORCE_ALIGN_CHECK && ((((size_t)input) & 3) == 0))
        return XXH32_oneShot(p, len, seed, 1);
    return XXH32_oneShot(p, len, seed, 0);
}

XXH_PUBLIC_API XXH32_state_t* XXH32_createState(void)
{
    return (XXH32_state_t*)malloc(sizeof(XXH32_state_t));
}

XXH_PUBLIC_API XXH_errorcode XXH32_freeState(XXH32_state_t* statePtr)
{
    free(statePtr);
    return XXH_OK;
}

XXH_PUBLIC_API void XXH32_copyState(XXH32_state_t* dstState, const XXH32_state_t* srcState)
{
    memcpy(dstState, srcState, sizeof(*dstState));
}

XXH_PUBLIC_API XXH_errorcode XXH32_reset(XXH32_state_t* statePtr, unsigned int seed)
{
    xxh_u32 acc[4];
    XXH32_initAcc(acc, seed);
    /* reserved is left untouched : it may not exist in the caller's version of the state */
    memset(statePtr, 0, sizeof(*statePtr) - sizeof(statePtr->reserved));
    statePtr->v1 = acc[0];
    statePtr->v2 = acc[1];
    statePtr->v3 = acc[2];
    statePtr->v4 = acc[3];
    return XXH_OK;
}

XXH_PUBLIC_API XXH_errorcode XXH32_update (XXH32_state_t* state, const void* input, size_t len)
{
    const xxh_u8* p = (const xxh_u8*)input;
    size_t remaining = len;
    xxh_u8* const mem = (xxh_u8*)state->mem32;

    if (input==NULL)
#if defined(XXH_ACCEPT_NULL_INPUT_POINTER) && (XXH_ACCEPT_NULL_INPUT_POINTER>=1)
        return XXH_OK;
#else
        return XXH_ERROR;
#endif

    state->total_len_32 += (xxh_u32)len;
    state->large_len |= (xxh_u32)((len>=16) | (state->total_len_32>=16));

    if (state->memsize + len < 16) {   /* not a full stripe yet */
        memcpy(mem + state->memsize, p, len);
        state->memsize += (xxh_u32)len;
        return XXH_OK;
    }

    {   xxh_u32 acc[4];
        acc[0] = state->v1; acc[1] = state->v2; acc[2] = state->v3; acc[3] = state->v4;
        if (state->memsize) {   /* complete the pending stripe */
            size_t const fill = 16 - state->memsize;
            memcpy(mem + state->memsize, p, fill);
            XXH32_stripe(acc, mem, 0);
            p += fill; remaining -= fill;
        }
        for ( ; remaining >= 16; p += 16, remaining -= 16) XXH32_stripe(acc, p, 0);
        state->v1 = acc[0]; state->v2 = acc[1]; state->v3 = acc[2]; state->v4 = acc[3];
    }

    memcpy(mem, p, remaining);
    state->memsize = (xxh_u32)remaining;
    return XXH_OK;
}

XXH_PUBLIC_API unsigned int XXH32_digest (const XXH32_state_t* state)
{
    xxh_u32 h32 = state->v3 /* == seed */ + PRIME32_5;
    if (state->large_len) {
        xxh_u32 acc[4];
        acc[0] = state->v1; acc[1] = state->v2; acc[2] = state->v3; acc[3] = state->v4;
        h32 = XXH32_mergeAcc(acc);
    }
    return XXH32_finalize(h32 + state->total_len_32, (const xxh_u8*)state->mem32, state->memsize, 0);
}

XXH_PUBLIC_API void XXH32_canonicalFromHash(XXH32_canonical_t* dst, XXH32_hash_t hash)
{
    XXH_STATIC_ASSERT(sizeof(XXH32_canonical_t) == sizeof(XXH32_hash_t));
    if (XXH_CPU_LITTLE_ENDIAN) hash = XXH_swap32(hash);
    memcpy(dst, &hash, sizeof(*dst));
}

XXH_PUBLIC_API XXH32_hash_t XXH32_hashFromCanonical(const XXH32_canonical_t* src)
{
    xxh_u32 const v = XXH_read32(src);
    return XXH_CPU_LITTLE_ENDIAN ? XXH_swap32(v) : v;
}


#ifndef XXH_NO_LONG_LONG

/* ===== XXH64 ===== */

#if (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS==2))
static xxh_u64 XXH_read64(const void* memPtr) { return *(const xxh_u64*) memPtr; }
#elif (defined(XXH_FORCE_MEMORY_ACCESS) && (XXH_FORCE_MEMORY_ACCESS==1))
typedef union { xxh_u32 u32; xxh_u64 u64; } __attribute__((packed)) xxh_unalign64;
static xxh_u64 XXH_read64(const void* ptr) { return ((const xxh_unalign64*)ptr)->u64; }
#else
static xxh_u64 XXH_read64(const void* memPtr)
{
    xxh_u64 val;
    memcpy(&val, memPtr, sizeof(val));
    return val;
}
#endif

/* aligned : ptr is known to be aligned on 8 bytes */
FORCE_INLINE xxh_u64 XXH_get64(const void* ptr, int aligned)
{
    xxh_u64 const v = aligned ? *(const xxh_u64*)ptr : XXH_read64(ptr);
    return XXH_NATIVE_INPUT ? v : XXH_swap64(v);
}

static const xxh_u64 PRIME64_1 = 11400714785074694791ULL;
static const xxh_u64 PRIME64_2 = 14029467366897019727ULL;
static const xxh_u64 PRIME64_3 =  1609587929392839161ULL;
static const xxh_u64 PRIME64_4 =  9650029242287828579ULL;
static const xxh_u64 PRIME64_5 =  2870177450012600261ULL;

static xxh_u64 XXH64_round(xxh_u64 acc, xxh_u64 input)
{
    acc += input * PRIME64_2;
    acc  = XXH_rotl64(acc, 31);
    return acc * PRIME64_1;
}

static void XXH64_initAcc(xxh_u64* acc, xxh_u64 seed)
{
    acc[0] = seed + PRIME64_1 + PRIME64_2;
    acc[1] = seed + PRIME64_2;
    acc[2] = seed;
    acc[3] = seed - PRIME64_1;
}

/* consumes one stripe of 32 bytes */
FORCE_INLINE void XXH64_stripe(xxh_u64* acc, const xxh_u8* p, int aligned)
{
    int i;
    for (i = 0; i < 4; i++) acc[i] = XXH64_round(acc[i], XXH_get64(p + 8*i, aligned));
}

static xxh_u64 XXH64_mergeAcc(const xxh_u64* acc)
{
    xxh_u64 h64 = XXH_rotl64(acc[0], 1) + XXH_rotl64(acc[1], 7) + XXH_rotl64(acc[2], 12) + XXH_rotl64(acc[3], 18);
    int i;
    for (i = 0; i < 4; i++) {
        h64 ^= XXH64_round(0, acc[i]);
        h64  = h64 * PRIME64_1 + PRIME64_4;
    }
    return h64;
}

/* h64 : accumulators merged, total length added. Consumes the last (len & 31) bytes at p. */
FORCE_INLINE xxh_u64 XXH64_finalize(xxh_u64 h64, const xxh_u8* p, size_t len, int aligned)
{
    for (len &= 31; len >= 8; len -= 8, p += 8) {
        h64 ^= XXH64_round(0, XXH_get64(p, aligned));
        h64  = XXH_rotl64(h64, 27) * PRIME64_1 + PRIME64_4;
    }
    if (len >= 4) {
        h64 ^= (xxh_u64)(XXH_get32(p, aligned)) * PRIME64_1;
        h64  = XXH_rotl64(h64, 23) * PRIME64_2 + PRIME64_3;
        p += 4; len -= 4;
    }
    for ( ; len > 0; len--) {
        h64 ^= (*p++) * PRIME64_5;
        h64  = XXH_rotl64(h64, 11) * PRIME64_1;
    }
    h64 ^= h64 >> 33;
    h64 *= PRIME64_2;
    h64 ^= h64 >> 29;
    h64 *= PRIME64_3;
    h64 ^= h64 >> 32;
    return h64;
}

FORCE_INLINE xxh_u64 XXH64_oneShot(const xxh_u8* p, size_t len, xxh_u64 seed, int aligned)
{
    size_t remaining = len;
    xxh_u64 h64 = seed + PRIME64_5;
    if (len >= 32) {
        xxh_u64 acc[4];
        XXH64_initAcc(acc, seed);
        do {
            XXH64_stripe(acc, p, aligned);
            p += 32; remaining -= 32;
        } while (remaining >= 32);
        h64 = XXH64_mergeAcc(acc);
    }
    return XXH64_finalize(h64 + (xxh_u64)len, p, remaining, aligned);
}

XXH_PUBLIC_API unsigned long long XXH64 (const void* input, size_t len, unsigned long long seed)
{
    const xxh_u8* p = (const xxh_u8*)input;
#if defined(XXH_ACCEPT_NULL_INPUT_POINTER) && (XXH_ACCEPT_NULL_INPUT_POINTER>=1)
    if (p == NULL) return XXH64_oneShot((const xxh_u8*)&seed, 0, seed, 0);
#endif
    if (XXH_FORCE_ALIGN_CHECK && ((((size_t)input) & 7) == 0))
        return XXH64_oneShot(p, len, seed, 1);
    return XXH64_oneShot(p, len, seed, 0);
}

XXH_PUBLIC_API XXH64_state_t* XXH64_createState(void)
{
    return (XXH64_state_t*)malloc(sizeof(XXH64_state_t));
}

XXH_PUBLIC_API XXH_errorcode XXH64_freeState(XXH64_state_t* statePtr)
{
    free(statePtr);
    return XXH_OK;
}

XXH_PUBLIC_API void XXH64_copyState(XXH64_state_t* dstState, const XXH64_state_t* srcState)
{
    memcpy(dstState, srcState, sizeof(*dstState));
}

XXH_PUBLIC_API XXH_errorcode XXH64_reset(XXH64_state_t* statePtr, unsigned long long seed)
{
    xxh_u64 acc[4];
    XXH64_initAcc(acc, seed);
    /* reserved is left untouched : it may not exist in the caller's version of the state */
    memset(statePtr, 0, sizeof(*statePtr) - sizeof(statePtr->reserved));
    statePtr->v1 = acc[0];
    statePtr->v2 = acc[1];
    statePtr->v3 = acc[2];
    statePtr->v4 = acc[3];
    return XXH_OK;
}

XXH_PUBLIC_API XXH_errorcode XXH64_update (XXH64_state_t* state, const void* input, size_t len)
{
    const xxh_u8* p = (const xxh_u8*)input;
    size_t remaining = len;
    xxh_u8* const mem = (xxh_u8*)state->mem64;

    if (input==NULL)
#if defined(XXH_ACCEPT_NULL_INPUT_POINTER) && (XXH_ACCEPT_NULL_INPUT_POINTER>=1)
        return XXH_OK;
#else
        return XXH_ERROR;
#endif

    state->total_len += len;

    if (state->memsize + len < 32) {   /* not a full stripe yet */
        memcpy(mem + state->memsize, p, len);
        state->memsize += (xxh_u32)len;
        return XXH_OK;
    }

    {   xxh_u64 acc[4];
        acc[0] = state->v1; acc[1] = state->v2; acc[2] = state->v3; acc[3] = state->v4;
        if (state->memsize) {   /* complete the pending stripe */
            size_t const fill = 32 - state->memsize;
            memcpy(mem + state->memsize, p, fill);
            XXH64_stripe(acc, mem, 0);
            p += fill; remaining -= fill;
        }
        for ( ; remaining >= 32; p += 32, remaining -= 32) XXH64_stripe(acc, p, 0);
        state->v1 = acc[0]; state->v2 = acc[1]; state->v3 = acc[2]; state->v4 = acc[3];
    }

    memcpy(mem, p, remaining);
    state->memsize = (xxh_u32)remaining;
    return XXH_OK;
}

XXH_PUBLIC_API unsigned long long XXH64_digest (const XXH64_state_t* state)
{
    xxh_u64 h64 = state->v3 /* == seed */ + PRIME64_5;
    if (state->total_len >= 32) {
        xxh_u64 acc[4];
        acc[0] = state->v1; acc[1] = state->v2; acc[2] = state->v3; acc[3] = state->v4;
        h64 = XXH64_mergeAcc(acc);
    }
    return XXH64_finalize(h64 + state->total_len, (const xxh_u8*)state->mem64, (size_t)state->total_len, 0);
}

XXH_PUBLIC_API void XXH64_canonicalFromHash(XXH64_canonical_t* dst, XXH64_hash_t hash)
{
    XXH_STATIC_ASSERT(sizeof(XXH64_canonical_t) == sizeof(XXH64_hash_t));
    if (XXH_CPU_LITTLE_ENDIAN) hash = XXH_swap64(hash);
    memcpy(dst, &hash, sizeof(*dst));
}

XXH_PUBLIC_API XXH64_hash_t XXH64_hashFromCanonical(const XXH64_canonical_t* src)
{
    xxh_u64 const v = XXH_read64(src);
    return XXH_CPU_LITTLE_ENDIAN ? XXH_swap64(v) : v;
}

#endif  /* XXH_NO_LONG_LONG */
