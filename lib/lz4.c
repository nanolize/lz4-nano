/*
   LZ4 - Fast LZ compression algorithm
   Copyright (c) Yann Collet. All rights reserved.

   BSD 2-Clause License (http://www.opensource.org/licenses/bsd-license.php)

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions are
   met:

       * Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
       * Redistributions in binary form must reproduce the above
   copyright notice, this list of conditions and the following disclaimer
   in the documentation and/or other materials provided with the
   distribution.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
   "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
   A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
   OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
   SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
   LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
   DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
   THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
   (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
   OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   You can contact the author at :
    - LZ4 homepage : http://www.lz4.org
    - LZ4 source repository : https://github.com/lz4/lz4
*/

/* This file is also included as text by lz4hc.c and lz4frame.c, with LZ4_COMMONDEFS_ONLY set,
 * for the definitions of its first part. LZ4_SRC_INCLUDED tells them it is already there (amalgamation). */
#ifndef LZ4_SRC_INCLUDED
#  define LZ4_SRC_INCLUDED 1
#endif

#ifndef LZ4_COMMONDEFS_DONE   /* a second inclusion defines nothing twice */
#define LZ4_COMMONDEFS_DONE

#if defined(LZ4_COMMONDEFS_ONLY) && defined(__GNUC__)
#  pragma GCC diagnostic ignored "-Wunused-function"   /* the including file doesn't use all of these definitions */
#endif

/* LZ4_HEAPMODE : state of stateless compression functions on stack (0, default) or on heap (1) */
#ifndef LZ4_HEAPMODE
#  define LZ4_HEAPMODE 0
#endif

/* LZ4_FORCE_MEMORY_ACCESS : how unaligned memory is accessed.
 * 0 (default) : memcpy(). 1 : packed type (compiler extension). 2 : direct access (violates the C standard). */
#ifndef LZ4_FORCE_MEMORY_ACCESS
#  if defined(__GNUC__) && \
  ( defined(__ARM_ARCH_6__) || defined(__ARM_ARCH_6J__) || defined(__ARM_ARCH_6K__) \
  || defined(__ARM_ARCH_6Z__) || defined(__ARM_ARCH_6ZK__) || defined(__ARM_ARCH_6T2__) \
  || (defined(__riscv) && defined(__riscv_zicclsm)) )
#    define LZ4_FORCE_MEMORY_ACCESS 2
#  elif (defined(__INTEL_COMPILER) && !defined(_WIN32)) || defined(__GNUC__) || defined(_MSC_VER)
#    define LZ4_FORCE_MEMORY_ACCESS 1
#  endif
#endif

/* LZ4_FORCE_SW_BITCOUNT : for targets without hardware bit count */
#if defined(_MSC_VER) && defined(_WIN32_WCE)
#  undef  LZ4_FORCE_SW_BITCOUNT
#  define LZ4_FORCE_SW_BITCOUNT
#endif

#ifndef LZ4_DISABLE_DEPRECATE_WARNINGS
#  define LZ4_DISABLE_DEPRECATE_WARNINGS   /* deprecated functions are defined and used here */
#endif

#ifndef LZ4_STATIC_LINKING_ONLY
#  define LZ4_STATIC_LINKING_ONLY
#endif
#include "lz4.h"


#if defined(_MSC_VER) && (_MSC_VER >= 1400)
#  include <intrin.h>
#  pragma warning(disable : 4127)   /* conditional expression is constant */
#  pragma warning(disable : 6237)   /* conditional expression is always 0 */
#  pragma warning(disable : 6239)   /* (<non-zero constant> && <expression>) always evaluates to the result of <expression> */
#  pragma warning(disable : 6240)   /* (<expression> && <non-zero constant>) always evaluates to the result of <expression> */
#  pragma warning(disable : 6326)   /* potential comparison of a constant with another constant */
#endif

#ifndef LZ4_FORCE_INLINE
#  if defined (_MSC_VER) && !defined (__clang__)
#    define LZ4_FORCE_INLINE static __forceinline
#  else
#    if defined (__cplusplus) || defined (__STDC_VERSION__) && __STDC_VERSION__ >= 199901L
#      if defined (__GNUC__) || defined (__clang__)
#        define LZ4_FORCE_INLINE static inline __attribute__((always_inline))
#      else
#        define LZ4_FORCE_INLINE static inline
#      endif
#    else
#      define LZ4_FORCE_INLINE static
#    endif
#  endif
#endif

#ifndef LZ4_FORCE_NOINLINE
#  if defined(_MSC_VER)
#    define LZ4_FORCE_NOINLINE static __declspec(noinline)
#  elif defined(__GNUC__) || defined(__clang__)
#    define LZ4_FORCE_NOINLINE static __attribute__((noinline))
#  else
#    define LZ4_FORCE_NOINLINE static
#  endif
#endif

/* gcc -O3 on ppc64le vectorizes LZ4_wildCopy8 in a way which slows decompression down by 30% :
 * decoding functions and LZ4_wildCopy8 are compiled with -O2 there */
#if defined(__PPC64__) && defined(__LITTLE_ENDIAN__) && defined(__GNUC__) && !defined(__clang__)
#  define LZ4_FORCE_O2  __attribute__((optimize("O2")))
#  undef LZ4_FORCE_INLINE
#  define LZ4_FORCE_INLINE  static __inline __attribute__((optimize("O2"),always_inline))
#else
#  define LZ4_FORCE_O2
#endif

#if (defined(__GNUC__) && (__GNUC__ >= 3)) || (defined(__INTEL_COMPILER) && (__INTEL_COMPILER >= 800)) || defined(__clang__)
#  define expect(expr,value)    (__builtin_expect ((expr),(value)) )
#else
#  define expect(expr,value)    (expr)
#endif

#ifndef likely
#define likely(expr)     expect((expr) != 0, 1)
#endif
#ifndef unlikely
#define unlikely(expr)   expect((expr) != 0, 0)
#endif

/* set to 0 to disable the alignment test of state buffers */
#ifndef LZ4_ALIGN_TEST
# define LZ4_ALIGN_TEST 1
#endif


/* Memory routines.
 * LZ4_USER_MEMORY_FUNCTIONS : the project provides LZ4_malloc(), LZ4_calloc() and LZ4_free() at link time.
 * LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION : no default allocator, functions which allocate fail. */
#if defined(LZ4_USER_MEMORY_FUNCTIONS)
void* LZ4_malloc(size_t s);
void* LZ4_calloc(size_t n, size_t s);
void  LZ4_free(void* p);
# define ALLOC(s)          LZ4_malloc(s)
# define ALLOC_AND_ZERO(s) LZ4_calloc(1,s)
# define FREEMEM(p)        LZ4_free(p)
#elif defined(LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION)
# define ALLOC(s)          NULL
# define ALLOC_AND_ZERO(s) NULL
# define FREEMEM(p)        ((void)(p))
#else
# include <stdlib.h>
# define ALLOC(s)          malloc(s)
# define ALLOC_AND_ZERO(s) calloc(1,s)
# define FREEMEM(p)        free(p)
#endif

#if ! LZ4_FREESTANDING
#  include <string.h>
#endif
#if !defined(LZ4_memset)
#  define LZ4_memset(p,v,s) memset((p),(v),(s))
#endif
#define MEM_INIT(p,v,s)   LZ4_memset((p),(v),(s))


#define MINMATCH 4

#define WILDCOPYLENGTH 8
#define LASTLITERALS   5   /* the last 5 bytes of a block are literals */
#define MFLIMIT       12   /* the last match starts at least 12 bytes before the end of a block */
#define MATCH_SAFEGUARD_DISTANCE  ((2*WILDCOPYLENGTH) - MINMATCH)   /* room for 2 wild copies of a match */
#define FASTLOOP_SAFE_DISTANCE 64
static const int LZ4_minLength = (MFLIMIT+1);

#define KB *(1 <<10)
#define MB *(1 <<20)
#define GB *(1U<<30)

#define LZ4_DISTANCE_ABSOLUTE_MAX 65535
#if (LZ4_DISTANCE_MAX > LZ4_DISTANCE_ABSOLUTE_MAX)
#  error "LZ4_DISTANCE_MAX is too big : must be <= 65535"
#endif

#define ML_BITS  4
#define ML_MASK  ((1U<<ML_BITS)-1)
#define RUN_BITS (8-ML_BITS)
#define RUN_MASK ((1U<<RUN_BITS)-1)


#if defined(LZ4_DEBUG) && (LZ4_DEBUG>=1)
#  include <assert.h>
#else
#  ifndef assert
#    define assert(condition) ((void)0)
#  endif
#endif

#define LZ4_STATIC_ASSERT(c)   { enum { LZ4_static_assert = 1/(int)(!!(c)) }; }   /* use after variable declarations */

#if defined(LZ4_DEBUG) && (LZ4_DEBUG>=2)
#  include <stdio.h>
   static int g_debuglog_enable = 1;
#  define DEBUGLOG(l, ...) {                          \
        if ((g_debuglog_enable) && (l<=LZ4_DEBUG)) {  \
            fprintf(stderr, __FILE__  " %i: ", __LINE__); \
            fprintf(stderr, __VA_ARGS__);             \
            fprintf(stderr, " \n");                   \
    }   }
#else
#  define DEBUGLOG(l, ...) {}
#endif

/* alignment : a power of 2 */
static int LZ4_isAligned(const void* ptr, size_t alignment)
{
    return ((size_t)ptr & (alignment -1)) == 0;
}


#include <limits.h>
#if defined(__cplusplus) || (defined (__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L))
# include <stdint.h>
  typedef unsigned char BYTE;
  typedef uint16_t      U16;
  typedef uint32_t      U32;
  typedef  int32_t      S32;
  typedef uint64_t      U64;
  typedef uintptr_t     uptrval;
#else
# if UINT_MAX != 4294967295UL
#   error "LZ4 code (when not C++ or C99) assumes that sizeof(int) == 4"
# endif
  typedef unsigned char       BYTE;
  typedef unsigned short      U16;
  typedef unsigned int        U32;
  typedef   signed int        S32;
  typedef unsigned long long  U64;
  typedef size_t              uptrval;
#endif

#if defined(__x86_64__)
  typedef U64    reg_t;   /* 64-bits in x32 mode */
#else
  typedef size_t reg_t;
#endif

typedef enum {
    notLimited = 0,
    limitedOutput = 1,
    fillOutput = 2
} limitedOutput_directive;


/* __builtin_memcpy() lets the compiler inline copies of constant size, also in freestanding environments */
#if !defined(LZ4_memcpy)
#  if defined(__GNUC__) && (__GNUC__ >= 4)
#    define LZ4_memcpy(dst, src, size) __builtin_memcpy(dst, src, size)
#  else
#    define LZ4_memcpy(dst, src, size) memcpy(dst, src, size)
#  endif
#endif

#if !defined(LZ4_memmove)
#  if defined(__GNUC__) && (__GNUC__ >= 4)
#    define LZ4_memmove __builtin_memmove
#  else
#    define LZ4_memmove memmove
#  endif
#endif

static unsigned LZ4_isLittleEndian(void)
{
    const union { U32 u; BYTE c[4]; } one = { 1 };
    return one.c[0];
}

#if defined(__GNUC__) || defined(__INTEL_COMPILER)
#define LZ4_PACK( __Declaration__ ) __Declaration__ __attribute__((__packed__))
#elif defined(_MSC_VER)
#define LZ4_PACK( __Declaration__ ) __pragma( pack(push, 1) ) __Declaration__ __pragma( pack(pop))
#endif

#if defined(LZ4_FORCE_MEMORY_ACCESS) && (LZ4_FORCE_MEMORY_ACCESS==2)

static U16 LZ4_read16(const void* memPtr) { return *(const U16*) memPtr; }
static U32 LZ4_read32(const void* memPtr) { return *(const U32*) memPtr; }
static reg_t LZ4_read_ARCH(const void* memPtr) { return *(const reg_t*) memPtr; }

static void LZ4_write16(void* memPtr, U16 value) { *(U16*)memPtr = value; }
static void LZ4_write32(void* memPtr, U32 value) { *(U32*)memPtr = value; }

#elif defined(LZ4_FORCE_MEMORY_ACCESS) && (LZ4_FORCE_MEMORY_ACCESS==1)

LZ4_PACK(typedef struct { U16 u16; }) LZ4_unalign16;
LZ4_PACK(typedef struct { U32 u32; }) LZ4_unalign32;
LZ4_PACK(typedef struct { reg_t uArch; }) LZ4_unalignST;

static U16 LZ4_read16(const void* ptr) { return ((const LZ4_unalign16*)ptr)->u16; }
static U32 LZ4_read32(const void* ptr) { return ((const LZ4_unalign32*)ptr)->u32; }
static reg_t LZ4_read_ARCH(const void* ptr) { return ((const LZ4_unalignST*)ptr)->uArch; }

static void LZ4_write16(void* memPtr, U16 value) { ((LZ4_unalign16*)memPtr)->u16 = value; }
static void LZ4_write32(void* memPtr, U32 value) { ((LZ4_unalign32*)memPtr)->u32 = value; }

#else

static U16 LZ4_read16(const void* memPtr)
{
    U16 val; LZ4_memcpy(&val, memPtr, sizeof(val)); return val;
}

static U32 LZ4_read32(const void* memPtr)
{
    U32 val; LZ4_memcpy(&val, memPtr, sizeof(val)); return val;
}

static reg_t LZ4_read_ARCH(const void* memPtr)
{
    reg_t val; LZ4_memcpy(&val, memPtr, sizeof(val)); return val;
}

static void LZ4_write16(void* memPtr, U16 value)
{
    LZ4_memcpy(memPtr, &value, sizeof(value));
}

static void LZ4_write32(void* memPtr, U32 value)
{
    LZ4_memcpy(memPtr, &value, sizeof(value));
}

#endif /* LZ4_FORCE_MEMORY_ACCESS */


static U16 LZ4_readLE16(const void* memPtr)
{
    const BYTE* const p = (const BYTE*)memPtr;
    if (LZ4_isLittleEndian()) return LZ4_read16(memPtr);
    return (U16)((U16)p[0] | (p[1]<<8));
}

#ifdef LZ4_STATIC_LINKING_ONLY_ENDIANNESS_INDEPENDENT_OUTPUT
static U32 LZ4_readLE32(const void* memPtr)
{
    const BYTE* const p = (const BYTE*)memPtr;
    if (LZ4_isLittleEndian()) return LZ4_read32(memPtr);
    return (U32)p[0] | (p[1]<<8) | (p[2]<<16) | ((U32)p[3]<<24);
}
#endif

static void LZ4_writeLE16(void* memPtr, U16 value)
{
    if (LZ4_isLittleEndian()) {
        LZ4_write16(memPtr, value);
    } else {
        BYTE* const p = (BYTE*)memPtr;
        p[0] = (BYTE) value;
        p[1] = (BYTE)(value>>8);
    }
}

/* Wild copies : copy whole stripes, so they can write up to (stripe size - 1) bytes beyond dstEnd,
 * and always copy at least one stripe. */
LZ4_FORCE_INLINE
void LZ4_wildCopy8(void* dstPtr, const void* srcPtr, void* dstEnd)
{
    BYTE* d = (BYTE*)dstPtr;
    const BYTE* s = (const BYTE*)srcPtr;
    do { LZ4_memcpy(d,s,8); d+=8; s+=8; } while (d < (BYTE*)dstEnd);
}

/* an overlapping pattern of period `offset` < 8 goes on at these distances, which are multiples of the offset.
 * Offset 0 is invalid : it gets zeroes. */
static const BYTE LZ4_patternStep4[8] = { 4, 4, 4, 6, 4, 5, 6, 7 };       /* >= 4 */
static const BYTE LZ4_patternStep8[8] = { 8, 8, 8, 9, 8, 10, 12, 14 };    /* >= 8 */


#ifndef LZ4_FAST_DEC_LOOP
#  if defined __i386__ || defined _M_IX86 || defined __x86_64__ || defined _M_X64
#    define LZ4_FAST_DEC_LOOP 1
#  elif defined(__aarch64__)
#    define LZ4_FAST_DEC_LOOP 1
#  elif defined(__PPC64__)
#    define LZ4_FAST_DEC_LOOP 1
#  elif defined(__riscv) && (__riscv_xlen == 64) && defined(__riscv_misaligned_fast)
#    define LZ4_FAST_DEC_LOOP 1   /* without fast unaligned access, the fast loop is not faster */
#  else
#    define LZ4_FAST_DEC_LOOP 0
#  endif
#endif

/* Copies a match of length >= MINMATCH (srcPtr + offset == dstPtr, overlap allowed).
 * Can write up to 12 bytes beyond dstEnd. */
LZ4_FORCE_INLINE void
LZ4_memcpy_using_offset_base(BYTE* dstPtr, const BYTE* srcPtr, BYTE* dstEnd, const size_t offset)
{
    assert(srcPtr + offset == dstPtr);
    if (unlikely(offset < 8)) {
        LZ4_write32(dstPtr, 0);   /* offset 0 : zeroes, and no read of uninitialized memory */
        dstPtr[0] = srcPtr[0];
        dstPtr[1] = srcPtr[1];
        dstPtr[2] = srcPtr[2];
        dstPtr[3] = srcPtr[3];
        LZ4_memcpy(dstPtr+4, dstPtr+4 - LZ4_patternStep4[offset], 4);
        srcPtr = dstPtr+8 - LZ4_patternStep8[offset];
    } else {
        LZ4_memcpy(dstPtr, srcPtr, 8);
        srcPtr += 8;
    }
    dstPtr += 8;

    /* from here, the source is at least 8 bytes behind */
    LZ4_memcpy(dstPtr, srcPtr, 8);
    if (dstEnd > dstPtr + 8) { LZ4_wildCopy8(dstPtr + 8, srcPtr + 8, dstEnd); }
}


#if LZ4_FAST_DEC_LOOP

/* 64-byte stripes are faster on aarch64, x86-64 and ppc64, not on 32-bit x86 ; on wasm, it depends on the host */
#ifndef LZ4_WILDCOPY64
#  if defined(__aarch64__) || defined(__x86_64__) || defined(_M_X64) || defined(__PPC64__)
#    define LZ4_WILDCOPY64 1
#  else
#    define LZ4_WILDCOPY64 0
#  endif
#endif

#if LZ4_WILDCOPY64
LZ4_FORCE_INLINE void
LZ4_wildCopy64(void* dstPtr, const void* srcPtr, void* dstEnd)
{
    BYTE* d = (BYTE*)dstPtr;
    const BYTE* s = (const BYTE*)srcPtr;
    do { LZ4_memcpy(d,s,64); d+=64; s+=64; } while (d < (BYTE*)dstEnd);
}
#endif

/* two copies of 16 bytes per stripe : valid for overlapping matches of offset >= 16 */
LZ4_FORCE_INLINE void
LZ4_wildCopy32(void* dstPtr, const void* srcPtr, void* dstEnd)
{
    BYTE* d = (BYTE*)dstPtr;
    const BYTE* s = (const BYTE*)srcPtr;
    do { LZ4_memcpy(d,s,16); LZ4_memcpy(d+16,s+16,16); d+=32; s+=32; } while (d < (BYTE*)dstEnd);
}

LZ4_FORCE_INLINE void
LZ4_wildCopy16(void* dstPtr, const void* srcPtr, void* dstEnd)
{
    BYTE* d = (BYTE*)dstPtr;
    const BYTE* s = (const BYTE*)srcPtr;
    do { LZ4_memcpy(d,s,16); d+=16; s+=16; } while (d < (BYTE*)dstEnd);
}

/* Same as LZ4_memcpy_using_offset_base(), faster for offsets 1, 2 and 4.
 * Requires dstEnd >= dstPtr + MINMATCH, and 12 writable bytes beyond dstEnd. */
LZ4_FORCE_INLINE void
LZ4_memcpy_using_offset(BYTE* dstPtr, const BYTE* srcPtr, BYTE* dstEnd, const size_t offset)
{
    BYTE v[8];   /* 8 bytes of the pattern */

    assert(dstEnd >= dstPtr + MINMATCH);

    switch(offset) {
    case 1:
        MEM_INIT(v, *srcPtr, 8);
        break;
    case 2:
        LZ4_memcpy(v, srcPtr, 2);
        LZ4_memcpy(&v[2], srcPtr, 2);
#if defined(_MSC_VER) && (_MSC_VER <= 1937) /* MSVC 2022 ver 17.7 or earlier */
#  pragma warning(push)
#  pragma warning(disable : 6385) /* warning C6385: Reading invalid data from 'v'. */
#endif
        LZ4_memcpy(&v[4], v, 4);
#if defined(_MSC_VER) && (_MSC_VER <= 1937)
#  pragma warning(pop)
#endif
        break;
    case 4:
        LZ4_memcpy(v, srcPtr, 4);
        LZ4_memcpy(&v[4], srcPtr, 4);
        break;
    default:
        LZ4_memcpy_using_offset_base(dstPtr, srcPtr, dstEnd, offset);
        return;
    }

    do { LZ4_memcpy(dstPtr, v, 8); dstPtr += 8; } while (dstPtr < dstEnd);
}
#endif


#if (defined(__clang__) || (defined(__GNUC__) && ((__GNUC__ > 3) || \
        ((__GNUC__ == 3) && (__GNUC_MINOR__ >= 4))))) && !defined(LZ4_FORCE_SW_BITCOUNT)
#  define LZ4_BUILTIN_BITCOUNT 1
#else
#  define LZ4_BUILTIN_BITCOUNT 0
#endif

/* val : xor of 2 words read from memory, != 0. @return : number of bytes equal before the first difference */
static unsigned LZ4_NbCommonBytes (reg_t val)
{
    assert(val != 0);
    if (LZ4_isLittleEndian()) {
        if (sizeof(val) == 8) {
#       if defined(_MSC_VER) && (_MSC_VER >= 1800) && (defined(_M_AMD64) && !defined(_M_ARM64EC)) && !defined(LZ4_FORCE_SW_BITCOUNT)
            /* ARM64EC has no _tzcnt_u64 */
#         if defined(__clang__) && (__clang_major__ < 10)
            /* clang-cl lacks the intrinsic, see https://github.com/lz4/lz4/pull/1017 */
            return (unsigned)__builtin_ia32_tzcnt_u64(val) >> 3;
#         else
            /* without BMI, TZCNT is read as REP BSF */
            return (unsigned)_tzcnt_u64(val) >> 3;
#         endif
#       elif defined(_MSC_VER) && defined(_WIN64) && !defined(LZ4_FORCE_SW_BITCOUNT)
            unsigned long r = 0;
            _BitScanForward64(&r, (U64)val);
            return (unsigned)r >> 3;
#       elif LZ4_BUILTIN_BITCOUNT
            return (unsigned)__builtin_ctzll((U64)val) >> 3;
#       else
            const U64 m = 0x0101010101010101ULL;
            val ^= val - 1;
            return (unsigned)(((U64)((val & (m - 1)) * m)) >> 56);
#       endif
        } else {
#       if defined(_MSC_VER) && (_MSC_VER >= 1400) && !defined(LZ4_FORCE_SW_BITCOUNT)
            unsigned long r;
            _BitScanForward(&r, (U32)val);
            return (unsigned)r >> 3;
#       elif LZ4_BUILTIN_BITCOUNT && !defined(__TINYC__)
            return (unsigned)__builtin_ctz((U32)val) >> 3;
#       else
            const U32 m = 0x01010101;
            return (unsigned)((((val - 1) ^ val) & (m - 1)) * m) >> 24;
#       endif
        }
    } else {
        if (sizeof(val)==8) {
#       if LZ4_BUILTIN_BITCOUNT && !defined(__TINYC__)
            return (unsigned)__builtin_clzll((U64)val) >> 3;
#       else
            static const unsigned char ctz7_tab[128] = {
                7, 0, 1, 0, 2, 0, 1, 0, 3, 0, 1, 0, 2, 0, 1, 0,
                4, 0, 1, 0, 2, 0, 1, 0, 3, 0, 1, 0, 2, 0, 1, 0,
                5, 0, 1, 0, 2, 0, 1, 0, 3, 0, 1, 0, 2, 0, 1, 0,
                4, 0, 1, 0, 2, 0, 1, 0, 3, 0, 1, 0, 2, 0, 1, 0,
                6, 0, 1, 0, 2, 0, 1, 0, 3, 0, 1, 0, 2, 0, 1, 0,
                4, 0, 1, 0, 2, 0, 1, 0, 3, 0, 1, 0, 2, 0, 1, 0,
                5, 0, 1, 0, 2, 0, 1, 0, 3, 0, 1, 0, 2, 0, 1, 0,
                4, 0, 1, 0, 2, 0, 1, 0, 3, 0, 1, 0, 2, 0, 1, 0,
            };
            U64 const mask = 0x0101010101010101ULL;
            U64 const t = (((val >> 8) - mask) | val) & mask;
            return ctz7_tab[(t * 0x0080402010080402ULL) >> 57];
#       endif
        } else {
#       if LZ4_BUILTIN_BITCOUNT
            return (unsigned)__builtin_clz((U32)val) >> 3;
#       else
            val >>= 8;
            val = ((((val + 0x00FFFF00) | 0x00FFFFFF) + val) |
              (val + 0x00FF0000)) >> 24;
            return (unsigned)val ^ 3;
#       endif
        }
    }
}


#define STEPSIZE sizeof(reg_t)
/* @return : number of bytes equal at pIn and pMatch, pIn not going beyond pInLimit */
LZ4_FORCE_INLINE
unsigned LZ4_count(const BYTE* pIn, const BYTE* pMatch, const BYTE* pInLimit)
{
    const BYTE* const pStart = pIn;
    const BYTE* const wordLimit = pInLimit - (STEPSIZE-1);

    /* first word apart : most matches end there, and the loop stays compact */
    if (likely(pIn < wordLimit)) {
        reg_t const diff = LZ4_read_ARCH(pMatch) ^ LZ4_read_ARCH(pIn);
        if (diff) return LZ4_NbCommonBytes(diff);
        pIn += STEPSIZE; pMatch += STEPSIZE;
    }
    while (likely(pIn < wordLimit)) {
        reg_t const diff = LZ4_read_ARCH(pMatch) ^ LZ4_read_ARCH(pIn);
        if (diff) return (unsigned)(pIn - pStart) + LZ4_NbCommonBytes(diff);
        pIn += STEPSIZE; pMatch += STEPSIZE;
    }

    if ((STEPSIZE==8) && (pIn<(pInLimit-3)) && (LZ4_read32(pMatch) == LZ4_read32(pIn))) { pIn+=4; pMatch+=4; }
    if ((pIn<(pInLimit-1)) && (LZ4_read16(pMatch) == LZ4_read16(pIn))) { pIn+=2; pMatch+=2; }
    if ((pIn<pInLimit) && (*pMatch == *pIn)) pIn++;
    return (unsigned)(pIn - pStart);
}

#endif   /* LZ4_COMMONDEFS_DONE */


#ifndef LZ4_COMMONDEFS_ONLY

static const int LZ4_64Klimit = ((64 KB) + (MFLIMIT-1));
static const U32 LZ4_skipTrigger = 6;  /* higher : compression of incompressible data is slower */

/* content of the hash table : nothing (all zeroes), positions, or indexes on 32 or 16 bits */
typedef enum { clearedTable = 0, byPtr, byU32, byU16 } tableType_t;

/* Where the history of the stream is :
 * - noDict        : nowhere
 * - withPrefix64k : just before the input (ctx->dictSize bytes)
 * - usingExtDict  : elsewhere, at ctx->dictionary (ctx->dictSize bytes)
 * - usingDictCtx  : in another context, ctx->dictCtx, with its own table ; its dictionary and dictSize
 *                   describe the history, and entries of the current table from before the input are ignored */
typedef enum { noDict = 0, withPrefix64k, usingExtDict, usingDictCtx } dict_directive;
/* dictSmall : the table can hold entries from before the history, which are rejected first.
 * clampedTable (withPrefix64k) : LZ4_clampTable() brought all entries within the history, so every candidate is readable. */
typedef enum { noDictIssue = 0, dictSmall, clampedTable } dictIssue_directive;


int LZ4_versionNumber (void) { return LZ4_VERSION_NUMBER; }
const char* LZ4_versionString(void) { return LZ4_VERSION_STRING; }
int LZ4_compressBound(int isize)  { return LZ4_COMPRESSBOUND(isize); }
int LZ4_sizeofState(void) { return (int)sizeof(LZ4_stream_t); }


#if defined (__cplusplus)
extern "C" {
#endif

/* not in lz4.h : used by the tests */
LZ4LIB_STATIC_API int LZ4_compress_forceExtDict (LZ4_stream_t* LZ4_dict, const char* source, char* dest, int srcSize);
LZ4LIB_STATIC_API int LZ4_decompress_safe_forceExtDict(const char* source, char* dest,
                                                       int compressedSize, int maxOutputSize,
                                                       const void* dictStart, size_t dictSize);
LZ4LIB_STATIC_API int LZ4_decompress_safe_partial_forceExtDict(const char* source, char* dest,
                                                       int compressedSize, int targetOutputSize, int dstCapacity,
                                                       const void* dictStart, size_t dictSize);

/* obsolete, removed from lz4.h (v1.11.0) : still exported, for programs linked to previous versions */
LZ4LIB_API int LZ4_compress (const char* src, char* dest, int srcSize);
LZ4LIB_API int LZ4_compress_limitedOutput (const char* src, char* dest, int srcSize, int maxOutputSize);
LZ4LIB_API int LZ4_compress_withState (void* state, const char* source, char* dest, int inputSize);
LZ4LIB_API int LZ4_compress_limitedOutput_withState (void* state, const char* source, char* dest, int inputSize, int maxOutputSize);
LZ4LIB_API int LZ4_compress_continue (LZ4_stream_t* LZ4_streamPtr, const char* source, char* dest, int inputSize);
LZ4LIB_API int LZ4_compress_limitedOutput_continue (LZ4_stream_t* LZ4_streamPtr, const char* source, char* dest, int inputSize, int maxOutputSize);
LZ4LIB_API int LZ4_uncompress (const char* source, char* dest, int outputSize);
LZ4LIB_API int LZ4_uncompress_unknownOutputSize (const char* source, char* dest, int isize, int maxOutputSize);
LZ4LIB_API void* LZ4_create (char* inputBuffer);
LZ4LIB_API int   LZ4_sizeofStreamState(void);
LZ4LIB_API int   LZ4_resetStreamState(void* state, char* inputBuffer);
LZ4LIB_API char* LZ4_slideInputBuffer (void* state);
LZ4LIB_API int LZ4_decompress_safe_withPrefix64k (const char* src, char* dst, int compressedSize, int maxDstSize);
LZ4LIB_API int LZ4_decompress_fast_withPrefix64k (const char* src, char* dst, int originalSize);

#if defined (__cplusplus)
}
#endif


/*-******************************
*  Compression
********************************/

/* hashes 5 bytes on 64-bit systems (4 for a byU16 table, which has twice as many entries), 4 bytes otherwise */
LZ4_FORCE_INLINE U32 LZ4_hashPosition(const void* const p, tableType_t const tableType)
{
    const U32 hashLog = (tableType == byU16) ? LZ4_HASHLOG+1 : LZ4_HASHLOG;
    if ((sizeof(reg_t)==8) && (tableType != byU16)) {
        U64 const sequence = LZ4_read_ARCH(p);
        if (LZ4_isLittleEndian())
            return (U32)(((sequence << 24) * 889523592379ULL) >> (64 - hashLog));
        return (U32)(((sequence >> 24) * 11400714785074694791ULL) >> (64 - hashLog));
    }
#ifdef LZ4_STATIC_LINKING_ONLY_ENDIANNESS_INDEPENDENT_OUTPUT
    return (LZ4_readLE32(p) * 2654435761U) >> ((MINMATCH*8)-hashLog);
#else
    return (LZ4_read32(p) * 2654435761U) >> ((MINMATCH*8)-hashLog);
#endif
}

/* byU32 and byU16 only */
LZ4_FORCE_INLINE U32 LZ4_getIndexOnHash(U32 h, const void* tableBase, tableType_t tableType)
{
    LZ4_STATIC_ASSERT(LZ4_MEMORY_USAGE > 2);
    if (tableType == byU16) {
        assert(h < (1U << (LZ4_MEMORY_USAGE-1)));
        return ((const U16*)tableBase)[h];
    }
    assert(tableType == byU32);
    assert(h < (1U << (LZ4_MEMORY_USAGE-2)));
    return ((const U32*)tableBase)[h];
}

LZ4_FORCE_INLINE void LZ4_putIndexOnHash(U32 idx, U32 h, void* tableBase, tableType_t const tableType)
{
    if (tableType == byU16) {
        assert(idx < 65536);
        ((U16*)tableBase)[h] = (U16)idx;
    } else {
        assert(tableType == byU32);
        ((U32*)tableBase)[h] = idx;
    }
}

/* from this input size (1 KB by default), clearing the table is faster than rejecting its stale entries */
#define LZ4_CLEAR_TABLE_THRESHOLD (LZ4_HASHTABLESIZE / 16)

/* Makes the table of an initialized context usable for a new input without history,
 * clearing it only when its entries could be mistaken for positions of the new input. */
LZ4_FORCE_INLINE void
LZ4_prepareTable(LZ4_stream_t_internal* const cctx,
           const int inputSize,
           const tableType_t tableType) {
    if ((tableType_t)cctx->tableType != clearedTable) {
        assert(inputSize >= 0);
        if ((tableType_t)cctx->tableType != tableType
          || ((tableType == byU16) && cctx->currentOffset + (unsigned)inputSize >= 0xFFFFU)
          || ((tableType == byU32) && cctx->currentOffset > 1 GB)
          || tableType == byPtr
          || inputSize >= LZ4_CLEAR_TABLE_THRESHOLD)
        {
            DEBUGLOG(4, "LZ4_prepareTable: Resetting table in %p", (void*)cctx);
            MEM_INIT(cctx->hashTable, 0, LZ4_HASHTABLESIZE);
            cctx->currentOffset = 0;
            cctx->tableType = (U32)clearedTable;
        }
    }

    /* a gap puts all previous entries beyond LZ4_DISTANCE_MAX.
     * currentOffset == 0 is kept : compressing from there is faster still. */
    if (cctx->currentOffset != 0 && tableType == byU32) {
        cctx->currentOffset += 64 KB;
    }

    cctx->dictCtx = NULL;
    cctx->dictionary = NULL;
    cctx->dictSize = 0;
}

LZ4_FORCE_INLINE int LZ4_match8(const void* p, const void* q)
{
    if (sizeof(reg_t) == 8) return LZ4_read_ARCH(p) == LZ4_read_ARCH(q);
    return (LZ4_read32(p) == LZ4_read32(q))
        && (LZ4_read32((const BYTE*)p + 4) == LZ4_read32((const BYTE*)q + 4));
}

/* writes the bytes which extend a length field of 15 : len is the length beyond 15 */
LZ4_FORCE_INLINE BYTE* LZ4_writeLengthBytes(BYTE* op, size_t len)
{
    for ( ; len >= 255; len -= 255) *op++ = 255;
    *op++ = (BYTE)len;
    return op;
}

/* Position of index idx : base + idx within the input. With usingExtDict and usingDictCtx, indexes below startIndex are within the dictionary :
 * dictBase is the position of its index 0 (dictCtx : in the indexes of that context, shifted by dictDelta). */
LZ4_FORCE_INLINE const BYTE*
LZ4_indexPosition(U32 idx, U32 startIndex, const BYTE* base, const BYTE* src, const BYTE* dictEnd, const BYTE* dictBase, U32 dictDelta,
                  const dict_directive dictDirective)
{
    if (dictDirective == usingExtDict) {
        /* no branch : dictionary and input candidates alternate unpredictably */
        ptrdiff_t const relIdx = (ptrdiff_t)idx - (ptrdiff_t)startIndex;
        return ((relIdx < 0) ? dictEnd : src) + relIdx;
    }
    if ((dictDirective == usingDictCtx) && (idx < startIndex)) return dictBase + (idx - dictDelta);
    return base + idx;
}

/* where a compression with usingExtDict stopped, to go on with withPrefix64k (see LZ4_compress_generic()) */
typedef struct {
    const BYTE* ip;   /* end of a match : the next position to test */
    BYTE* op;
    U32 startIndex;
} LZ4_resume_t;

/* Compresses a block. Inlined, so that each set of directives gets its own specialized code.
 * source != NULL and inputSize > 0 ; with a limit on output, maxOutputSize >= 1.
 * inputConsumed is only written with fillOutput.
 * suspend (usingExtDict) : stops once the dictionary is out of reach, saves its state there and returns 0.
 * resume (withPrefix64k) : goes on from such a state. */
LZ4_FORCE_INLINE int LZ4_compress_generic_validated(
                 LZ4_stream_t_internal* const cctx,
                 const char* const source,
                 char* const dest,
                 const int inputSize,
                 int*  inputConsumed,
                 const int maxOutputSize,
                 const limitedOutput_directive outputDirective,
                 const tableType_t tableType,
                 const dict_directive dictDirective,
                 const dictIssue_directive dictIssue,
                 const int acceleration,
                 LZ4_resume_t* const suspend,
                 const LZ4_resume_t* const resume)
{
    const BYTE* const src = (const BYTE*)source;
    const BYTE* const iend = src + inputSize;
    void* const table = cctx->hashTable;
    const BYTE** const ptrTable = (const BYTE**)table;   /* byPtr */

    /* index of position p : p - base */
    U32 const startIndex = resume ? resume->startIndex : cctx->currentOffset;
    const BYTE* const base = src - startIndex;

    const LZ4_stream_t_internal* const dictCtx = cctx->dictCtx;
    int const useDictCtx = (dictDirective == usingDictCtx);
    int const extMem = (dictDirective == usingExtDict) || useDictCtx;   /* matches can start outside of the input's segment */
    const BYTE* const dictionary = useDictCtx ? dictCtx->dictionary : cctx->dictionary;
    U32 const dictSize = useDictCtx ? dictCtx->dictSize : cctx->dictSize;
    U32 const dictDelta = useDictCtx ? startIndex - dictCtx->currentOffset : 0;   /* dictCtx index + dictDelta : index in this context */
    const BYTE* const dictEnd = dictionary ? dictionary + dictSize : dictionary;
    /* a dictCtx ends at its currentOffset, a dictionary of this context at startIndex */
    const BYTE* const dictBase = (dictionary == NULL) ? NULL : dictEnd - (useDictCtx ? dictCtx->currentOffset : startIndex);

    U32 const prefixIdxLimit = startIndex - dictSize;   /* dictSmall : entries below are stale */
    int const checkDistance = (tableType != byU16) || (LZ4_DISTANCE_MAX < LZ4_DISTANCE_ABSOLUTE_MAX);
    int const compareFirst = (dictDirective == noDict) || (dictIssue == clampedTable);   /* every candidate is readable */
    /* a small block in a used table : a stale entry counts as the empty slot of a cleared table,
     * so that the output doesn't depend on previous uses of the table */
    int const usedTable = (dictDirective == noDict) && (dictIssue == dictSmall);

    const BYTE* ip = resume ? resume->ip : src;
    const BYTE* anchor = ip;
    /* resume : all candidates are within the input */
    const BYTE* lowLimit = src - (((dictDirective == withPrefix64k) && !resume) ? dictSize : 0);
    const BYTE* mflimitPlusOne;
    const BYTE* matchlimit;
    const BYTE* seqLimit;   /* suspend : where the dictionary gets out of reach */
    const BYTE* filledIp = NULL;   /* fillOutput : last position registered in the table */
    const BYTE* match;
    BYTE* token;

    BYTE* op = resume ? resume->op : (BYTE*)dest;
    BYTE* const olimit = (BYTE*)dest + maxOutputSize;

    U32 offset = 0;
    U32 forwardH;

    DEBUGLOG(5, "LZ4_compress_generic_validated: srcSize=%i, tableType=%u", inputSize, tableType);
    assert(ip != NULL);
    if (tableType == byU16) assert(inputSize<LZ4_64Klimit);
    if (tableType == byPtr) assert(dictDirective==noDict);
    assert(outputDirective == notLimited || maxOutputSize >= 1);
    assert(acceleration >= 1);

    if (!resume) {
        if (useDictCtx) {
            /* the dictionary only serves this block : the next ones use this block as history */
            cctx->dictCtx = NULL;
            cctx->dictSize = (U32)inputSize;
        } else {
            cctx->dictSize += (U32)inputSize;
        }
        cctx->currentOffset += (U32)inputSize;
        cctx->tableType = (U32)tableType;

        if (inputSize<LZ4_minLength) goto _last_literals;   /* too small for a match */
    }
    mflimitPlusOne = iend - MFLIMIT + 1;
    matchlimit = iend - LASTLITERALS;
    seqLimit = mflimitPlusOne;
    if ((suspend != NULL) && (inputSize > LZ4_DISTANCE_MAX + MFLIMIT - 1))
        seqLimit = src + LZ4_DISTANCE_MAX;

    if (resume) goto _resume;

    /* first position : registered, not tested */
    {   U32 const h = LZ4_hashPosition(ip, tableType);
        if (tableType == byPtr) ptrTable[h] = ip;
        else LZ4_putIndexOnHash(startIndex, h, table, tableType);
    }
    ip++; forwardH = LZ4_hashPosition(ip, tableType);

    for ( ; ; ) {
        /* Search : tests positions further and further apart as long as none matches */
        {   const BYTE* forwardIp = ip;
            int step = 1;
            int searchMatchNb = acceleration << LZ4_skipTrigger;
            for ( ; ; ) {
                U32 const h = forwardH;
                ip = forwardIp;
                forwardIp += step;
                step = (searchMatchNb++ >> LZ4_skipTrigger);

                if (unlikely(forwardIp > mflimitPlusOne)) goto _last_literals;
                assert(ip < mflimitPlusOne);
                forwardH = LZ4_hashPosition(forwardIp, tableType);

                if (tableType == byPtr) {
                    match = ptrTable[h];
                    ptrTable[h] = ip;
                    if ((match+LZ4_DISTANCE_MAX >= ip) && (LZ4_read32(match) == LZ4_read32(ip))) break;
                } else {
                    U32 const curIndex = (U32)(ip - base);
                    U32 matchIndex = LZ4_getIndexOnHash(h, table, tableType);
                    int tooFar;
                    assert(matchIndex <= curIndex);
                    LZ4_putIndexOnHash(curIndex, h, table, tableType);
                    if (useDictCtx && (matchIndex < startIndex)) {
                        /* nothing in the input yet : try the dictionary */
                        assert(tableType == byU32);
                        matchIndex = LZ4_getIndexOnHash(h, dictCtx->hashTable, byU32) + dictDelta;
                    }
                    if ((dictIssue == dictSmall) && (matchIndex < prefixIdxLimit)) continue;
                    assert(matchIndex < curIndex);
                    tooFar = checkDistance && (matchIndex+LZ4_DISTANCE_MAX < curIndex);
                    /* a candidate known to be readable is compared before its distance is checked :
                     * branches are better predicted. Otherwise, its position is only valid within distance. */
                    if (!compareFirst && tooFar) continue;
                    match = LZ4_indexPosition(matchIndex, startIndex, base, src, dictEnd, dictBase, dictDelta, dictDirective);
                    if ((LZ4_read32(match) == LZ4_read32(ip)) && !tooFar) {
                        if (extMem) {
                            offset = curIndex - matchIndex;
                            lowLimit = (matchIndex < startIndex) ? dictionary : src;
                        }
                        break;
                    }
                }
            }
        }

        /* Catch up : extends the match backwards */
        filledIp = ip;
        assert(ip > anchor);
        while (((ip > anchor) & (match > lowLimit)) && unlikely(ip[-1] == match[-1])) { ip--; match--; }

        /* Literals */
        {   unsigned const litLength = (unsigned)(ip - anchor);
            token = op++;
            if ((outputDirective == limitedOutput) &&
                (unlikely(op + litLength + (2 + 1 + LASTLITERALS) + (litLength/255) > olimit)) ) {
                return 0;   /* doesn't fit. The table remains valid. */
            }
            if ((outputDirective == fillOutput) &&
                /* length bytes, literals, offset, token, and the literals which must follow the last match */
                (unlikely(op + (litLength+240)/255 + litLength + 2 + 1 + MFLIMIT - MINMATCH > olimit))) {
                op--;
                goto _last_literals;
            }
            if (litLength >= RUN_MASK) {
                *token = (RUN_MASK<<ML_BITS);
                op = LZ4_writeLengthBytes(op, litLength - RUN_MASK);
            }
            else *token = (BYTE)(litLength<<ML_BITS);

            LZ4_wildCopy8(op, anchor, op+litLength);
            op+=litLength;
            DEBUGLOG(6, "seq.start:%i, literals=%u, match.start:%i",
                        (int)(anchor-src), litLength, (int)(ip-src));
        }

_next_match:
        /* A match of 4+ bytes starts at ip, its previous occurrence at match, and *token holds the literal length.
         * extMem : offset is set, and lowLimit == dictionary when the match starts within the dictionary. */

        if ((outputDirective == fillOutput) &&
            (op + 2 + 1 + MFLIMIT - MINMATCH > olimit)) {
            /* no room for this match and the literals which must follow it */
            op = token;
            goto _last_literals;
        }

        if (extMem) {
            assert(offset <= LZ4_DISTANCE_MAX && offset > 0);
            LZ4_writeLE16(op, (U16)offset);
        } else  {
            assert(ip-match <= LZ4_DISTANCE_MAX);
            LZ4_writeLE16(op, (U16)(ip - match));
        }
        op+=2;

        /* Match length */
        {   unsigned matchCode;

            if (extMem && (lowLimit==dictionary)) {
                /* up to the end of the dictionary, then from the start of the input */
                const BYTE* limit = ip + (dictEnd-match);
                assert(dictEnd > match);
                if (limit > matchlimit) limit = matchlimit;
                matchCode = LZ4_count(ip+MINMATCH, match+MINMATCH, limit);
                ip += (size_t)matchCode + MINMATCH;
                if (ip==limit) {
                    unsigned const more = LZ4_count(limit, src, matchlimit);
                    matchCode += more;
                    ip += more;
                }
            } else {
                matchCode = LZ4_count(ip+MINMATCH, match+MINMATCH, matchlimit);
                ip += (size_t)matchCode + MINMATCH;
            }

            if ((outputDirective) &&
                (unlikely(op + (1 + LASTLITERALS) + (matchCode+240)/255 > olimit)) ) {
                U32 shorterCode;
                if (outputDirective != fillOutput) return 0;   /* doesn't fit. The table remains valid. */
                /* shorten the match : 14 in the token, so that no closing byte is needed, and all the length bytes left */
                shorterCode = 15 - 1 + ((U32)(olimit - op) - 1 - LASTLITERALS) * 255;
                assert(shorterCode < matchCode);
                ip -= matchCode - shorterCode;
                matchCode = shorterCode;
                if (unlikely(ip <= filledIp)) {
                    /* the table holds positions beyond the new end of input : remove them, the table can be used again */
                    const BYTE* ptr;
                    for (ptr = ip; ptr <= filledIp; ++ptr) {
                        U32 const h = LZ4_hashPosition(ptr, tableType);
                        if (tableType == byPtr) ptrTable[h] = NULL;
                        else LZ4_putIndexOnHash(0, h, table, tableType);
                    }
                }
            }
            if (matchCode >= ML_MASK) {
                *token += ML_MASK;
                matchCode -= ML_MASK;
                /* 4 length bytes at once */
                for ( ; matchCode >= 4*255; matchCode -= 4*255) { LZ4_write32(op, 0xFFFFFFFF); op += 4; }
                LZ4_write32(op, 0xFFFFFFFF);
                op += matchCode / 255;
                *op++ = (BYTE)(matchCode % 255);
            } else
                *token += (BYTE)(matchCode);
        }
        assert(!(outputDirective == fillOutput && op + 1 + LASTLITERALS > olimit));

        anchor = ip;

        if (ip >= seqLimit) {
            if ((suspend == NULL) || (ip >= mflimitPlusOne)) break;
            /* from ip, neither candidates nor catch up can reach the dictionary */
            suspend->ip = ip;
            suspend->op = op;
            suspend->startIndex = startIndex;
            return 0;
        }

_resume:
        /* Registers ip-1, then tests ip : first against the position which follows the previous occurrence of ip-1,
         * when 8+ bytes match there, which avoids the chains of short matches that the table alone gives
         * on periodic data ; then against the table. */
        if (tableType == byPtr) {

            U32 const hPrev = LZ4_hashPosition(ip-1, tableType);
            const BYTE* const prev = ptrTable[hPrev];
            U32 const h = LZ4_hashPosition(ip, tableType);
            ptrTable[hPrev] = ip-1;
            match = ptrTable[h];
            if ((prev+1+LZ4_DISTANCE_MAX >= ip) && LZ4_match8(prev+1, ip)) match = prev+1;
            ptrTable[h] = ip;
            if ( (match+LZ4_DISTANCE_MAX >= ip)
              && (LZ4_read32(match) == LZ4_read32(ip)) )
            { token=op++; *token=0; goto _next_match; }

        } else {

            U32 const h = LZ4_hashPosition(ip, tableType);
            U32 const curIndex = (U32)(ip - base);
            U32 const hPrev = LZ4_hashPosition(ip-1, tableType);
            U32 prevIndex = LZ4_getIndexOnHash(hPrev, table, tableType);
            U32 matchIndex;
            LZ4_putIndexOnHash(curIndex-1, hPrev, table, tableType);
            if (useDictCtx && (prevIndex < startIndex))
                prevIndex = LZ4_getIndexOnHash(hPrev, dictCtx->hashTable, byU32) + dictDelta;
            if (usedTable && (prevIndex < startIndex)) prevIndex = startIndex;
            matchIndex = prevIndex + 1;
            if ( ((dictIssue==dictSmall) && (matchIndex < prefixIdxLimit))
              || (checkDistance && (matchIndex+LZ4_DISTANCE_MAX < curIndex))
              || (extMem && (matchIndex < startIndex) && (matchIndex + 8 > startIndex))   /* 8 bytes within the dictionary */
              || !LZ4_match8(LZ4_indexPosition(matchIndex, startIndex, base, src, dictEnd, dictBase, dictDelta, dictDirective), ip) ) {
                matchIndex = LZ4_getIndexOnHash(h, table, tableType);
                if (useDictCtx && (matchIndex < startIndex))
                    matchIndex = LZ4_getIndexOnHash(h, dictCtx->hashTable, byU32) + dictDelta;
            }
            assert(matchIndex < curIndex);
            LZ4_putIndexOnHash(curIndex, h, table, tableType);
            if ( !((dictIssue==dictSmall) && (matchIndex < prefixIdxLimit))
              && !(checkDistance && (matchIndex+LZ4_DISTANCE_MAX < curIndex)) ) {
                match = LZ4_indexPosition(matchIndex, startIndex, base, src, dictEnd, dictBase, dictDelta, dictDirective);
                if (LZ4_read32(match) == LZ4_read32(ip)) {
                    token=op++;
                    *token=0;
                    if (extMem) {
                        offset = curIndex - matchIndex;
                        lowLimit = (matchIndex < startIndex) ? dictionary : src;
                    }
                    goto _next_match;
                }
            }
        }

        forwardH = LZ4_hashPosition(++ip, tableType);

    }

_last_literals:
    {   size_t lastRun = (size_t)(iend - anchor);
        if ( (outputDirective) &&
            (op + lastRun + 1 + ((lastRun+255-RUN_MASK)/255) > olimit)) {
            if (outputDirective != fillOutput) return 0;   /* doesn't fit. The table remains valid. */
            /* as many literals as fit, with their token and length bytes */
            assert(olimit >= op);
            lastRun  = (size_t)(olimit-op) - 1;
            lastRun -= (lastRun + 256 - RUN_MASK) / 256;
        }
        DEBUGLOG(6, "Final literal run : %i literals", (int)lastRun);
        if (lastRun >= RUN_MASK) {
            *op++ = RUN_MASK << ML_BITS;
            op = LZ4_writeLengthBytes(op, lastRun - RUN_MASK);
        } else {
            *op++ = (BYTE)(lastRun<<ML_BITS);
        }
        LZ4_memcpy(op, anchor, lastRun);
        ip = anchor + lastRun;
        op += lastRun;
    }

    if (outputDirective == fillOutput) {
        *inputConsumed = (int)(ip - src);
    }
    assert(op > (BYTE*)dest);
    return (int)(op - (BYTE*)dest);
}

/* not inlined : one instance for all compressions which start with usingExtDict */
LZ4_FORCE_NOINLINE int LZ4_compress_resumeWithPrefix(LZ4_stream_t_internal* cctx,
                 const char* src, char* dst, int srcSize, int dstCapacity, int acceleration,
                 const LZ4_resume_t* state)
{
    return LZ4_compress_generic_validated(cctx, src, dst, srcSize, NULL, dstCapacity, limitedOutput,
                byU32, withPrefix64k, noDictIssue, acceleration, NULL, state);
}

/* Checks sizes, and handles the empty input (src can then be NULL). Inlined, as LZ4_compress_generic_validated(). */
LZ4_FORCE_INLINE int LZ4_compress_generic(
                 LZ4_stream_t_internal* const cctx,
                 const char* const src,
                 char* const dst,
                 int srcSize,
                 int *inputConsumed,
                 const int dstCapacity,
                 const limitedOutput_directive outputDirective,
                 const tableType_t tableType,
                 const dict_directive dictDirective,
                 const dictIssue_directive dictIssue,
                 const int acceleration)
{
    DEBUGLOG(5, "LZ4_compress_generic: srcSize=%i, dstCapacity=%i", srcSize, dstCapacity);

    if ((U32)srcSize > (U32)LZ4_MAX_INPUT_SIZE) { return 0; }
    if (outputDirective != notLimited && dstCapacity <= 0) return 0;
    if ((sizeof(void*) == 4) && (outputDirective != notLimited)) {
        /* Output checks compare op + length with the output limit, op + length staying below dst + LZ4_compressBound(srcSize).
         * With 32-bit pointers, this sum can wrap when dst is near the top of the address space :
         * then fail (limitedOutput), or compress less (fillOutput). */
        size_t const room = (size_t)0 - (uptrval)dst;
        if (room < (size_t)LZ4_COMPRESSBOUND(srcSize)) {
            if ((outputDirective == limitedOutput) || (room < 16)) return 0;
            srcSize = (int)((room - 16) / 256 * 255);
        }
    }
    if (srcSize == 0) {
        assert(dst != NULL);
        dst[0] = 0;
        if (outputDirective == fillOutput) {
            assert (inputConsumed != NULL);
            *inputConsumed = 0;
        }
        return 1;
    }
    assert(src != NULL);

    if ((dictDirective == usingExtDict) && (dictIssue == noDictIssue)) {
        /* the dictionary is out of reach beyond LZ4_DISTANCE_MAX : the rest is compressed in prefix mode, which is faster */
        LZ4_resume_t state;
        int result;
        assert(tableType == byU32);
        assert(outputDirective != fillOutput);
        state.ip = NULL;
        result = LZ4_compress_generic_validated(cctx, src, dst, srcSize, inputConsumed, dstCapacity, outputDirective,
                    tableType, usingExtDict, noDictIssue, acceleration, &state, NULL);
        if (state.ip == NULL) return result;   /* done, or failed */
        /* notLimited : dst is at least LZ4_compressBound(srcSize) large */
        return LZ4_compress_resumeWithPrefix(cctx, src, dst, srcSize,
                    (outputDirective == notLimited) ? LZ4_COMPRESSBOUND(srcSize) : dstCapacity,
                    acceleration, &state);
    }

    return LZ4_compress_generic_validated(cctx, src, dst, srcSize, inputConsumed, dstCapacity, outputDirective,
                tableType, dictDirective, dictIssue, acceleration, NULL, NULL);
}


static int LZ4_clampAcceleration(int acceleration)
{
    if (acceleration < 1) return LZ4_ACCELERATION_DEFAULT;
    if (acceleration > LZ4_ACCELERATION_MAX) return LZ4_ACCELERATION_MAX;
    return acceleration;
}

/* Table type for inputs too large for byU16.
 * byPtr (32-bit only) needs src > LZ4_DISTANCE_MAX, so that empty (NULL) entries are beyond the maximum distance. */
static tableType_t LZ4_largeInputTableType(const char* src)
{
    (void)src;
    return ((sizeof(void*)==4) && ((uptrval)src > LZ4_DISTANCE_MAX)) ? byPtr : byU32;
}

/* outputDirective : compile-time constant */
LZ4_FORCE_INLINE int LZ4_compress_fastReset_generic(
                 LZ4_stream_t_internal* const ctx,
                 const char* const src,
                 char* const dst,
                 const int srcSize,
                 const int dstCapacity,
                 const limitedOutput_directive outputDirective,
                 const int acceleration)
{
    if (srcSize < LZ4_64Klimit) {
        LZ4_prepareTable(ctx, srcSize, byU16);
        if (ctx->currentOffset)   /* used table : stale entries are rejected */
            return LZ4_compress_generic(ctx, src, dst, srcSize, NULL, dstCapacity, outputDirective, byU16, noDict, dictSmall, acceleration);
        return LZ4_compress_generic(ctx, src, dst, srcSize, NULL, dstCapacity, outputDirective, byU16, noDict, noDictIssue, acceleration);
    }
    {   const tableType_t tableType = LZ4_largeInputTableType(src);
        LZ4_prepareTable(ctx, srcSize, tableType);
        return LZ4_compress_generic(ctx, src, dst, srcSize, NULL, dstCapacity, outputDirective, tableType, noDict, noDictIssue, acceleration);
    }
}

int LZ4_compress_fast_extState(void* state, const char* source, char* dest, int inputSize, int maxOutputSize, int acceleration)
{
    LZ4_stream_t* const s = LZ4_initStream(state, sizeof(LZ4_stream_t));
    assert(s != NULL);
    return LZ4_compress_fast_extState_fastReset(s, source, dest, inputSize, maxOutputSize, acceleration);
}

int LZ4_compress_fast_extState_fastReset(void* state, const char* src, char* dst, int srcSize, int dstCapacity, int acceleration)
{
    LZ4_stream_t_internal* const ctx = &((LZ4_stream_t*)state)->internal_donotuse;
    acceleration = LZ4_clampAcceleration(acceleration);
    assert(ctx != NULL);

    if (dstCapacity >= LZ4_compressBound(srcSize))
        return LZ4_compress_fastReset_generic(ctx, src, dst, srcSize, 0, notLimited, acceleration);
    return LZ4_compress_fastReset_generic(ctx, src, dst, srcSize, dstCapacity, limitedOutput, acceleration);
}


int LZ4_compress_fast(const char* src, char* dest, int srcSize, int dstCapacity, int acceleration)
{
    int result;
#if (LZ4_HEAPMODE)
    LZ4_stream_t* const ctxPtr = (LZ4_stream_t*)ALLOC(sizeof(LZ4_stream_t));
    if (ctxPtr == NULL) return 0;
#else
    LZ4_stream_t ctx;
    LZ4_stream_t* const ctxPtr = &ctx;
#endif
    result = LZ4_compress_fast_extState(ctxPtr, src, dest, srcSize, dstCapacity, acceleration);

#if (LZ4_HEAPMODE)
    FREEMEM(ctxPtr);
#endif
    return result;
}


int LZ4_compress_default(const char* src, char* dst, int srcSize, int dstCapacity)
{
    return LZ4_compress_fast(src, dst, srcSize, dstCapacity, 1);
}


/* leaves the state unusable without a reset */
static int LZ4_compress_destSize_extState_internal(LZ4_stream_t* state, const char* src, char* dst, int* srcSizePtr, int targetDstSize, int acceleration)
{
    void* const s = LZ4_initStream(state, sizeof (*state));
    assert(s != NULL); (void)s;
    acceleration = LZ4_clampAcceleration(acceleration);

    if (targetDstSize >= LZ4_compressBound(*srcSizePtr))   /* everything fits */
        return LZ4_compress_fast_extState_fastReset(state, src, dst, *srcSizePtr, targetDstSize, acceleration);
    if (*srcSizePtr < LZ4_64Klimit)
        return LZ4_compress_generic(&state->internal_donotuse, src, dst, *srcSizePtr, srcSizePtr, targetDstSize, fillOutput, byU16, noDict, noDictIssue, acceleration);
    return LZ4_compress_generic(&state->internal_donotuse, src, dst, *srcSizePtr, srcSizePtr, targetDstSize, fillOutput, LZ4_largeInputTableType(src), noDict, noDictIssue, acceleration);
}

int LZ4_compress_destSize_extState(void* state, const char* src, char* dst, int* srcSizePtr, int targetDstSize, int acceleration)
{
    int const r = LZ4_compress_destSize_extState_internal((LZ4_stream_t*)state, src, dst, srcSizePtr, targetDstSize, acceleration);
    LZ4_initStream(state, sizeof (LZ4_stream_t));   /* the state is usable again */
    return r;
}


int LZ4_compress_destSize(const char* src, char* dst, int* srcSizePtr, int targetDstSize)
{
    int result;
#if (LZ4_HEAPMODE)
    LZ4_stream_t* const ctx = (LZ4_stream_t*)ALLOC(sizeof(LZ4_stream_t));
    if (ctx == NULL) return 0;
#else
    LZ4_stream_t ctxBody;
    LZ4_stream_t* const ctx = &ctxBody;
#endif
    result = LZ4_compress_destSize_extState_internal(ctx, src, dst, srcSizePtr, targetDstSize, 1);

#if (LZ4_HEAPMODE)
    FREEMEM(ctx);
#endif
    return result;
}



/*-******************************
*  Streaming compression
********************************/

LZ4_stream_t* LZ4_createStream(void)
{
    LZ4_stream_t* const lz4s = (LZ4_stream_t*)ALLOC(sizeof(LZ4_stream_t));
    LZ4_STATIC_ASSERT(sizeof(LZ4_stream_t) >= sizeof(LZ4_stream_t_internal));
    DEBUGLOG(4, "LZ4_createStream %p", (void*)lz4s);
    if (lz4s == NULL) return NULL;
    LZ4_initStream(lz4s, sizeof(*lz4s));
    return lz4s;
}

static size_t LZ4_stream_t_alignment(void)
{
#if LZ4_ALIGN_TEST
    typedef struct { char c; LZ4_stream_t t; } t_a;
    return sizeof(t_a) - sizeof(LZ4_stream_t);
#else
    return 1;
#endif
}

LZ4_stream_t* LZ4_initStream (void* buffer, size_t size)
{
    DEBUGLOG(5, "LZ4_initStream");
    if ((buffer == NULL) || (size < sizeof(LZ4_stream_t))) return NULL;
    if (!LZ4_isAligned(buffer, LZ4_stream_t_alignment())) return NULL;
    MEM_INIT(buffer, 0, sizeof(LZ4_stream_t_internal));
    return (LZ4_stream_t*)buffer;
}

void LZ4_resetStream (LZ4_stream_t* LZ4_stream)
{
    MEM_INIT(LZ4_stream, 0, sizeof(LZ4_stream_t_internal));
}

void LZ4_resetStream_fast(LZ4_stream_t* ctx) {
    LZ4_prepareTable(&(ctx->internal_donotuse), 0, byU32);
}

int LZ4_freeStream (LZ4_stream_t* LZ4_stream)
{
    if (!LZ4_stream) return 0;
    DEBUGLOG(5, "LZ4_freeStream %p", (void*)LZ4_stream);
    FREEMEM(LZ4_stream);
    return (0);
}


#define HASH_UNIT sizeof(reg_t)
/* thorough : also registers, wherever a slot is free, every position of the dictionary */
static int LZ4_loadDict_internal(LZ4_stream_t* LZ4_dict, const char* dictionary, int dictSize, int thorough)
{
    LZ4_stream_t_internal* const dict = &LZ4_dict->internal_donotuse;
    const BYTE* const dictEnd = (const BYTE*)dictionary + dictSize;
    const BYTE* p;
    U32 idx;
    int pass;

    DEBUGLOG(4, "LZ4_loadDict (%i bytes from %p into %p)", dictSize, (const void*)dictionary, (void*)LZ4_dict);

    /* a full reset : indexes restart from 0, so they can't overflow while this dictionary is used */
    LZ4_resetStream(LZ4_dict);

    /* The dictionary always ends at index 64 KB, also when it is shorter :
     * any index of the window is then valid, which lets LZ4_compress_fast_continue() use noDictIssue. */
    dict->currentOffset = 64 KB;
    /* no longer a cleared table, even without any entry : LZ4_prepareTable() has to check it */
    dict->tableType = (U32)byU32;

    if (dictSize < (int)HASH_UNIT) return 0;

    dict->dictSize = (dictSize > 64 KB) ? 64 KB : (U32)dictSize;
    dict->dictionary = dictEnd - dict->dictSize;

    /* pass 0 : every third position, the last one of a slot wins. pass 1 (thorough) : the first one of a free slot. */
    for (pass = 0; pass <= thorough; pass++) {
        for (p = dict->dictionary, idx = dict->currentOffset - dict->dictSize;
             p <= dictEnd-HASH_UNIT;
             p += (pass ? 1 : 3), idx += (pass ? 1 : 3)) {
            U32 const h = LZ4_hashPosition(p, byU32);
            if (!pass || (dict->hashTable[h] <= dict->currentOffset - 64 KB))
                dict->hashTable[h] = idx;
        }
    }

    return (int)dict->dictSize;
}

int LZ4_loadDict(LZ4_stream_t* LZ4_dict, const char* dictionary, int dictSize)
{
    return LZ4_loadDict_internal(LZ4_dict, dictionary, dictSize, 0);
}

int LZ4_loadDictSlow(LZ4_stream_t* LZ4_dict, const char* dictionary, int dictSize)
{
    return LZ4_loadDict_internal(LZ4_dict, dictionary, dictSize, 1);
}

void LZ4_attach_dictionary(LZ4_stream_t* workingStream, const LZ4_stream_t* dictionaryStream)
{
    LZ4_stream_t_internal* const ctx = &workingStream->internal_donotuse;
    const LZ4_stream_t_internal* dictCtx = (dictionaryStream == NULL) ? NULL :
        &(dictionaryStream->internal_donotuse);

    DEBUGLOG(4, "LZ4_attach_dictionary (%p, %p, size %u)",
             (void*)workingStream, (const void*)dictionaryStream,
             dictCtx != NULL ? dictCtx->dictSize : 0);

    if (dictCtx != NULL) {
        /* The dictionary replaces the history of the stream. The reset also adds a gap of 64 KB to the indexes,
         * which keeps them at or above those of the dictionary : the dictDelta of the compressor must not wrap. */
        if ((dictCtx->dictSize != 0) && (ctx->currentOffset != 0)) {
            LZ4_resetStream_fast(workingStream);
        }
        /* An entry of the working table must be able to tell "nothing here, see the dictionary" :
         * that is any index below the start of the input, which therefore can't be 0. */
        if (ctx->currentOffset == 0) {
            ctx->currentOffset = 64 KB;
            ctx->tableType = (U32)byU32;   /* no longer a cleared table : LZ4_prepareTable() has to check it */
        }
        assert(dictCtx->dictSize == 0 || ctx->currentOffset >= dictCtx->currentOffset);

        if (dictCtx->dictSize == 0) dictCtx = NULL;   /* an empty dictionary is not attached */
    }
    ctx->dictCtx = dictCtx;
}


/* brings indexes back to 64 KB when they could overflow (beyond 2 GB, ptrdiff_t can overflow on 32-bit systems) */
static void LZ4_renormDictT(LZ4_stream_t_internal* LZ4_dict, int nextSize)
{
    assert(nextSize >= 0);
    if (LZ4_dict->currentOffset + (unsigned)nextSize > 0x80000000) {
        U32 const delta = LZ4_dict->currentOffset - 64 KB;
        const BYTE* dictEnd = LZ4_dict->dictionary + LZ4_dict->dictSize;
        int i;
        DEBUGLOG(4, "LZ4_renormDictT");
        for (i=0; i<LZ4_HASH_SIZE_U32; i++) {
            if (LZ4_dict->hashTable[i] < delta) LZ4_dict->hashTable[i]=0;
            else LZ4_dict->hashTable[i] -= delta;
        }
        LZ4_dict->currentOffset = 64 KB;
        if (LZ4_dict->dictSize > 64 KB) LZ4_dict->dictSize = 64 KB;
        LZ4_dict->dictionary = dictEnd - LZ4_dict->dictSize;
    }
}


/* The history covers neither the whole window nor all the positions indexed so far :
 * the table can hold entries from before the history, to reject (dictSmall). */
static int LZ4_isDictSmall(const LZ4_stream_t_internal* streamPtr)
{
    return (streamPtr->dictSize < 64 KB) && (streamPtr->dictSize < streamPtr->currentOffset);
}

/* from this input size (2 KB by default, at most 4 KB),
 * copying the table of an attached dictionary is faster than searching both tables */
#define LZ4_DICTCTX_COPY_THRESHOLD ((LZ4_HASHTABLESIZE / 8 < 4 KB) ? (LZ4_HASHTABLESIZE / 8) : 4 KB)

/* prefix mode, from this input size (32 KB by default) :
 * clamping the table, to compare candidates before checking their distance, is faster */
#define LZ4_CLAMP_TABLE_THRESHOLD (LZ4_HASHTABLESIZE * 2)

/* Raises the entries below lowIdx, the start of the history known to be present, to lowIdx : every candidate becomes readable.
 * Raised entries are still beyond LZ4_DISTANCE_MAX of the next input, so the output doesn't change. */
static void LZ4_clampTable(LZ4_stream_t_internal* cctx, U32 lowIdx)
{
    U32* const hashTable = cctx->hashTable;
    int i;
    for (i = 0; i < LZ4_HASH_SIZE_U32; i++)
        if (hashTable[i] < lowIdx) hashTable[i] = lowIdx;
}


int LZ4_compress_fast_continue (LZ4_stream_t* LZ4_stream,
                                const char* source, char* dest,
                                int inputSize, int maxOutputSize,
                                int acceleration)
{
    LZ4_stream_t_internal* const streamPtr = &LZ4_stream->internal_donotuse;
    const char* dictEnd = streamPtr->dictSize ? (const char*)streamPtr->dictionary + streamPtr->dictSize : NULL;
    int result;

    DEBUGLOG(5, "LZ4_compress_fast_continue (inputSize=%i, dictSize=%u)", inputSize, streamPtr->dictSize);

    /* new stream, without history : the table is cleared when that is faster */
    if ((streamPtr->dictSize == 0) && (streamPtr->dictCtx == NULL) && (inputSize >= LZ4_CLEAR_TABLE_THRESHOLD))
        LZ4_prepareTable(streamPtr, inputSize, byU32);

    LZ4_renormDictT(streamPtr, inputSize);
    acceleration = LZ4_clampAcceleration(acceleration);

    /* a dictionary too small for a hash is dropped, for the faster prefix mode.
     * Not for an empty input : the next call could continue the prefix. */
    if ( (streamPtr->dictSize < 4)
      && (dictEnd != source)
      && (inputSize > 0)
      && (streamPtr->dictCtx == NULL) ) {
        streamPtr->dictSize = 0;
        streamPtr->dictionary = (const BYTE*)source;
        dictEnd = source;
    }

    /* input overlapping the dictionary : only the part of the dictionary beyond the input remains */
    {   const char* const sourceEnd = source + inputSize;
        if ((sourceEnd > (const char*)streamPtr->dictionary) && (source < dictEnd)) {
            streamPtr->dictSize = (sourceEnd < dictEnd) ? (U32)(dictEnd - sourceEnd) : 0;
            if (streamPtr->dictSize > 64 KB) streamPtr->dictSize = 64 KB;
            if (streamPtr->dictSize < 4) streamPtr->dictSize = 0;
            streamPtr->dictionary = (const BYTE*)dictEnd - streamPtr->dictSize;
        }
    }

    /* prefix mode : the input follows the history */
    if (dictEnd == source) {
        if (LZ4_isDictSmall(streamPtr))
            return LZ4_compress_generic(streamPtr, source, dest, inputSize, NULL, maxOutputSize, limitedOutput, byU32, withPrefix64k, dictSmall, acceleration);
        if (inputSize >= LZ4_CLAMP_TABLE_THRESHOLD) {
            /* the last 64 KB of history are present, as LZ4_compress_fast_continue() requires */
            U32 const lowIdx = streamPtr->currentOffset - ((streamPtr->dictSize < 64 KB) ? streamPtr->dictSize : 64 KB);
            assert(streamPtr->dictSize <= streamPtr->currentOffset);
            if (lowIdx) LZ4_clampTable(streamPtr, lowIdx);
            return LZ4_compress_generic(streamPtr, source, dest, inputSize, NULL, maxOutputSize, limitedOutput, byU32, withPrefix64k, clampedTable, acceleration);
        }
        return LZ4_compress_generic(streamPtr, source, dest, inputSize, NULL, maxOutputSize, limitedOutput, byU32, withPrefix64k, noDictIssue, acceleration);
    }

    /* the history is elsewhere */
    if (streamPtr->dictCtx) {
        /* The table of a dictCtx, made by LZ4_loadDict(), has no entry between its currentOffset - 64 KB
         * and the start of its dictionary : noDictIssue is right, even for a dictionary smaller than 64 KB. */
        if (inputSize >= LZ4_DICTCTX_COPY_THRESHOLD) {
            /* searching a single table is worth the copy */
            LZ4_memcpy(streamPtr, streamPtr->dictCtx, sizeof(*streamPtr));
            result = LZ4_compress_generic(streamPtr, source, dest, inputSize, NULL, maxOutputSize, limitedOutput, byU32, usingExtDict, noDictIssue, acceleration);
        } else {
            result = LZ4_compress_generic(streamPtr, source, dest, inputSize, NULL, maxOutputSize, limitedOutput, byU32, usingDictCtx, noDictIssue, acceleration);
        }
    } else if (LZ4_isDictSmall(streamPtr)) {
        result = LZ4_compress_generic(streamPtr, source, dest, inputSize, NULL, maxOutputSize, limitedOutput, byU32, usingExtDict, dictSmall, acceleration);
    } else {
        result = LZ4_compress_generic(streamPtr, source, dest, inputSize, NULL, maxOutputSize, limitedOutput, byU32, usingExtDict, noDictIssue, acceleration);
    }
    streamPtr->dictionary = (const BYTE*)source;
    streamPtr->dictSize = (U32)inputSize;
    return result;
}


/* for tests : always compresses with the history as an external dictionary */
int LZ4_compress_forceExtDict (LZ4_stream_t* LZ4_dict, const char* source, char* dest, int srcSize)
{
    LZ4_stream_t_internal* const streamPtr = &LZ4_dict->internal_donotuse;
    int result;

    LZ4_renormDictT(streamPtr, srcSize);

    if (LZ4_isDictSmall(streamPtr)) {
        result = LZ4_compress_generic(streamPtr, source, dest, srcSize, NULL, 0, notLimited, byU32, usingExtDict, dictSmall, 1);
    } else {
        result = LZ4_compress_generic(streamPtr, source, dest, srcSize, NULL, 0, notLimited, byU32, usingExtDict, noDictIssue, 1);
    }

    streamPtr->dictionary = (const BYTE*)source;
    streamPtr->dictSize = (U32)srcSize;

    return result;
}


/* The stream is usable right after, with its history in safeBuffer : no LZ4_loadDict() needed. */
int LZ4_saveDict (LZ4_stream_t* LZ4_dict, char* safeBuffer, int dictSize)
{
    LZ4_stream_t_internal* const dict = &LZ4_dict->internal_donotuse;

    DEBUGLOG(5, "LZ4_saveDict : dictSize=%i, safeBuffer=%p", dictSize, (void*)safeBuffer);

    if (dictSize < 0) dictSize = 0;
    if (dictSize > 64 KB) dictSize = 64 KB;
    if ((U32)dictSize > dict->dictSize) dictSize = (int)dict->dictSize;

    if (safeBuffer == NULL) assert(dictSize == 0);
    if (dictSize > 0) {
        assert(dict->dictionary);
        LZ4_memmove(safeBuffer, dict->dictionary + dict->dictSize - dictSize, (size_t)dictSize);
    }

    dict->dictionary = (const BYTE*)safeBuffer;
    dict->dictSize = (U32)dictSize;

    return dictSize;
}



/*-*******************************
 *  Decompression
 ********************************/

typedef enum { decode_full_block = 0, partial_decode = 1 } earlyEnd_directive;
typedef enum { complete_input = 0, incomplete_input = 1 } inputEnd_directive;

#undef MIN
#define MIN(a,b)    ( (a) < (b) ? (a) : (b) )


/* length bytes of a trusted input, of unknown end */
static size_t LZ4_readLengthBytes_unsafe(const BYTE** pp)
{
    size_t b, l = 0;
    do { b = **pp; (*pp)++; l += b; } while (b==255);
    return l;
}

/* Decoder of LZ4_decompress_fast*() (deprecated) : decodes a whole block of decompressedSize bytes,
 * without knowing the input size nor validating the input. Simple, not fast.
 * prefixSize : history before ostart. dictStart, dictSize : earlier history (NULL, 0 : none).
 * @return : number of bytes read from input, or -1 */
LZ4_FORCE_INLINE int
LZ4_decompress_unsafe_generic(
                 const BYTE* const istart,
                 BYTE* const ostart,
                 int decompressedSize,
                 size_t prefixSize,
                 const BYTE* const dictStart,
                 const size_t dictSize)
{
    const BYTE* ip = istart;
    BYTE* op = ostart;
    BYTE* oend;
    const BYTE* const prefixStart = ostart - prefixSize;

    DEBUGLOG(5, "LZ4_decompress_unsafe_generic");
    if (dictStart == NULL) assert(dictSize == 0);
    if (decompressedSize < 0) return -1;
    oend = ostart + decompressedSize;

    for ( ; ; ) {
        unsigned const token = *ip++;
        size_t ll = token >> ML_BITS;
        size_t ml = token & ML_MASK;
        size_t offset, history, u;
        const BYTE* match;

        if (ll == RUN_MASK) ll += LZ4_readLengthBytes_unsafe(&ip);
        if ((size_t)(oend-op) < ll) return -1;
        LZ4_memmove(op, ip, ll);   /* in-place decompression is supported */
        op += ll;
        ip += ll;
        if ((size_t)(oend-op) < MFLIMIT) {
            if (op==oend) break;
            return -1;   /* a match can't start that close to the end */
        }

        offset = LZ4_readLE16(ip);
        ip += 2;
        if (ml == ML_MASK) ml += LZ4_readLengthBytes_unsafe(&ip);
        ml += MINMATCH;
        if ((size_t)(oend-op) < ml) return -1;

        history = (size_t)(op - prefixStart);
        if (offset > history + dictSize) return -1;
        match = op - offset;
        if (offset > history) {
            /* starts within the dictionary, may go on from the start of the prefix */
            size_t const inDict = MIN(ml, offset - history);
            LZ4_memmove(op, dictStart + dictSize - (offset - history), inDict);
            op += inDict;
            ml -= inDict;
            match = prefixStart;
        }
        for (u = 0; u < ml; u++) op[u] = match[u];   /* overlap allowed */
        op += ml;
        if ((size_t)(oend-op) < LASTLITERALS) return -1;   /* a match can't end that close to the end */
    }
    return (int)(ip - istart);
}


/* Adds to *lengthPtr the length bytes at *ipPtr, which it advances.
 * @return : 0 when they reach ilimit (within input), or when the length overflows */
LZ4_FORCE_INLINE int
LZ4_readLengthBytes(size_t* lengthPtr, const BYTE** ipPtr, const BYTE* ilimit)
{
    const BYTE* ip = *ipPtr;
    size_t length = *lengthPtr;
    size_t s;
    do {
        if (unlikely(ip >= ilimit)) return 0;
        s = *ip++;
        length += s;
        if ((sizeof(length) < 8) && unlikely(length > ((size_t)(-1)/2))) return 0;
    } while (s == 255);
    *ipPtr = ip;
    *lengthPtr = length;
    return 1;
}

/* Copies a match (match < op, overlap allowed) without writing beyond op+length.
 * The invalid offset 0 (match == op) gives zeroes.
 * Not inlined : rarely used, and its memcpy() calls would weigh on the loops of the decoder.
 * @return : end of the match in output */
LZ4_FORCE_NOINLINE BYTE*
LZ4_copyMatchExact(BYTE* op, const BYTE* match, size_t length)
{
    size_t period = (size_t)(op - match);
    if (unlikely(period == 0)) {
        MEM_INIT(op, 0, length);
        return op + length;
    }
    /* each round copies all the bytes available, which doubles the period.
     * Beyond 2 KB it stays the same : larger copies of bytes just written are slower. */
    while (length > period) {
        LZ4_memcpy(op, match, period);
        op += period;
        length -= period;
        if (period >= 2048) match += period;
        else period *= 2;
    }
    LZ4_memcpy(op, match, length);
    return op + length;
}

/* Copies a match which starts within the external dictionary (match < lowPrefix), and may go on in the current block.
 * @return : end of the match in output */
LZ4_FORCE_INLINE BYTE*
LZ4_copyExtDictMatch(BYTE* op, const BYTE* match, size_t length,
                     const BYTE* lowPrefix, const BYTE* dictEnd)
{
    size_t const inDict = (size_t)(lowPrefix - match);
    if (length <= inDict) {
        LZ4_memmove(op, dictEnd - inDict, length);
        return op + length;
    }
    LZ4_memcpy(op, dictEnd - inDict, inDict);
    return LZ4_copyMatchExact(op + inDict, lowPrefix, length - inDict);
}

/* The decoder of all LZ4_decompress_safe*() functions. Inlined, so that each set of directives gets its own specialized code.
 * outputSize : dstCapacity, or the smaller of dstCapacity and targetOutputSize with partialDecoding.
 * lowPrefix : start of the history which precedes dst (== dst : none).
 * dictStart, dictSize : external dictionary, with usingExtDict (dictSize is 0 with noDict).
 * incompleteInput : the block goes on beyond srcSize ; decoding stops before the first sequence it can't decode,
 *                   and *srcEndPtr receives its position. */
LZ4_FORCE_INLINE int
LZ4_decompress_generic(
                 const char* const src,
                 char* const dst,
                 int srcSize,
                 int outputSize,
                 earlyEnd_directive partialDecoding,
                 dict_directive dict,
                 const BYTE* const lowPrefix,
                 const BYTE* const dictStart,
                 const size_t dictSize,
                 inputEnd_directive incompleteInput,
                 const char** srcEndPtr)
{
    if ((src == NULL) || (outputSize < 0)) { return -1; }

    {   const BYTE* ip = (const BYTE*) src;
        const BYTE* const iend = ip + srcSize;

        BYTE* op = (BYTE*) dst;
        BYTE* const oend = op + outputSize;

        const BYTE* const dictEnd = (dictStart == NULL) ? NULL : dictStart + dictSize;

        /* an offset can't pass a prefix of 64 KB */
        const int checkOffset = (dict != withPrefix64k) && (dictSize < (int)(64 KB));

        /* limits of the shortcut : up to 14 literals, an offset, and a match of up to 18 bytes */
        const BYTE* const shortiend = iend - 14 - 2;
        const BYTE* const shortoend = oend - 14 - 18;

        /* current sequence */
        unsigned token;
        size_t ll;   /* literal length */
        size_t ml;   /* match length */
        size_t offset;
        const BYTE* match;
        BYTE* cpy;

        /* start of the current sequence, where incompleteInput stops */
        const BYTE* seqIp = NULL;
        BYTE* seqOp = NULL;

        DEBUGLOG(5, "LZ4_decompress_generic (srcSize:%i, dstSize:%i)", srcSize, outputSize);

        assert(lowPrefix <= op);
        if (unlikely(outputSize==0)) {
            if (partialDecoding) return 0;
            if ((srcSize==1) && (*ip==0)) return 0;   /* empty block */
            return (srcSize > 1) ? -2 : -1;
        }
        if (unlikely(srcSize<=0)) { return -1; }

#if LZ4_FAST_DEC_LOOP
        /* Fast loop : as long as FASTLOOP_SAFE_DISTANCE bytes of output remain, and input is not close to its end,
         * copying whole stripes beats unpredictable branches.
         * Not when a ring buffer restarts with its oldest history, in the external dictionary, just ahead of op :
         * rings sized with the margin of v1.10.0 and before leave as little as 16 bytes, which stripes would overwrite. */
        if ( ((oend - op) >= FASTLOOP_SAFE_DISTANCE)
          && !( (dict==usingExtDict)
             && ((uptrval)dictEnd - (uptrval)lowPrefix - LZ4_DISTANCE_ABSOLUTE_MAX < FASTLOOP_SAFE_DISTANCE) ) ) {
            for ( ; ; ) {
                assert(oend - op >= FASTLOOP_SAFE_DISTANCE);
                assert(ip < iend);
                seqIp = ip; seqOp = op;
                token = *ip++;
                ll = token >> ML_BITS;

                /* close to the end of input (literals, offset, next token) : the safe loop takes this sequence */
                if (ip > iend-(16 + 1)) { ip = seqIp; break; }

                if (ll == RUN_MASK) {
                    /* 15+ literals follow the length bytes, which therefore can't be among the last 15 bytes of input */
                    if (!LZ4_readLengthBytes(&ll, &ip, iend - RUN_MASK)) goto _output_error;
                    if (unlikely((uptrval)(op)+ll<(uptrval)(op))) { goto _output_error; }   /* pointer overflow */
                    if (unlikely((uptrval)(ip)+ll<(uptrval)(ip))) { goto _output_error; }

                    /* too close to an end for a wild copy : nothing is written yet, the safe loop takes this sequence */
                    cpy = op+ll;
                    LZ4_STATIC_ASSERT(MFLIMIT >= WILDCOPYLENGTH);
#  if LZ4_WILDCOPY64
                    if ((cpy>oend-64) || (ip+ll>iend-64)) { ip = seqIp; break; }
                    LZ4_wildCopy64(op, ip, cpy);
#  else
                    if ((cpy>oend-32) || (ip+ll>iend-32)) { ip = seqIp; break; }
                    LZ4_wildCopy32(op, ip, cpy);
#  endif
                    ip += ll; op = cpy;
                } else {
                    LZ4_memcpy(op, ip, 16);   /* up to 14 literals */
                    ip += ll; op += ll;
                }

                offset = LZ4_readLE16(ip); ip+=2;
                match = op - offset;
                assert(match <= op);

                ml = token & ML_MASK;
                if (ml == ML_MASK) {
                    /* a token and LASTLITERALS literals, at least, follow the length bytes */
                    if (!LZ4_readLengthBytes(&ml, &ip, iend - (1 + LASTLITERALS))) goto _output_error;
                    if (unlikely((uptrval)(op)+ml+MINMATCH<(uptrval)op)) { goto _output_error; }   /* pointer overflow */
                }
                ml += MINMATCH;

                if (op + ml >= oend - FASTLOOP_SAFE_DISTANCE) goto safe_match_copy;

                /* short match (length within the token), no overlap, within the prefix : 18 bytes at once */
                if ( ((token & ML_MASK) != ML_MASK) && (offset >= 8)
                  && ((dict == withPrefix64k) || (match >= lowPrefix)) ) {
                    LZ4_memcpy(op, match, 8);
                    LZ4_memcpy(op+8, match+8, 8);
                    LZ4_memcpy(op+16, match+16, 2);
                    op += ml;
                    continue;
                }

                if ( checkOffset && (unlikely(match + dictSize < lowPrefix)) ) goto _offset_error;

                if ((dict==usingExtDict) && (match < lowPrefix)) {
                    size_t const inDict = (size_t)(lowPrefix - match);
                    assert(dictEnd != NULL);
                    if (ml + 16 <= inDict) {
                        /* 16 more bytes of dictionary follow the match : wild copy */
                        LZ4_wildCopy16(op, dictEnd - inDict, op + ml);
                        op += ml;
                    } else {
                        op = LZ4_copyExtDictMatch(op, match, ml, lowPrefix, dictEnd);
                    }
                    continue;
                }

                cpy = op + ml;
                assert((op <= oend) && (oend-op >= 64));
                if (unlikely(offset<16)) {
                    LZ4_memcpy_using_offset(op, match, cpy, offset);
#  if LZ4_WILDCOPY64
                } else if (offset >= 64) {
                    LZ4_wildCopy64(op, match, cpy);
#  endif
                } else {
                    LZ4_wildCopy32(op, match, cpy);
                }
                op = cpy;
            }
        }
#endif

        /* Safe loop : neither writes beyond oend nor reads beyond iend. Decodes the whole block,
         * or what the fast loop left : from the start of a sequence, or from safe_match_copy with a decoded match. */
        for ( ; ; ) {
            assert(ip < iend);
            seqIp = ip; seqOp = op;
            token = *ip++;
            ll = token >> ML_BITS;

            /* Shortcut for the common case, in 2 stages, with a single test of the room left for both :
             * up to 14 literals, copied as 16 bytes ; then a match of up to 18 bytes without overlap, copied as 18 bytes.
             * Strictly less than shortiend : at least one byte of input remains afterwards. */
            if ( (ll != RUN_MASK)
              && likely((ip < shortiend) & (op <= shortoend)) ) {
                LZ4_memcpy(op, ip, 16);
                op += ll; ip += ll;

                offset = LZ4_readLE16(ip); ip += 2;
                match = op - offset;
                assert(match <= op);
                ml = token & ML_MASK;

                if ( (ml != ML_MASK)
                  && (offset >= 8)
                  && (dict==withPrefix64k || match >= lowPrefix) ) {
                    LZ4_memcpy(op + 0, match + 0, 8);
                    LZ4_memcpy(op + 8, match + 8, 8);
                    LZ4_memcpy(op +16, match +16, 2);
                    op += ml + MINMATCH;
                    continue;
                }
                /* not such a match : the general case below decodes it */
            } else {
                if (ll == RUN_MASK) {
                    /* 15+ literals follow the length bytes, which therefore can't be among the last 15 bytes of input */
                    if (!LZ4_readLengthBytes(&ll, &ip, iend - RUN_MASK)) goto _output_error;
                    if (unlikely((uptrval)(op)+ll<(uptrval)(op))) { goto _output_error; }   /* pointer overflow */
                    if (unlikely((uptrval)(ip)+ll<(uptrval)(ip))) { goto _output_error; }
                }

                cpy = op+ll;
                LZ4_STATIC_ASSERT(MFLIMIT >= WILDCOPYLENGTH);
                if ((cpy>oend-MFLIMIT) || (ip+ll>iend-(2+1+LASTLITERALS))) {
                    /* Close to an end : these are the last literals of the block. Except that partialDecoding
                     * can also stop within any literals, and that incompleteInput stops before them. */
                    if (incompleteInput) goto _incomplete;
                    if (partialDecoding) {
                        ll = MIN(ll, (size_t)(iend-ip));
                        ll = MIN(ll, (size_t)(oend-op));
                    } else if ((ip+ll != iend) || (cpy > oend)) {
                        /* the last literals end with the input, within output */
                        if ((ip+ll <= iend) && (cpy > oend-MFLIMIT)) goto _dst_too_small;   /* output full, input left */
                        goto _output_error;
                    }
                    LZ4_memmove(op, ip, ll);   /* in-place decompression is supported */
                    ip += ll;
                    op += ll;
                    /* partialDecoding goes on when output is not full and input has a match left */
                    if (!partialDecoding || (op == oend) || (ip >= (iend-2))) {
                        break;
                    }
                } else {
                    LZ4_wildCopy8(op, ip, cpy);
                    ip += ll; op = cpy;
                }

                offset = LZ4_readLE16(ip); ip+=2;
                match = op - offset;
                ml = token & ML_MASK;
            }

            if (ml == ML_MASK) {
                /* a token and LASTLITERALS literals, at least, follow the length bytes */
                if (!LZ4_readLengthBytes(&ml, &ip, iend - (1 + LASTLITERALS))) goto _output_error;
                if (unlikely((uptrval)(op)+ml+MINMATCH<(uptrval)op)) goto _output_error;   /* pointer overflow */
            }
            ml += MINMATCH;

#if LZ4_FAST_DEC_LOOP
        safe_match_copy:
#endif
            /* literals are copied ; match, offset and ml (with MINMATCH) are set ; the offset is not checked yet */
            if ((checkOffset) && (unlikely(match + dictSize < lowPrefix))) goto _offset_error;

            /* the last LASTLITERALS bytes of a block are literals */
            assert(op <= oend);
            if (unlikely(op+ml > oend-LASTLITERALS)) {
                if (partialDecoding) ml = MIN(ml, (size_t)(oend-op));
                else goto _dst_too_small;
            }

            if ((dict==usingExtDict) && (match < lowPrefix)) {
                assert(dictEnd != NULL);
                op = LZ4_copyExtDictMatch(op, match, ml, lowPrefix, dictEnd);
                continue;
            }
            assert(match >= lowPrefix);

            if (unlikely(op+ml > oend-MATCH_SAFEGUARD_DISTANCE)) {   /* no room for a wild copy */
                op = LZ4_copyMatchExact(op, match, ml);
                if (op == oend) { break; }   /* partialDecoding : output is full */
                continue;
            }

            cpy = op + ml;
            LZ4_memcpy_using_offset_base(op, match, cpy, offset);
            op = cpy;
        }

        assert(!incompleteInput);   /* stops before the last literals, never at the end of the block */
        DEBUGLOG(5, "decoded %i bytes", (int) (((char*)op)-dst));
        return (int) (((char*)op)-dst);

    _incomplete:
        *srcEndPtr = (const char*)seqIp;
        return (int)(seqOp - (BYTE*)dst);

        /* error codes : see LZ4_decompress_safe() in lz4.h.
         * incompleteInput : input ends within the sequence, or output is full, or the sequence is invalid,
         * which the decoder of the complete block will report. */
    _output_error:
        if (incompleteInput) goto _incomplete;
        return -1;
    _dst_too_small:
        if (incompleteInput) goto _incomplete;
        return -2;
    _offset_error:
        if (incompleteInput) goto _incomplete;
        return -3;
    }
}


/*===== Instances of the decoder =====*/

LZ4_FORCE_O2
int LZ4_decompress_safe(const char* source, char* dest, int compressedSize, int maxDecompressedSize)
{
    return LZ4_decompress_generic(source, dest, compressedSize, maxDecompressedSize,
                                  decode_full_block, noDict,
                                  (BYTE*)dest, NULL, 0,
                                  complete_input, NULL);
}

LZ4_FORCE_O2
int LZ4_decompress_safe_partial(const char* src, char* dst, int compressedSize, int targetOutputSize, int dstCapacity)
{
    dstCapacity = MIN(targetOutputSize, dstCapacity);
    return LZ4_decompress_generic(src, dst, compressedSize, dstCapacity,
                                  partial_decode,
                                  noDict, (BYTE*)dst, NULL, 0,
                                  complete_input, NULL);
}

LZ4_FORCE_O2
int LZ4_decompress_fast(const char* source, char* dest, int originalSize)
{
    return LZ4_decompress_unsafe_generic(
                (const BYTE*)source, (BYTE*)dest, originalSize,
                0, NULL, 0);
}

LZ4_FORCE_O2
int LZ4_decompress_safe_withPrefix64k(const char* source, char* dest, int compressedSize, int maxOutputSize)
{
    return LZ4_decompress_generic(source, dest, compressedSize, maxOutputSize,
                                  decode_full_block, withPrefix64k,
                                  (BYTE*)dest - 64 KB, NULL, 0,
                                  complete_input, NULL);
}

LZ4_FORCE_O2
static int LZ4_decompress_safe_partial_withPrefix64k(const char* source, char* dest, int compressedSize, int targetOutputSize, int dstCapacity)
{
    dstCapacity = MIN(targetOutputSize, dstCapacity);
    return LZ4_decompress_generic(source, dest, compressedSize, dstCapacity,
                                  partial_decode, withPrefix64k,
                                  (BYTE*)dest - 64 KB, NULL, 0,
                                  complete_input, NULL);
}

int LZ4_decompress_fast_withPrefix64k(const char* source, char* dest, int originalSize)
{
    return LZ4_decompress_unsafe_generic(
                (const BYTE*)source, (BYTE*)dest, originalSize,
                64 KB, NULL, 0);
}

LZ4_FORCE_O2
static int LZ4_decompress_safe_withSmallPrefix(const char* source, char* dest, int compressedSize, int maxOutputSize,
                                               size_t prefixSize)
{
    return LZ4_decompress_generic(source, dest, compressedSize, maxOutputSize,
                                  decode_full_block, noDict,
                                  (BYTE*)dest-prefixSize, NULL, 0,
                                  complete_input, NULL);
}

LZ4_FORCE_O2
static int LZ4_decompress_safe_partial_withSmallPrefix(const char* source, char* dest, int compressedSize, int targetOutputSize, int dstCapacity,
                                               size_t prefixSize)
{
    dstCapacity = MIN(targetOutputSize, dstCapacity);
    return LZ4_decompress_generic(source, dest, compressedSize, dstCapacity,
                                  partial_decode, noDict,
                                  (BYTE*)dest-prefixSize, NULL, 0,
                                  complete_input, NULL);
}

LZ4_FORCE_O2
int LZ4_decompress_safe_forceExtDict(const char* source, char* dest,
                                     int compressedSize, int maxOutputSize,
                                     const void* dictStart, size_t dictSize)
{
    return LZ4_decompress_generic(source, dest, compressedSize, maxOutputSize,
                                  decode_full_block, usingExtDict,
                                  (BYTE*)dest, (const BYTE*)dictStart, dictSize,
                                  complete_input, NULL);
}

LZ4_FORCE_O2
int LZ4_decompress_safe_partial_forceExtDict(const char* source, char* dest,
                                     int compressedSize, int targetOutputSize, int dstCapacity,
                                     const void* dictStart, size_t dictSize)
{
    dstCapacity = MIN(targetOutputSize, dstCapacity);
    return LZ4_decompress_generic(source, dest, compressedSize, dstCapacity,
                                  partial_decode, usingExtDict,
                                  (BYTE*)dest, (const BYTE*)dictStart, dictSize,
                                  complete_input, NULL);
}

LZ4_FORCE_O2
static int LZ4_decompress_fast_extDict(const char* source, char* dest, int originalSize,
                                       const void* dictStart, size_t dictSize)
{
    return LZ4_decompress_unsafe_generic(
                (const BYTE*)source, (BYTE*)dest, originalSize,
                0, (const BYTE*)dictStart, dictSize);
}

/* history in 2 parts, as in a ring buffer : a prefix, and an external dictionary before it */
LZ4_FORCE_INLINE
int LZ4_decompress_safe_doubleDict(const char* source, char* dest, int compressedSize, int maxOutputSize,
                                   size_t prefixSize, const void* dictStart, size_t dictSize)
{
    return LZ4_decompress_generic(source, dest, compressedSize, maxOutputSize,
                                  decode_full_block, usingExtDict,
                                  (BYTE*)dest-prefixSize, (const BYTE*)dictStart, dictSize,
                                  complete_input, NULL);
}

LZ4_FORCE_O2
static int LZ4_decompress_incomplete_withPrefix(const char* src, char* dst, int srcSize, int dstCapacity,
                                                size_t prefixSize, const char** srcEndPtr)
{
    return LZ4_decompress_generic(src, dst, srcSize, dstCapacity,
                                  decode_full_block, noDict,
                                  (BYTE*)dst - prefixSize, NULL, 0,
                                  incomplete_input, srcEndPtr);
}

LZ4_FORCE_O2
static int LZ4_decompress_incomplete_extDict(const char* src, char* dst, int srcSize, int dstCapacity,
                                             const char* dictStart, size_t dictSize, const char** srcEndPtr)
{
    return LZ4_decompress_generic(src, dst, srcSize, dstCapacity,
                                  decode_full_block, usingExtDict,
                                  (BYTE*)dst, (const BYTE*)dictStart, dictSize,
                                  incomplete_input, srcEndPtr);
}

int LZ4_decompress_incomplete(const char* src, char* dst, int* srcSizePtr, int dstCapacity,
                              const char* dictStart, int dictSize)
{
    const char* srcEnd = src;
    int decodedSize;
    if ((srcSizePtr == NULL) || (*srcSizePtr < 0) || (dictSize < 0)) return -1;
    if ((*srcSizePtr == 0) || (dstCapacity == 0)) { *srcSizePtr = 0; return 0; }
    if ((dictSize == 0) || (dictStart + dictSize == dst)) {
        decodedSize = LZ4_decompress_incomplete_withPrefix(src, dst, *srcSizePtr, dstCapacity,
                                                           (size_t)dictSize, &srcEnd);
    } else {
        decodedSize = LZ4_decompress_incomplete_extDict(src, dst, *srcSizePtr, dstCapacity,
                                                        dictStart, (size_t)dictSize, &srcEnd);
    }
    if (decodedSize >= 0) *srcSizePtr = (int)(srcEnd - src);
    return decodedSize;
}


/*===== Streaming decompression =====*/

LZ4_streamDecode_t* LZ4_createStreamDecode(void)
{
    LZ4_STATIC_ASSERT(sizeof(LZ4_streamDecode_t) >= sizeof(LZ4_streamDecode_t_internal));
    return (LZ4_streamDecode_t*) ALLOC_AND_ZERO(sizeof(LZ4_streamDecode_t));
}

int LZ4_freeStreamDecode (LZ4_streamDecode_t* LZ4_stream)
{
    if (LZ4_stream == NULL) { return 0; }
    FREEMEM(LZ4_stream);
    return 0;
}

int LZ4_setStreamDecode (LZ4_streamDecode_t* LZ4_streamDecode, const char* dictionary, int dictSize)
{
    LZ4_streamDecode_t_internal* lz4sd = &LZ4_streamDecode->internal_donotuse;
    if (dictSize < 0) return 0;
    lz4sd->prefixSize = (size_t)dictSize;
    lz4sd->prefixEnd = (const BYTE*) dictionary;
    if (dictSize) {
        assert(dictionary != NULL);
        lz4sd->prefixEnd += dictSize;
    }
    lz4sd->externalDict = NULL;
    lz4sd->extDictSize  = 0;
    return 1;
}

int LZ4_decoderRingBufferSize(int maxBlockSize)
{
    /* The margin covers the widest write of the safe loop beyond a copy (16 bytes), minus 2 :
     * the decoder leaves its fast loop when history is closer than FASTLOOP_SAFE_DISTANCE,
     * which never happens with the current margin (64). The former one (14) remains valid. */
    LZ4_STATIC_ASSERT(LZ4_DECODER_RING_BUFFER_SIZE(0) - 65536 >= 16 - 2);
    if (maxBlockSize < 0) return 0;
    if (maxBlockSize > LZ4_MAX_INPUT_SIZE) return 0;
    if (maxBlockSize < 16) maxBlockSize = 16;
    return LZ4_DECODER_RING_BUFFER_SIZE(maxBlockSize);
}

/* how the next block relates to the history of a decoding stream */
typedef enum { LZ4_sd_first, LZ4_sd_contiguous, LZ4_sd_elsewhere } LZ4_sdCase_e;

/* a block which doesn't follow the prefix turns it into the external dictionary */
static LZ4_sdCase_e LZ4_streamDecode_case(LZ4_streamDecode_t_internal* lz4sd, const char* dest)
{
    if (lz4sd->prefixSize == 0) {
        assert(lz4sd->extDictSize == 0);
        return LZ4_sd_first;
    }
    if (lz4sd->prefixEnd == (const BYTE*)dest) return LZ4_sd_contiguous;
    lz4sd->extDictSize = lz4sd->prefixSize;
    lz4sd->externalDict = lz4sd->prefixEnd - lz4sd->extDictSize;
    return LZ4_sd_elsewhere;
}

/* decodedSize bytes were decoded at dest */
static void LZ4_streamDecode_update(LZ4_streamDecode_t_internal* lz4sd, LZ4_sdCase_e sdCase, const char* dest, int decodedSize)
{
    if (sdCase == LZ4_sd_contiguous) {
        lz4sd->prefixSize += (size_t)decodedSize;
        lz4sd->prefixEnd  += decodedSize;
    } else {
        lz4sd->prefixSize = (size_t)decodedSize;
        lz4sd->prefixEnd  = (const BYTE*)dest + decodedSize;
    }
}

LZ4_FORCE_O2
int LZ4_decompress_safe_continue (LZ4_streamDecode_t* LZ4_streamDecode, const char* source, char* dest, int compressedSize, int maxOutputSize)
{
    LZ4_streamDecode_t_internal* lz4sd = &LZ4_streamDecode->internal_donotuse;
    LZ4_sdCase_e const sdCase = LZ4_streamDecode_case(lz4sd, dest);
    int result;

    if (sdCase == LZ4_sd_first) {
        result = LZ4_decompress_safe(source, dest, compressedSize, maxOutputSize);
    } else if (sdCase == LZ4_sd_elsewhere) {
        result = LZ4_decompress_safe_forceExtDict(source, dest, compressedSize, maxOutputSize,
                                                  lz4sd->externalDict, lz4sd->extDictSize);
    } else if (lz4sd->prefixSize >= 64 KB - 1) {
        result = LZ4_decompress_safe_withPrefix64k(source, dest, compressedSize, maxOutputSize);
    } else if (lz4sd->extDictSize == 0) {
        result = LZ4_decompress_safe_withSmallPrefix(source, dest, compressedSize, maxOutputSize,
                                                     lz4sd->prefixSize);
    } else {
        result = LZ4_decompress_safe_doubleDict(source, dest, compressedSize, maxOutputSize,
                                                lz4sd->prefixSize, lz4sd->externalDict, lz4sd->extDictSize);
    }
    if (result > 0) LZ4_streamDecode_update(lz4sd, sdCase, dest, result);
    return result;
}

LZ4_FORCE_O2 int
LZ4_decompress_fast_continue (LZ4_streamDecode_t* LZ4_streamDecode,
                        const char* source, char* dest, int originalSize)
{
    LZ4_streamDecode_t_internal* const lz4sd =
        (assert(LZ4_streamDecode!=NULL), &LZ4_streamDecode->internal_donotuse);
    LZ4_sdCase_e const sdCase = LZ4_streamDecode_case(lz4sd, dest);
    int result;

    DEBUGLOG(5, "LZ4_decompress_fast_continue (toDecodeSize=%i)", originalSize);
    assert(originalSize >= 0);

    if (sdCase == LZ4_sd_first) {
        result = LZ4_decompress_fast(source, dest, originalSize);
    } else if (sdCase == LZ4_sd_elsewhere) {
        result = LZ4_decompress_fast_extDict(source, dest, originalSize,
                                             lz4sd->externalDict, lz4sd->extDictSize);
    } else {
        result = LZ4_decompress_unsafe_generic(
                        (const BYTE*)source, (BYTE*)dest, originalSize,
                        lz4sd->prefixSize,
                        lz4sd->externalDict, lz4sd->extDictSize);
    }
    if (result > 0) LZ4_streamDecode_update(lz4sd, sdCase, dest, originalSize);
    return result;
}


/* *_usingDict() : as the *_continue() functions, the history being given at each call */

int LZ4_decompress_safe_usingDict(const char* source, char* dest, int compressedSize, int maxOutputSize, const char* dictStart, int dictSize)
{
    if (dictSize < 0) return -1;
    if (dictSize==0)
        return LZ4_decompress_safe(source, dest, compressedSize, maxOutputSize);
    if (dictStart+dictSize == dest) {
        if (dictSize >= 64 KB - 1)
            return LZ4_decompress_safe_withPrefix64k(source, dest, compressedSize, maxOutputSize);
        return LZ4_decompress_safe_withSmallPrefix(source, dest, compressedSize, maxOutputSize, (size_t)dictSize);
    }
    return LZ4_decompress_safe_forceExtDict(source, dest, compressedSize, maxOutputSize, dictStart, (size_t)dictSize);
}

int LZ4_decompress_safe_partial_usingDict(const char* source, char* dest, int compressedSize, int targetOutputSize, int dstCapacity, const char* dictStart, int dictSize)
{
    if (dictSize < 0) return -1;
    if (dictSize==0)
        return LZ4_decompress_safe_partial(source, dest, compressedSize, targetOutputSize, dstCapacity);
    if (dictStart+dictSize == dest) {
        if (dictSize >= 64 KB - 1)
            return LZ4_decompress_safe_partial_withPrefix64k(source, dest, compressedSize, targetOutputSize, dstCapacity);
        return LZ4_decompress_safe_partial_withSmallPrefix(source, dest, compressedSize, targetOutputSize, dstCapacity, (size_t)dictSize);
    }
    return LZ4_decompress_safe_partial_forceExtDict(source, dest, compressedSize, targetOutputSize, dstCapacity, dictStart, (size_t)dictSize);
}

int LZ4_decompress_fast_usingDict(const char* source, char* dest, int originalSize, const char* dictStart, int dictSize)
{
    if (dictSize < 0) return -1;
    if (dictSize==0 || dictStart+dictSize == dest)
        return LZ4_decompress_unsafe_generic(
                        (const BYTE*)source, (BYTE*)dest, originalSize,
                        (size_t)dictSize, NULL, 0);
    return LZ4_decompress_fast_extDict(source, dest, originalSize, dictStart, (size_t)dictSize);
}


/*=*************************************************
*  Obsolete Functions
***************************************************/

int LZ4_compress_limitedOutput(const char* source, char* dest, int inputSize, int maxOutputSize)
{
    return LZ4_compress_default(source, dest, inputSize, maxOutputSize);
}
int LZ4_compress(const char* src, char* dest, int srcSize)
{
    return LZ4_compress_default(src, dest, srcSize, LZ4_compressBound(srcSize));
}
int LZ4_compress_limitedOutput_withState (void* state, const char* src, char* dst, int srcSize, int dstSize)
{
    return LZ4_compress_fast_extState(state, src, dst, srcSize, dstSize, 1);
}
int LZ4_compress_withState (void* state, const char* src, char* dst, int srcSize)
{
    return LZ4_compress_fast_extState(state, src, dst, srcSize, LZ4_compressBound(srcSize), 1);
}
int LZ4_compress_limitedOutput_continue (LZ4_stream_t* LZ4_stream, const char* src, char* dst, int srcSize, int dstCapacity)
{
    return LZ4_compress_fast_continue(LZ4_stream, src, dst, srcSize, dstCapacity, 1);
}
int LZ4_compress_continue (LZ4_stream_t* LZ4_stream, const char* source, char* dest, int inputSize)
{
    return LZ4_compress_fast_continue(LZ4_stream, source, dest, inputSize, LZ4_compressBound(inputSize), 1);
}

int LZ4_uncompress (const char* source, char* dest, int outputSize)
{
    return LZ4_decompress_fast(source, dest, outputSize);
}
int LZ4_uncompress_unknownOutputSize (const char* source, char* dest, int isize, int maxOutputSize)
{
    return LZ4_decompress_safe(source, dest, isize, maxOutputSize);
}

int LZ4_sizeofStreamState(void) { return (int)sizeof(LZ4_stream_t); }

int LZ4_resetStreamState(void* state, char* inputBuffer)
{
    (void)inputBuffer;
    LZ4_resetStream((LZ4_stream_t*)state);
    return 0;
}

void* LZ4_create (char* inputBuffer)
{
    (void)inputBuffer;
    return LZ4_createStream();
}

char* LZ4_slideInputBuffer (void* state)
{
    /* through uptrval : no warning about the const qualifier */
    return (char *)(uptrval)((LZ4_stream_t*)state)->internal_donotuse.dictionary;
}

#endif   /* LZ4_COMMONDEFS_ONLY */
