/*
    LZ4 HC - High Compression Mode of LZ4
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
       - LZ4 source repository : https://github.com/lz4/lz4
       - LZ4 public forum : https://groups.google.com/forum/#!forum/lz4c
*/

/* LZ4HC_HEAPMODE : where LZ4_compress_HC() and levels >= 10 get their workspace :
 * heap (1), or stack (0), which is the default when there is no allocator. */
#ifndef LZ4HC_HEAPMODE
#  if defined(LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION) && !defined(LZ4_USER_MEMORY_FUNCTIONS)
#    define LZ4HC_HEAPMODE 0
#  else
#    define LZ4HC_HEAPMODE 1
#  endif
#endif

#ifndef LZ4_DISABLE_DEPRECATE_WARNINGS
#  define LZ4_DISABLE_DEPRECATE_WARNINGS
#endif
#define LZ4_HC_STATIC_LINKING_ONLY
#include "lz4hc.h"

/* Nothing below uses the common definitions of lz4.c, hence the ignored warnings.
 * Every name of this file is prefixed LZ4HC_ : in the amalgamated build,
 * it shares its translation unit with lz4.c and lz4frame.c. */
#ifndef LZ4_SRC_INCLUDED
#  if defined(__GNUC__)
#    pragma GCC diagnostic ignored "-Wunused-function"
#    pragma GCC diagnostic ignored "-Wunused-variable"
#  endif
#  if defined(__clang__)
#    pragma clang diagnostic ignored "-Wunused-function"
#    pragma clang diagnostic ignored "-Wunused-variable"
#  endif
#  define LZ4_COMMONDEFS_ONLY
#  include "lz4.c"
#endif

#if defined(_MSC_VER) && (_MSC_VER >= 1400)
#  include <intrin.h>
#  pragma warning(disable : 4127)   /* conditional expression is constant */
#endif
#if defined(_MSC_VER) && defined(_WIN32_WCE)
#  undef  LZ4_FORCE_SW_BITCOUNT
#  define LZ4_FORCE_SW_BITCOUNT
#endif

#if defined(_MSC_VER) && !defined(__clang__)
#  define LZ4HC_INLINE static __forceinline
#elif defined(__PPC64__) && defined(__LITTLE_ENDIAN__) && defined(__GNUC__) && !defined(__clang__)
#  define LZ4HC_INLINE static __inline __attribute__((optimize("O2"),always_inline))
#elif defined(__cplusplus) || (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L)
#  if defined(__GNUC__) || defined(__clang__)
#    define LZ4HC_INLINE static inline __attribute__((always_inline))
#  else
#    define LZ4HC_INLINE static inline
#  endif
#else
#  define LZ4HC_INLINE static
#endif

#if defined(LZ4_DEBUG) && (LZ4_DEBUG>=1)
#  include <assert.h>
#  define LZ4HC_assert(c) assert(c)
#else
#  define LZ4HC_assert(c) ((void)0)
#endif

/* LZ4HC_TRACE(level, (stderr, format, ...)) */
#if defined(LZ4_DEBUG) && (LZ4_DEBUG>=2)
#  include <stdio.h>
#  define LZ4HC_TRACE(l, args) {                           \
        if ((l) <= LZ4_DEBUG) {                            \
            fprintf(stderr, __FILE__ " %i: ", __LINE__);   \
            fprintf args;                                  \
            fprintf(stderr, " \n");                        \
    }   }
#else
#  define LZ4HC_TRACE(l, args) {}
#endif

#if defined(LZ4_USER_MEMORY_FUNCTIONS)
void* LZ4_malloc(size_t s);
void* LZ4_calloc(size_t n, size_t s);
void  LZ4_free(void* p);
#  define LZ4HC_ALLOC(s)          LZ4_malloc(s)
#  define LZ4HC_ALLOC_AND_ZERO(s) LZ4_calloc(1,s)
#  define LZ4HC_FREE(p)           LZ4_free(p)
#elif defined(LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION)
#  define LZ4HC_ALLOC(s)          NULL
#  define LZ4HC_ALLOC_AND_ZERO(s) NULL
#  define LZ4HC_FREE(p)           ((void)(p))
#else
#  include <stdlib.h>
#  define LZ4HC_ALLOC(s)          malloc(s)
#  define LZ4HC_ALLOC_AND_ZERO(s) calloc(1,s)
#  define LZ4HC_FREE(p)           free(p)
#endif

#if !defined(LZ4_FREESTANDING) || !LZ4_FREESTANDING
#  include <string.h>
#endif
#if defined(LZ4_memset)
#  define LZ4HC_memset LZ4_memset
#else
#  define LZ4HC_memset memset
#endif
#if defined(LZ4_memcpy)
#  define LZ4HC_memcpy LZ4_memcpy
#elif defined(__GNUC__) && (__GNUC__ >= 4)
#  define LZ4HC_memcpy __builtin_memcpy
#else
#  define LZ4HC_memcpy memcpy
#endif
#if defined(LZ4_memmove)
#  define LZ4HC_memmove LZ4_memmove
#elif defined(__GNUC__) && (__GNUC__ >= 4)
#  define LZ4HC_memmove __builtin_memmove
#else
#  define LZ4HC_memmove memmove
#endif

#include <stddef.h>
#if defined(__cplusplus) || (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L)
#  include <stdint.h>
typedef uint64_t LZ4HC_u64;
#else
typedef unsigned long long LZ4HC_u64;
#endif
#if defined(__x86_64__)
typedef LZ4HC_u64 LZ4HC_reg;   /* 64 bits in x32 mode too */
#else
typedef size_t LZ4HC_reg;
#endif

#define LZ4HC_MIN(a,b) ((a) < (b) ? (a) : (b))
#define LZ4HC_MAX(a,b) ((a) > (b) ? (a) : (b))

/* block format */
#define LZ4HC_MINMATCH     4
#define LZ4HC_LASTLITERALS 5
#define LZ4HC_MFLIMIT      12
#define LZ4HC_MINLENGTH    (LZ4HC_MFLIMIT + 1)   /* smaller inputs are stored as literals */
#define LZ4HC_NIBBLE_MAX   15                    /* a length field of the token; lengths from there on take extra bytes */

#define LZ4HC_64KB LZ4HC_MAXD
#define LZ4HC_1GB  (1U << 30)

typedef enum { LZ4HC_notLimited = 0, LZ4HC_limitedOutput, LZ4HC_fillOutput } LZ4HC_limit_e;


/*===   Unaligned memory access   ===*/
#if defined(LZ4_FORCE_MEMORY_ACCESS)
#  define LZ4HC_MEMORY_ACCESS LZ4_FORCE_MEMORY_ACCESS
#elif defined(__GNUC__) && \
  ( defined(__ARM_ARCH_6__) || defined(__ARM_ARCH_6J__) || defined(__ARM_ARCH_6K__) \
  || defined(__ARM_ARCH_6Z__) || defined(__ARM_ARCH_6ZK__) || defined(__ARM_ARCH_6T2__) \
  || (defined(__riscv) && defined(__riscv_zicclsm)) )
#  define LZ4HC_MEMORY_ACCESS 2
#elif (defined(__INTEL_COMPILER) && !defined(_WIN32)) || defined(__GNUC__) || defined(_MSC_VER)
#  define LZ4HC_MEMORY_ACCESS 1
#else
#  define LZ4HC_MEMORY_ACCESS 0
#endif

#if LZ4HC_MEMORY_ACCESS == 2   /* direct access */
#  define LZ4HC_READER(name, type) \
    static type name(const void* p) { return *(const type*)p; }
#elif LZ4HC_MEMORY_ACCESS == 1   /* packed structure */
#  if defined(__GNUC__) || defined(__INTEL_COMPILER)
#    define LZ4HC_PACKED(decl) decl __attribute__((__packed__))
#  elif defined(_MSC_VER)
#    define LZ4HC_PACKED(decl) __pragma(pack(push, 1)) decl __pragma(pack(pop))
#  endif
#  define LZ4HC_READER(name, type) \
    LZ4HC_PACKED(typedef struct { type v; }) name##_t; \
    static type name(const void* p) { return ((const name##_t*)p)->v; }
#else
#  define LZ4HC_READER(name, type) \
    static type name(const void* p) { type v; LZ4HC_memcpy(&v, p, sizeof(v)); return v; }
#endif
LZ4HC_READER(LZ4HC_read16, LZ4_u16)
LZ4HC_READER(LZ4HC_read32, LZ4_u32)
LZ4HC_READER(LZ4HC_read64, LZ4HC_u64)
LZ4HC_READER(LZ4HC_readArch, LZ4HC_reg)

static unsigned LZ4HC_isLittleEndian(void)
{
    const union { LZ4_u32 u; LZ4_byte c[4]; } one = { 1 };
    return one.c[0];
}

static LZ4HC_u64 LZ4HC_readLE64(const void* ptr)
{
    if (LZ4HC_isLittleEndian()) {
        return LZ4HC_read64(ptr);
    } else {
        const LZ4_byte* const p = (const LZ4_byte*)ptr;
        LZ4HC_u64 v = 0;
        int i;
        for (i = 7; i >= 0; i--) v = (v << 8) | p[i];
        return v;
    }
}


/*===   Match length   ===*/
#if (defined(__clang__) || (defined(__GNUC__) && ((__GNUC__ > 3) || ((__GNUC__ == 3) && (__GNUC_MINOR__ >= 4))))) \
    && !defined(__TINYC__) && !defined(LZ4_FORCE_SW_BITCOUNT)
#  define LZ4HC_BITCOUNT_BUILTIN 1
#elif defined(_MSC_VER) && (_MSC_VER >= 1400) && !defined(LZ4_FORCE_SW_BITCOUNT)
#  define LZ4HC_BITCOUNT_BUILTIN 2
#else
#  define LZ4HC_BITCOUNT_BUILTIN 0
#endif

/* nb of zero bytes below the lowest non-zero byte; v != 0 */
static unsigned LZ4HC_lowZeroBytes(LZ4HC_reg v)
{
#if LZ4HC_BITCOUNT_BUILTIN == 1
    return (unsigned)((sizeof(v) == 8) ? __builtin_ctzll(v) : __builtin_ctz((unsigned)v)) >> 3;
#elif LZ4HC_BITCOUNT_BUILTIN == 2
    unsigned long r;
#  if defined(_WIN64)
    _BitScanForward64(&r, v);
#  else
    _BitScanForward(&r, (unsigned long)v);
#  endif
    return (unsigned)r >> 3;
#else
    unsigned n = 0;
    while (!(v & 0xFF)) { v >>= 8; n++; }
    return n;
#endif
}

/* nb of zero bytes above the highest non-zero byte; v != 0 */
static unsigned LZ4HC_highZeroBytes(LZ4HC_reg v)
{
#if LZ4HC_BITCOUNT_BUILTIN == 1
    return (unsigned)((sizeof(v) == 8) ? __builtin_clzll(v) : __builtin_clz((unsigned)v)) >> 3;
#elif LZ4HC_BITCOUNT_BUILTIN == 2
    unsigned long r;
#  if defined(_WIN64)
    _BitScanReverse64(&r, v);
#  else
    _BitScanReverse(&r, (unsigned long)v);
#  endif
    return (unsigned)(sizeof(v) * 8 - 1 - r) >> 3;
#else
    unsigned n = 0;
    while (!(v >> (sizeof(v) * 8 - 8))) { v <<= 8; n++; }
    return n;
#endif
}

/* nb of bytes in common, from p (up to pEnd) and from match */
LZ4HC_INLINE unsigned LZ4HC_count(const LZ4_byte* p, const LZ4_byte* match, const LZ4_byte* pEnd)
{
    const LZ4_byte* const start = p;
    while (pEnd - p >= (ptrdiff_t)sizeof(LZ4HC_reg)) {
        LZ4HC_reg const diff = LZ4HC_readArch(match) ^ LZ4HC_readArch(p);
        if (diff)
            return (unsigned)(p - start) + (LZ4HC_isLittleEndian() ? LZ4HC_lowZeroBytes(diff) : LZ4HC_highZeroBytes(diff));
        p += sizeof(LZ4HC_reg); match += sizeof(LZ4HC_reg);
    }
    while ((p < pEnd) && (*match == *p)) { p++; match++; }
    return (unsigned)(p - start);
}

/* nb of bytes in common before ip and before match, down to iMin and mMin */
LZ4HC_INLINE int LZ4HC_countBack(const LZ4_byte* ip, const LZ4_byte* match,
                                 const LZ4_byte* iMin, const LZ4_byte* mMin)
{
    int const max = (int)LZ4HC_MIN(ip - iMin, match - mMin);
    int n = 0;
    LZ4HC_assert(max >= 0);
    while (max - n >= 4) {
        LZ4_u32 const diff = LZ4HC_read32(ip - n - 4) ^ LZ4HC_read32(match - n - 4);
        if (diff)
            return n + (int)(LZ4HC_isLittleEndian() ?
                             LZ4HC_highZeroBytes(diff) - (unsigned)(sizeof(LZ4HC_reg) - 4) : LZ4HC_lowZeroBytes(diff));
        n += 4;
    }
    while ((n < max) && (ip[-n-1] == match[-n-1])) n++;
    return n;
}


/*===   Levels   ===*/
typedef enum { LZ4HC_mid, LZ4HC_chain, LZ4HC_optimal } LZ4HC_strat_e;
typedef struct {
    LZ4HC_strat_e strat;
    int nbSearches;
    int targetLength;    /* optimal : a longer match is encoded at once */
    int nbSearchesSeq;   /* optimal with favorDecSpeed : budget at positions only worth searching to save a sequence */
    int dictCopyMin;     /* attached dictionary : from this input size, its tables are copied rather than referenced */
} LZ4HC_params_t;

#define LZ4HC_OPT_NUM (1<<12)

static LZ4HC_params_t LZ4HC_getParams(int cLevel)
{
    static const LZ4HC_params_t table[LZ4HC_CLEVEL_MAX+1] = {
        { LZ4HC_mid,         2,  16,  0, 4096 },   /* 0 and 1 : same as 2 */
        { LZ4HC_mid,         2,  16,  0, 4096 },
        { LZ4HC_mid,         2,  16,  0, 4096 },
        { LZ4HC_chain,       4,  16,  0, 4096 },
        { LZ4HC_chain,       8,  16,  0, 4096 },
        { LZ4HC_chain,      16,  16,  0, 4096 },
        { LZ4HC_chain,      32,  16,  0, 4096 },
        { LZ4HC_chain,      64,  16,  0, 4096 },
        { LZ4HC_chain,     128,  16,  0, 4096 },
        { LZ4HC_chain,     256,  16,  0, 4096 },
        { LZ4HC_optimal,    96,  64,  1, 4096 },
        { LZ4HC_optimal,   512, 128,  2, 2048 },
        { LZ4HC_optimal, 16384, LZ4HC_OPT_NUM, 64, 1024 }
    };
    if (cLevel < 1) cLevel = LZ4HC_CLEVEL_DEFAULT;
    return table[LZ4HC_MIN(cLevel, LZ4HC_CLEVEL_MAX)];
}

static int LZ4HC_isMid(const LZ4HC_CCtx_internal* ctx)
{
    return LZ4HC_getParams(ctx->compressionLevel).strat == LZ4HC_mid;
}


/*===   Tables   ===
 * A position is known by its index : dictLimit + (ptr - prefixStart) within the prefix,
 * lowLimit + (ptr - dictStart) within the external dictionary.
 * Levels >= 3 : hashTable gives the last position of a hash of 4 bytes,
 *               chainTable[(U16)index] the distance to the previous position of same hash.
 * Level 2 : hashTable is split into 2 tables, for hashes of 4 bytes, then of 7 bytes. */
#define LZ4HC_HASHSIZE 4
#define LZ4HC_CHAIN(table, index) table[(LZ4_u16)(index)]

#define LZ4HC_MID_HASHSIZE 8
#define LZ4HC_MID_HASHLOG (LZ4HC_HASH_LOG-1)
#define LZ4HC_MID_TABLESIZE (1 << LZ4HC_MID_HASHLOG)

static LZ4_u32 LZ4HC_hash4(const void* p)
{
    return (LZ4HC_read32(p) * 2654435761U) >> (32 - LZ4HC_HASH_LOG);
}
static LZ4_u32 LZ4HC_midHash4(const void* p)
{
    return (LZ4HC_read32(p) * 2654435761U) >> (32 - LZ4HC_MID_HASHLOG);
}
static LZ4_u32 LZ4HC_midHash8(const void* p)
{
    return (LZ4_u32)(((LZ4HC_readLE64(p) << 8) * 58295818150454627ULL) >> (64 - LZ4HC_MID_HASHLOG));
}

/* starts a new history at @start, keeping the tables : their indexes become out of reach */
static void LZ4HC_startAt(LZ4HC_CCtx_internal* ctx, const LZ4_byte* start)
{
    size_t startIdx = (size_t)(ctx->end - ctx->prefixStart) + ctx->dictLimit;
    if (startIdx > LZ4HC_1GB) {
        LZ4HC_memset(ctx->hashTable, 0, sizeof(ctx->hashTable));
        LZ4HC_memset(ctx->chainTable, 0xFF, sizeof(ctx->chainTable));
        startIdx = 0;
    }
    startIdx += LZ4HC_64KB;
    ctx->nextToUpdate = (LZ4_u32)startIdx;
    ctx->dictLimit = (LZ4_u32)startIdx;
    ctx->lowLimit = (LZ4_u32)startIdx;
    ctx->prefixStart = start;
    ctx->end = start;
    ctx->dictStart = start;
}

/* inserts the positions of the prefix not yet inserted, up to ip (excluded) */
LZ4HC_INLINE void LZ4HC_insert(LZ4HC_CCtx_internal* ctx, const LZ4_byte* ip)
{
    const LZ4_byte* const prefix = ctx->prefixStart;
    LZ4_u32 const prefixIdx = ctx->dictLimit;
    LZ4_u32 const target = prefixIdx + (LZ4_u32)(ip - prefix);
    LZ4_u32 idx;
    LZ4HC_assert(ip >= prefix);
    for (idx = ctx->nextToUpdate; idx < target; idx++) {
        LZ4_u32* const slot = ctx->hashTable + LZ4HC_hash4(prefix + (idx - prefixIdx));
        LZ4_u32 const delta = idx - *slot;
        LZ4HC_CHAIN(ctx->chainTable, idx) = (LZ4_u16)LZ4HC_MIN(delta, LZ4_DISTANCE_MAX);
        *slot = idx;
    }
    ctx->nextToUpdate = target;   /* also when target is lower */
}

/* Fills the tables of level 2 with a dictionary, which is the whole prefix */
static void LZ4HC_midFill(LZ4HC_CCtx_internal* ctx, const LZ4_byte* dict, size_t size)
{
    LZ4_u32* const hash4Table = ctx->hashTable;
    LZ4_u32* const hash8Table = hash4Table + LZ4HC_MID_TABLESIZE;
    LZ4_u32 const prefixIdx = ctx->dictLimit;
    LZ4_u32 const target = prefixIdx + (LZ4_u32)size - LZ4HC_MID_HASHSIZE;
    LZ4_u32 idx;
    if (size <= LZ4HC_MID_HASHSIZE) return;
    for (idx = ctx->nextToUpdate; idx < target; idx += 3) {
        hash4Table[LZ4HC_midHash4(dict + (idx - prefixIdx))] = idx;
        hash8Table[LZ4HC_midHash8(dict + (idx + 1 - prefixIdx))] = idx + 1;
    }
    /* every position of the last 32 KB, for long matches */
    idx = (size > 32768 + LZ4HC_MID_HASHSIZE) ? target - 32768 : ctx->nextToUpdate;
    for (; idx < target; idx++)
        hash8Table[LZ4HC_midHash8(dict + (idx - prefixIdx))] = idx;
    ctx->nextToUpdate = target;
}

/* fillOutput : compression stopped at @start, though the tables already reference positions up to @end (excluded).
 * The next block compresses them, and must not find them as matches : removes them from hashTable. */
static void LZ4HC_dropPositions(LZ4HC_CCtx_internal* ctx, const LZ4_byte* start, const LZ4_byte* end, int isMid)
{
    LZ4_u32* const hashTable = ctx->hashTable;
    LZ4_u32 idx = ctx->dictLimit + (LZ4_u32)(start - ctx->prefixStart);
    if (end - start > LZ4HC_HASHTABLESIZE) {   /* scanning the table is shorter */
        LZ4_u32 const firstIdx = idx;
        int i;
        for (i = 0; i < LZ4HC_HASHTABLESIZE; i++)
            hashTable[i] = (hashTable[i] >= firstIdx) ? 0 : hashTable[i];
        return;
    }
    for (; start < end; start++, idx++) {
        LZ4_u32* const slot = hashTable + (isMid ? LZ4HC_midHash4(start) : LZ4HC_hash4(start));
        if (*slot == idx) *slot = 0;
        if (isMid) {
            LZ4_u32* const slot8 = hashTable + LZ4HC_MID_TABLESIZE + LZ4HC_midHash8(start);
            if (*slot8 == idx) *slot8 = 0;
        }
    }
}

/* The prefix becomes the external dictionary (the previous one is lost), and a new prefix starts at @newBlock */
static void LZ4HC_setExternalDict(LZ4HC_CCtx_internal* ctx, const LZ4_byte* newBlock)
{
    LZ4_u32 const endIdx = ctx->dictLimit + (LZ4_u32)(ctx->end - ctx->prefixStart);
    if (!LZ4HC_isMid(ctx)) {
        LZ4_u32 idx;
        if (ctx->end >= ctx->prefixStart + LZ4HC_HASHSIZE)
            LZ4HC_insert(ctx, ctx->end - 3);
        /* the last positions can't be inserted : they must not keep chains of a previous history */
        for (idx = ctx->nextToUpdate; idx < endIdx; idx++)
            LZ4HC_CHAIN(ctx->chainTable, idx) = 0;
    }
    ctx->lowLimit = ctx->dictLimit;
    ctx->dictStart = ctx->prefixStart;
    ctx->dictLimit = endIdx;
    ctx->prefixStart = newBlock;
    ctx->end = newBlock;
    ctx->nextToUpdate = endIdx;
    ctx->dictCtx = NULL;   /* no external dictionary and attached dictionary at the same time */
}


/*===   Output   ===*/
typedef struct {
    const LZ4_byte* anchor;   /* input is encoded up to there */
    LZ4_byte* op;
    LZ4_byte* oend;           /* end of dst; fillOutput : minus LASTLITERALS, kept for the last literals */
} LZ4HC_writer_t;

static LZ4HC_writer_t LZ4HC_writer(const char* src, char* dst, int dstCapacity, LZ4HC_limit_e limit)
{
    LZ4HC_writer_t w;
    w.anchor = (const LZ4_byte*)src;
    w.op = (LZ4_byte*)dst;
    w.oend = w.op + dstCapacity - ((limit == LZ4HC_fillOutput) ? LZ4HC_LASTLITERALS : 0);
    return w;
}

/* writes a token holding @litLength, and its extra bytes; @return : next position in dst */
LZ4HC_INLINE LZ4_byte* LZ4HC_putLiteralLength(LZ4_byte* op, size_t litLength)
{
    LZ4_byte* const token = op++;
    if (litLength < LZ4HC_NIBBLE_MAX) {
        *token = (LZ4_byte)(litLength << 4);
    } else {
        *token = LZ4HC_NIBBLE_MAX << 4;
        for (litLength -= LZ4HC_NIBBLE_MAX; litLength >= 255; litLength -= 255) *op++ = 255;
        *op++ = (LZ4_byte)litLength;
    }
    return op;
}

/* Writes the literals from w->anchor to *ipPtr, then the match starting there, and moves *ipPtr after it.
 * @return : 0 if ok, 1 if it doesn't fit into dst : nothing is changed then */
LZ4HC_INLINE int LZ4HC_putSequence(LZ4HC_writer_t* w, const LZ4_byte** ipPtr,
                                   int matchLength, int offset, LZ4HC_limit_e limit)
{
    const LZ4_byte* const ip = *ipPtr;
    LZ4_byte* const token = w->op;
    LZ4_byte* op;
    size_t const litLength = (size_t)(ip - w->anchor);
    size_t mlCode = (size_t)matchLength - LZ4HC_MINMATCH;
    LZ4HC_assert(matchLength >= LZ4HC_MINMATCH);
    LZ4HC_assert((offset > 0) && (offset <= LZ4_DISTANCE_MAX));

    /* sizes are compared, since op + size could exceed the address space;
     * signed, since oend precedes op when a fillOutput dst is too small for any sequence */
    if (limit && (w->oend - (token + 1) < (ptrdiff_t)(litLength / 255 + litLength + (2 + 1 + LZ4HC_LASTLITERALS))))
        return 1;
    op = LZ4HC_putLiteralLength(token, litLength);
    {   const LZ4_byte* s = w->anchor;
        LZ4_byte* const litEnd = op + litLength;
        do { LZ4HC_memcpy(op, s, 8); op += 8; s += 8; } while (op < litEnd);   /* may write 7 bytes too many */
        op = litEnd;
    }
    op[0] = (LZ4_byte)offset;
    op[1] = (LZ4_byte)(offset >> 8);
    op += 2;

    if (limit && (w->oend - op < (ptrdiff_t)(mlCode / 255 + (1 + LZ4HC_LASTLITERALS))))
        return 1;
    if (mlCode < LZ4HC_NIBBLE_MAX) {
        *token = (LZ4_byte)(*token + mlCode);
    } else {
        *token = (LZ4_byte)(*token + LZ4HC_NIBBLE_MAX);
        for (mlCode -= LZ4HC_NIBBLE_MAX; mlCode >= 255; mlCode -= 255) *op++ = 255;
        *op++ = (LZ4_byte)mlCode;
    }

    w->op = op;
    w->anchor = *ipPtr = ip + matchLength;
    return 0;
}

/* fillOutput, when a sequence doesn't fit into dst : writes it anyway if its literals fit, with a shorter match
 * if need be, provided that it leaves enough room for the last literals. */
static void LZ4HC_putLastSequence(LZ4HC_writer_t* w, const LZ4_byte* ip, int matchLength, int offset)
{
    size_t const litLength = (size_t)(ip - w->anchor);
    size_t const litCost = 1 + (litLength + 255 - LZ4HC_NIBBLE_MAX) / 255 + litLength;
    LZ4_byte* const maxLitPos = w->oend - 3;   /* token and offset */
    if ((w->op <= maxLitPos) && (litCost <= (size_t)(maxLitPos - w->op))) {
        size_t const maxMatchLength = LZ4HC_MINMATCH + (LZ4HC_NIBBLE_MAX - 1)
                                    + (size_t)(maxLitPos - (w->op + litCost)) * 255;
        if ((size_t)matchLength > maxMatchLength) matchLength = (int)maxMatchLength;
        if ((w->oend + LZ4HC_LASTLITERALS) - (w->op + litCost + 2) - 1 + matchLength >= LZ4HC_MFLIMIT)
            LZ4HC_putSequence(w, &ip, matchLength, offset, LZ4HC_notLimited);
    }
}

/* Ends the block with the literals from w->anchor to iend; fillOutput : as many of them as fit into dst.
 * @return : size of the block, with *srcSizePtr the size of the input it encodes, or 0 if dst is too small */
static int LZ4HC_putLastLiterals(LZ4HC_writer_t* w, const char* src, char* dst, const LZ4_byte* iend,
                                 int* srcSizePtr, LZ4HC_limit_e limit)
{
    LZ4_byte* const dstEnd = w->oend + ((limit == LZ4HC_fillOutput) ? LZ4HC_LASTLITERALS : 0);
    size_t runSize = (size_t)(iend - w->anchor);
    LZ4HC_assert(!limit || w->op <= dstEnd);
    if (limit && ((size_t)(dstEnd - w->op) < 1 + (runSize + 255 - LZ4HC_NIBBLE_MAX) / 255 + runSize)) {
        if (limit == LZ4HC_limitedOutput) return 0;
        runSize = (size_t)(dstEnd - w->op) - 1;
        runSize -= (runSize + 256 - LZ4HC_NIBBLE_MAX) / 256;
    }
    w->op = LZ4HC_putLiteralLength(w->op, runSize);
    LZ4HC_memcpy(w->op, w->anchor, runSize);
    w->op += runSize;
    w->anchor += runSize;
    *srcSizePtr = (int)((const char*)w->anchor - src);
    return (int)((char*)w->op - dst);
}


/*===   Search in an attached dictionary   ===*/
typedef struct {
    int len;
    int off;
    int back;   /* nb of bytes of the match which precede the searched position */
} LZ4HC_match_t;

/* Follows the chains of @dictCtx (levels >= 3), whose content ends at index @dictEndIdx of the searching context.
 * Updates @best with a longer match, if any. */
static void LZ4HC_searchDictCtx(const LZ4HC_CCtx_internal* dictCtx,
                                const LZ4_byte* ip, LZ4_u32 ipIdx, LZ4_u32 dictEndIdx,
                                const LZ4_byte* iLow, const LZ4_byte* iHigh,
                                int nbAttempts, LZ4HC_match_t* best)
{
    size_t const dEndIdx = (size_t)(dictCtx->end - dictCtx->prefixStart) + dictCtx->dictLimit;
    LZ4_u32 dIdx = dictCtx->hashTable[LZ4HC_hash4(ip)];   /* in dictCtx */
    LZ4_u32 matchIdx = dIdx + dictEndIdx - (LZ4_u32)dEndIdx;
    int const maxLength = (int)(iHigh - iLow);
    LZ4HC_assert(dEndIdx <= LZ4HC_1GB);
    while ((ipIdx - matchIdx <= LZ4_DISTANCE_MAX) && (best->len < maxLength) && nbAttempts--) {
        const LZ4_byte* const match = dictCtx->prefixStart + (dIdx - dictCtx->dictLimit);
        if (LZ4HC_read32(match) == LZ4HC_read32(ip)) {
            size_t const safeLen = LZ4HC_MIN(dEndIdx - dIdx, (size_t)(iHigh - ip));
            int const back = (ip > iLow) ? LZ4HC_countBack(ip, match, iLow, dictCtx->prefixStart) : 0;
            int const ml = LZ4HC_MINMATCH + back
                         + (int)LZ4HC_count(ip + LZ4HC_MINMATCH, match + LZ4HC_MINMATCH, ip + safeLen);
            if (ml > best->len) {
                best->len = ml;
                best->off = (int)(ipIdx - matchIdx);
                best->back = back;
        }   }
        {   LZ4_u32 const next = LZ4HC_CHAIN(dictCtx->chainTable, dIdx);
            dIdx -= next;
            matchIdx -= next;
    }   }
}

/* Same, in the tables of level 2 : @return the first match found, long hash first, or a length of 0 */
static LZ4HC_match_t LZ4HC_midSearchDictCtx(const LZ4HC_CCtx_internal* dictCtx,
                                            const LZ4_byte* ip, LZ4_u32 ipIdx, LZ4_u32 dictEndIdx,
                                            const LZ4_byte* iHigh)
{
    size_t const dEndIdx = (size_t)(dictCtx->end - dictCtx->prefixStart) + dictCtx->dictLimit;
    LZ4HC_match_t md = { 0, 0, 0 };
    int isShort;
    LZ4HC_assert(dEndIdx <= LZ4HC_1GB);
    for (isShort = 0; isShort < 2; isShort++) {
        LZ4_u32 const dIdx = isShort ? dictCtx->hashTable[LZ4HC_midHash4(ip)]
                                     : dictCtx->hashTable[LZ4HC_MID_TABLESIZE + LZ4HC_midHash8(ip)];
        LZ4_u32 const matchIdx = dIdx + dictEndIdx - (LZ4_u32)dEndIdx;
        if (ipIdx - matchIdx <= LZ4_DISTANCE_MAX) {
            const LZ4_byte* const match = dictCtx->prefixStart + (dIdx - dictCtx->dictLimit);
            size_t const safeLen = LZ4HC_MIN(dEndIdx - dIdx, (size_t)(iHigh - ip));
            int const ml = (int)LZ4HC_count(ip, match, ip + safeLen);
            if (ml >= LZ4HC_MINMATCH) {
                md.len = ml;
                md.off = (int)(ipIdx - matchIdx);
                break;
    }   }   }
    return md;
}


/*===   Level 2   ===*/

/* length of the match between ip and the position of index @pos, 0 if it is out of reach */
LZ4HC_INLINE unsigned LZ4HC_midCount(const LZ4HC_CCtx_internal* ctx, const LZ4_byte* ip, LZ4_u32 ipIdx,
                                     LZ4_u32 pos, const LZ4_byte* matchlimit)
{
    if (ipIdx - pos > LZ4_DISTANCE_MAX) return 0;
    if (pos >= ctx->dictLimit)
        return LZ4HC_count(ip, ctx->prefixStart + (pos - ctx->dictLimit), matchlimit);
    if (pos >= ctx->lowLimit) {   /* stops at the end of the external dictionary */
        size_t const safeLen = LZ4HC_MIN(ctx->dictLimit - pos, (size_t)(matchlimit - ip));
        return LZ4HC_count(ip, ctx->dictStart + (pos - ctx->lowLimit), ip + safeLen);
    }
    return 0;
}

/* The 3 parsers share these preconditions : *srcSizePtr within [1, LZ4_MAX_INPUT_SIZE], dstCapacity >= 1.
 * They return the size of the block, 0 on failure, and set *srcSizePtr to the input size they encoded. */
static int LZ4HC_compressMid(LZ4HC_CCtx_internal* const ctx, const char* const src, char* const dst,
                             int* srcSizePtr, int const dstCapacity,
                             const LZ4HC_limit_e limit, const int useDictCtx)
{
    LZ4_u32* const hash4Table = ctx->hashTable;
    LZ4_u32* const hash8Table = hash4Table + LZ4HC_MID_TABLESIZE;
    const LZ4_byte* ip = (const LZ4_byte*)src;
    const LZ4_byte* const iend = ip + *srcSizePtr;
    const LZ4_byte* const prefix = ctx->prefixStart;
    LZ4_u32 const prefixIdx = ctx->dictLimit;
    LZ4_u32 const dictEndIdx = ctx->lowLimit;   /* of the attached dictionary */
    int const dictIsMid = useDictCtx && LZ4HC_isMid(ctx->dictCtx);
    const LZ4_byte* refEnd = ip;   /* fillOutput : the tables reference positions before MAX(refEnd, ip) */
    LZ4HC_writer_t w = LZ4HC_writer(src, dst, dstCapacity, limit);

    if (*srcSizePtr >= LZ4HC_MINLENGTH) {
        const LZ4_byte* const mflimit = iend - LZ4HC_MFLIMIT;
        const LZ4_byte* const matchlimit = iend - LZ4HC_LASTLITERALS;
        LZ4_u32 const hashLimitIdx = prefixIdx + (LZ4_u32)(iend - LZ4HC_MID_HASHSIZE - prefix);

        while (ip <= mflimit) {
            LZ4_u32 const ipIdx = prefixIdx + (LZ4_u32)(ip - prefix);
            LZ4_u32* slot = hash8Table + LZ4HC_midHash8(ip);
            LZ4_u32 pos = *slot;
            unsigned matchLength, distance;
            *slot = ipIdx;
            matchLength = LZ4HC_midCount(ctx, ip, ipIdx, pos, matchlimit);
            if (matchLength < LZ4HC_MINMATCH) {
                slot = hash4Table + LZ4HC_midHash4(ip);
                pos = *slot;
                *slot = ipIdx;
                matchLength = LZ4HC_midCount(ctx, ip, ipIdx, pos, matchlimit);
            }
            distance = ipIdx - pos;

            if (matchLength >= LZ4HC_MINMATCH) {
                if ((matchLength < 8) && (ip < mflimit)) {   /* short : a long match at ip+1 is preferred */
                    unsigned nextLength;
                    slot = hash8Table + LZ4HC_midHash8(ip + 1);
                    pos = *slot;
                    nextLength = LZ4HC_midCount(ctx, ip + 1, ipIdx + 1, pos, matchlimit);
                    if ((nextLength > matchLength) && (pos != ipIdx)) {
                        *slot = ipIdx + 1;
                        ip++;
                        matchLength = nextLength;
                        distance = ipIdx + 1 - pos;
                }   }
            } else {
                if (useDictCtx && (ipIdx - dictEndIdx < LZ4_DISTANCE_MAX - 8)) {
                    LZ4HC_match_t dMatch = { LZ4HC_MINMATCH - 1, 0, 0 };
                    if (dictIsMid)
                        dMatch = LZ4HC_midSearchDictCtx(ctx->dictCtx, ip, ipIdx, dictEndIdx, matchlimit);
                    else
                        LZ4HC_searchDictCtx(ctx->dictCtx, ip, ipIdx, dictEndIdx, ip, matchlimit, 2, &dMatch);
                    matchLength = (unsigned)dMatch.len;
                    distance = (unsigned)dMatch.off;
                }
                if (matchLength < LZ4HC_MINMATCH) {
                    ip += 1 + ((ip - w.anchor) >> 9);   /* faster over incompressible data */
                    continue;
            }   }

            /* extend backward, within the prefix */
            while ( (ip > w.anchor) && ((LZ4_u32)(ip - prefix) > distance)
                 && (ip[-1] == ip[-(int)distance - 1]) ) {
                ip--; matchLength++;
            }

            /* reference the beginning of the match */
            {   LZ4_u32 const startIdx = prefixIdx + (LZ4_u32)(ip - prefix);
                hash8Table[LZ4HC_midHash8(ip + 1)] = startIdx + 1;
                hash8Table[LZ4HC_midHash8(ip + 2)] = startIdx + 2;
                hash4Table[LZ4HC_midHash4(ip + 1)] = startIdx + 1;
            }

            if (LZ4HC_putSequence(&w, &ip, (int)matchLength, (int)distance, limit)) {
                if (limit != LZ4HC_fillOutput) return 0;
                refEnd = ip + matchLength;
                LZ4HC_putLastSequence(&w, ip, (int)matchLength, (int)distance);
                break;
            }

            /* reference the end of the match */
            {   LZ4_u32 const endIdx = prefixIdx + (LZ4_u32)(ip - prefix);
                if (endIdx - 2 < hashLimitIdx) {
                    if (ip - prefix > 5)
                        hash8Table[LZ4HC_midHash8(ip - 5)] = endIdx - 5;
                    hash8Table[LZ4HC_midHash8(ip - 3)] = endIdx - 3;
                    hash8Table[LZ4HC_midHash8(ip - 2)] = endIdx - 2;
                    hash4Table[LZ4HC_midHash4(ip - 2)] = endIdx - 2;
                    hash4Table[LZ4HC_midHash4(ip - 1)] = endIdx - 1;
            }   }
        }
    }

    if (refEnd < ip) refEnd = ip;
    {   int const cSize = LZ4HC_putLastLiterals(&w, src, dst, iend, srcSizePtr, limit);
        if (cSize && (w.anchor < refEnd))   /* fillOutput : the rest of input is left to the next block */
            LZ4HC_dropPositions(ctx, w.anchor, LZ4HC_MIN(refEnd, iend - LZ4HC_MID_HASHSIZE), 1);
        return cSize;
    }
}


/*===   Search in the chains (levels >= 3)   ===*/

/* nb of bytes, from ip up to iEnd, equal to the byte which @pattern repeats */
static unsigned LZ4HC_countPattern(const LZ4_byte* ip, const LZ4_byte* const iEnd, LZ4_u32 const pattern)
{
    const LZ4_byte* const start = ip;
    LZ4HC_reg wide = pattern;
    if (sizeof(wide) == 8) wide |= wide << (sizeof(wide) * 4);
    while (iEnd - ip >= (ptrdiff_t)sizeof(wide)) {
        LZ4HC_reg const diff = LZ4HC_readArch(ip) ^ wide;
        if (diff)
            return (unsigned)(ip - start) + (LZ4HC_isLittleEndian() ? LZ4HC_lowZeroBytes(diff) : LZ4HC_highZeroBytes(diff));
        ip += sizeof(wide);
    }
    while ((ip < iEnd) && (*ip == (LZ4_byte)pattern)) ip++;
    return (unsigned)(ip - start);
}

/* nb of bytes, before ip down to iLow, equal to the byte which @pattern repeats */
static unsigned LZ4HC_reverseCountPattern(const LZ4_byte* ip, const LZ4_byte* const iLow, LZ4_u32 const pattern)
{
    const LZ4_byte* const start = ip;
    while ((ip - iLow >= 4) && (LZ4HC_read32(ip - 4) == pattern)) ip -= 4;
    while ((ip > iLow) && (ip[-1] == (LZ4_byte)pattern)) ip--;
    return (unsigned)(start - ip);
}

/* A match can't start in the last 3 bytes of the external dictionary : reading 4 bytes there would overflow.
 * @return : 1 if matchIdx is not there */
static int LZ4HC_awayFromDictEnd(LZ4_u32 const dictLimit, LZ4_u32 const matchIdx)
{
    return (LZ4_u32)((dictLimit - 1) - matchIdx) >= 3;
}

/* Measures the run of the byte which @pattern repeats, around the position of index @candidateIdx,
 * across the boundary between external dictionary and prefix, but not below @lowestIdx.
 * @return : 0 if the run doesn't cover the 4 bytes at @candidateIdx,
 *           else 1, with *forwardPtr bytes from @candidateIdx (included) and *backPtr bytes before it */
LZ4HC_INLINE int LZ4HC_patternSegment(const LZ4HC_CCtx_internal* ctx, LZ4_u32 candidateIdx, LZ4_u32 pattern,
                                      const LZ4_byte* iHigh, LZ4_u32 lowestIdx,
                                      size_t* forwardPtr, size_t* backPtr)
{
    const LZ4_byte* const prefix = ctx->prefixStart;
    const LZ4_byte* const dictStart = ctx->dictStart;
    const LZ4_byte* const dictEnd = dictStart + (ctx->dictLimit - ctx->lowLimit);
    int const inDict = candidateIdx < ctx->dictLimit;
    const LZ4_byte* const match = inDict ? dictStart + (candidateIdx - ctx->lowLimit)
                                         : prefix + (candidateIdx - ctx->dictLimit);
    size_t forward, back;
    if (LZ4HC_read32(match) != pattern) return 0;

    forward = 4 + LZ4HC_countPattern(match + 4, inDict ? dictEnd : iHigh, pattern);
    if (inDict && (match + forward == dictEnd))
        forward += LZ4HC_countPattern(prefix, iHigh, pattern);

    back = LZ4HC_reverseCountPattern(match, inDict ? dictStart : prefix, pattern);
    if (!inDict && (match - back == prefix) && (ctx->lowLimit < ctx->dictLimit))
        back += LZ4HC_reverseCountPattern(dictEnd, dictStart, pattern);
    if (back > candidateIdx - lowestIdx) back = candidateIdx - lowestIdx;

    *forwardPtr = forward;
    *backPtr = back;
    return 1;
}

/* A match longer than the current one (at matchIdx, @length bytes) also matches at each of its positions.
 * Among them, looks (by sampling) for the one whose chain goes back the farthest.
 * @return : distance to the next candidate of that chain, 1 if there is none better,
 *           *chainPosPtr is then set to its position within the match */
LZ4HC_INLINE LZ4_u32 LZ4HC_sparsestChain(const LZ4_u16* chainTable, LZ4_u32 matchIdx, int length, LZ4_u32* chainPosPtr)
{
    int const kTrigger = 4;
    int const end = length - LZ4HC_MINMATCH + 1;
    LZ4_u32 farthest = 1;
    int accel = 1 << kTrigger;
    int pos = 0;
    while (pos < end) {
        LZ4_u32 const distance = LZ4HC_CHAIN(chainTable, matchIdx + (LZ4_u32)pos);
        int const step = accel++ >> kTrigger;
        if (distance > farthest) {
            farthest = distance;
            *chainPosPtr = (LZ4_u32)pos;
            accel = 1 << kTrigger;
        }
        pos += step;
    }
    return farthest;
}

/* Inserts the positions up to ip, then searches a match longer than @longest,
 * starting between iLow and ip (included), and ending at iHigh at most.
 * @return : that match, or { longest, 0, 0 } if there is none */
LZ4HC_INLINE LZ4HC_match_t
LZ4HC_findWiderMatch(LZ4HC_CCtx_internal* const ctx,
                     const LZ4_byte* const ip, const LZ4_byte* const iLow, const LZ4_byte* const iHigh,
                     int longest, int nbAttempts,
                     const int patternAnalysis, const int chainSwap,
                     const int useDictCtx, const int favorDecSpeed)
{
    LZ4_u16* const chainTable = ctx->chainTable;
    const LZ4_byte* const prefix = ctx->prefixStart;
    LZ4_u32 const prefixIdx = ctx->dictLimit;
    const LZ4_byte* const dictStart = ctx->dictStart;
    LZ4_u32 const dictIdx = ctx->lowLimit;
    LZ4_u32 const ipIdx = prefixIdx + (LZ4_u32)(ip - prefix);
    int const nearStart = (dictIdx + (LZ4_DISTANCE_MAX + 1) > ipIdx);
    LZ4_u32 const lowestIdx = nearStart ? dictIdx : ipIdx - LZ4_DISTANCE_MAX;
    int const lookBack = (int)(ip - iLow);
    int const maxLength = (int)(iHigh - iLow);   /* no match can be longer */
    LZ4_u32 const pattern = LZ4HC_read32(ip);
    LZ4_u32 chainPos = 0;       /* the chain followed is the one of position matchIdx + chainPos */
    size_t repeatLength = 0;    /* ip starts a run of the same byte : its length, once measured; 1 if it doesn't */
    LZ4HC_match_t best;
    LZ4_u32 matchIdx;
    best.len = longest; best.off = 0; best.back = 0;

    LZ4HC_insert(ctx, ip);
    matchIdx = ctx->hashTable[LZ4HC_hash4(ip)];

    /* a candidate must be strictly longer : nothing more to find once maxLength is reached */
    while ((matchIdx >= lowestIdx) && (nbAttempts > 0) && (best.len < maxLength)) {
        int matchLength = 0;
        int back = 0;
        nbAttempts--;
        LZ4HC_assert(matchIdx < ipIdx);
        if (favorDecSpeed && (ipIdx - matchIdx < 8)) {
            /* offsets < 8 are slower to decode */
        } else if (matchIdx >= prefixIdx) {
            const LZ4_byte* const match = prefix + (matchIdx - prefixIdx);
            /* a longer match also matches where the current one ends */
            if ( (LZ4HC_read16(iLow + best.len - 1) == LZ4HC_read16(match - lookBack + best.len - 1))
              && (LZ4HC_read32(match) == pattern) ) {
                if (lookBack) back = LZ4HC_countBack(ip, match, iLow, prefix);
                matchLength = LZ4HC_MINMATCH + back
                            + (int)LZ4HC_count(ip + LZ4HC_MINMATCH, match + LZ4HC_MINMATCH, iHigh);
            }
        } else if (matchIdx <= prefixIdx - 4) {   /* external dictionary */
            const LZ4_byte* const match = dictStart + (matchIdx - dictIdx);
            if (LZ4HC_read32(match) == pattern) {
                size_t const dictLeft = prefixIdx - matchIdx;
                size_t const maxLen = (size_t)(iHigh - ip);
                size_t len = LZ4HC_MINMATCH + LZ4HC_count(ip + LZ4HC_MINMATCH, match + LZ4HC_MINMATCH,
                                                          ip + LZ4HC_MIN(dictLeft, maxLen));
                if ((len == dictLeft) && (len < maxLen))   /* continues into the prefix */
                    len += LZ4HC_count(ip + len, prefix, iHigh);
                if (lookBack) back = LZ4HC_countBack(ip, match, iLow, dictStart);
                matchLength = (int)len + back;
        }   }
        if (matchLength > best.len) {
            best.len = matchLength;
            best.off = (int)(ipIdx - matchIdx);
            best.back = back;
        }

        if (chainSwap && (matchLength == best.len) && (matchIdx + (LZ4_u32)best.len <= ipIdx)) {
            LZ4_u32 const distance = LZ4HC_sparsestChain(chainTable, matchIdx, best.len, &chainPos);
            LZ4HC_assert(lookBack == 0);
            if (distance > 1) {
                if (distance > matchIdx) break;
                matchIdx -= distance;
                continue;
        }   }

        if (patternAnalysis && (chainPos == 0) && (LZ4HC_CHAIN(chainTable, matchIdx) == 1)) {
            /* same hash at the previous position : maybe a run of the same byte, which is crossed at once */
            LZ4_u32 const candidateIdx = matchIdx - 1;
            size_t forward, backward;
            if (repeatLength == 0) {
                repeatLength = 1;
                if (((pattern & 0xFFFF) == (pattern >> 16)) & ((pattern & 0xFF) == (pattern >> 24)))
                    repeatLength = 4 + LZ4HC_countPattern(ip + 4, iHigh, pattern);
            }
            if ( (repeatLength > 1) && (candidateIdx >= lowestIdx)
              && LZ4HC_awayFromDictEnd(prefixIdx, candidateIdx)
              && LZ4HC_patternSegment(ctx, candidateIdx, pattern, iHigh, lowestIdx, &forward, &backward) ) {
                size_t const segment = backward + forward;
                /* When the whole run of ip fits into this one, without being reached yet, the best position is
                 * the one ending with it, as more may match after. Else, it's the beginning of this run. */
                int const fits = (segment >= repeatLength) && (forward <= repeatLength);
                LZ4_u32 const newIdx = fits ? candidateIdx + (LZ4_u32)forward - (LZ4_u32)repeatLength
                                            : candidateIdx - (LZ4_u32)backward;
                if (!LZ4HC_awayFromDictEnd(prefixIdx, newIdx)) {   /* only when coming from the prefix */
                    matchIdx = prefixIdx;
                    continue;
                }
                matchIdx = newIdx;
                if (!fits && (lookBack == 0)) {   /* the match length is known without reading */
                    size_t const runMatch = LZ4HC_MIN(segment, repeatLength);
                    if ((size_t)best.len < runMatch) {
                        if (ipIdx - matchIdx > LZ4_DISTANCE_MAX) break;
                        best.len = (int)runMatch;
                        best.off = (int)(ipIdx - matchIdx);
                    }
                    {   LZ4_u32 const distance = LZ4HC_CHAIN(chainTable, matchIdx);
                        if (distance > matchIdx) break;
                        matchIdx -= distance;
                }   }
                continue;
        }   }

        matchIdx -= LZ4HC_CHAIN(chainTable, matchIdx + chainPos);
    }

    if (useDictCtx && (nbAttempts > 0) && nearStart)
        LZ4HC_searchDictCtx(ctx->dictCtx, ip, ipIdx, lowestIdx, iLow, iHigh, nbAttempts, &best);

    return best;
}


/*===   Levels 3 to 9   ===*/
#define LZ4HC_OPTIMAL_ML ((LZ4HC_NIBBLE_MAX - 1) + LZ4HC_MINMATCH)   /* longest match without extra length byte */

static int LZ4HC_compressChain(LZ4HC_CCtx_internal* const ctx, const char* const src, char* const dst,
                               int* srcSizePtr, int const dstCapacity, int const nbAttempts,
                               const LZ4HC_limit_e limit, const int useDictCtx)
{
    int const patternAnalysis = (nbAttempts > 128);   /* levels 9+ */
    const LZ4_byte* ip = (const LZ4_byte*)src;
    const LZ4_byte* const iend = ip + *srcSizePtr;
    const LZ4_byte* mflimit;      /* set after the size check : they would precede a small input */
    const LZ4_byte* matchlimit;
    LZ4HC_writer_t w = LZ4HC_writer(src, dst, dstCapacity, limit);
    /* m1 (at ip) is the next match to write, m0 (at start0 <= ip) the one it replaced,
     * m2 (at start2) and m3 (at start3) the longer ones found after it */
    const LZ4_byte* start0;
    const LZ4_byte* start2 = NULL;
    const LZ4_byte* start3 = NULL;
    LZ4HC_match_t m0, m1, m2, m3;
    const LZ4HC_match_t noMatch = { 0, 0, 0 };

    if (*srcSizePtr < LZ4HC_MINLENGTH) goto _last_literals;
    mflimit = iend - LZ4HC_MFLIMIT;
    matchlimit = iend - LZ4HC_LASTLITERALS;

    while (ip <= mflimit) {
        m1 = LZ4HC_findWiderMatch(ctx, ip, ip, matchlimit, LZ4HC_MINMATCH-1, nbAttempts, patternAnalysis, 0, useDictCtx, 0);
        if (m1.len < LZ4HC_MINMATCH) { ip++; continue; }
        start0 = ip; m0 = m1;

_search2:
        m2 = noMatch;
        if (ip + m1.len <= mflimit) {
            start2 = ip + m1.len - 2;
            m2 = LZ4HC_findWiderMatch(ctx, start2, ip, matchlimit, m1.len, nbAttempts, patternAnalysis, 0, useDictCtx, 0);
            start2 -= m2.back;
        }
        if (m2.len <= m1.len) {
            if (LZ4HC_putSequence(&w, &ip, m1.len, m1.off, limit)) goto _dst_full;
            continue;
        }

        if ((start0 < ip) && (start2 < ip + m0.len)) {   /* m2 starts early enough to follow m0 */
            ip = start0; m1 = m0;
        }
        if (start2 - ip < 3) {   /* m1 would be too short */
            ip = start2; m1 = m2;
            goto _search2;
        }

        for (;;) {
            /* m1 will end where m2 starts, though it keeps up to LZ4HC_OPTIMAL_ML bytes,
             * as long as m2, moved after them, keeps MINMATCH bytes */
            if (start2 - ip < LZ4HC_OPTIMAL_ML) {
                int const gap = (int)(start2 - ip);
                int newLength = LZ4HC_MIN(m1.len, LZ4HC_OPTIMAL_ML);
                if (newLength > gap + m2.len - LZ4HC_MINMATCH)
                    newLength = gap + m2.len - LZ4HC_MINMATCH;
                if (newLength > gap) {
                    start2 += newLength - gap;
                    m2.len -= newLength - gap;
            }   }

            m3 = noMatch;
            if (start2 + m2.len <= mflimit) {
                start3 = start2 + m2.len - 3;
                m3 = LZ4HC_findWiderMatch(ctx, start3, start2, matchlimit, m2.len, nbAttempts, patternAnalysis, 0, useDictCtx, 0);
                start3 -= m3.back;
            }

            if ((m3.len > m2.len) && (start3 < ip + m1.len + 3)) {   /* no room for m2 between m1 and m3 */
                if (start3 < ip + m1.len) {   /* m3 replaces m2 */
                    start2 = start3; m2 = m3;
                    continue;
                }
                /* m1 is written, m3 comes next, and what remains of m2 after m1 is its fallback */
                if (start2 < ip + m1.len) {
                    int const overlap = (int)(ip + m1.len - start2);
                    start2 += overlap;
                    m2.len -= overlap;
                    if (m2.len < LZ4HC_MINMATCH) { start2 = start3; m2 = m3; }
                }
                if (LZ4HC_putSequence(&w, &ip, m1.len, m1.off, limit)) goto _dst_full;
                ip = start3; m1 = m3;
                start0 = start2; m0 = m2;
                goto _search2;
            }

            if (start2 < ip + m1.len) m1.len = (int)(start2 - ip);
            if (LZ4HC_putSequence(&w, &ip, m1.len, m1.off, limit)) goto _dst_full;
            ip = start2; m1 = m2;
            if (m3.len <= m1.len) {
                if (LZ4HC_putSequence(&w, &ip, m1.len, m1.off, limit)) goto _dst_full;
                break;
            }
            start2 = start3; m2 = m3;
        }
    }

_last_literals:
    return LZ4HC_putLastLiterals(&w, src, dst, iend, srcSizePtr, limit);

_dst_full:
    if (limit != LZ4HC_fillOutput) return 0;
    LZ4HC_putLastSequence(&w, ip, m1.len, m1.off);
    goto _last_literals;
}


/*===   Levels 10 to 12 : optimal parser   ===*/

/* opt[pos] : cheapest way found to encode the input up to ip + pos */
typedef struct {
    int price;
    int off;
    int mlen;     /* last step : a match, or 1 for a literal */
    int litlen;   /* nb of literals at the end */
} LZ4HC_optimal_t;

#define LZ4HC_TRAILING_LITERALS 3
#define LZ4HC_OPT_SIZE (LZ4HC_OPT_NUM + LZ4HC_TRAILING_LITERALS)
typedef char LZ4HC_extsize_check[(LZ4_STREAMHC_EXTSIZE == sizeof(LZ4_streamHC_t) + sizeof(LZ4HC_optimal_t) * LZ4HC_OPT_SIZE) ? 1 : -1];

/* Prices are in 1/LZ4HC_PRICE_SCALE byte, which leaves room for a price per sequence, lower than a byte. */
#define LZ4HC_PRICE_SCALE 4
/* favorDecSpeed : a sequence costs decoding time, hence this price : among solutions of the same size,
 * the one with fewer sequences is preferred. Positions only worth searching to save a sequence
 * are searched when at most LZ4HC_SEQ_SEARCH_DIST before the end of the furthest match. */
#define LZ4HC_SEQ_PRICE_FDS    1
#define LZ4HC_SEQ_SEARCH_DIST  4

LZ4HC_INLINE int LZ4HC_literalsPrice(int const litlen)
{
    int price = litlen;
    if (litlen >= LZ4HC_NIBBLE_MAX)
        price += 1 + (litlen - LZ4HC_NIBBLE_MAX) / 255;
    return price * LZ4HC_PRICE_SCALE;
}

LZ4HC_INLINE int LZ4HC_sequencePrice(int litlen, int mlen)
{
    int price = 1 + 2;   /* token and offset */
    if (mlen >= LZ4HC_NIBBLE_MAX + LZ4HC_MINMATCH)
        price += 1 + (mlen - (LZ4HC_NIBBLE_MAX + LZ4HC_MINMATCH)) / 255;
    return price * LZ4HC_PRICE_SCALE + LZ4HC_literalsPrice(litlen);
}

LZ4HC_INLINE void LZ4HC_setCell(LZ4HC_optimal_t* cell, int mlen, int off, int litlen, int price)
{
    cell->mlen = mlen;
    cell->off = off;
    cell->litlen = litlen;
    cell->price = price;
}

LZ4HC_INLINE LZ4HC_match_t
LZ4HC_findLongestMatch(LZ4HC_CCtx_internal* const ctx, const LZ4_byte* ip, const LZ4_byte* const iHigh,
                       int nbSearches, const int useDictCtx, const int favorDecSpeed)
{
    LZ4HC_match_t md = LZ4HC_findWiderMatch(ctx, ip, ip, iHigh, LZ4HC_MINMATCH-1, nbSearches, 1, 1, useDictCtx, favorDecSpeed);
    if (md.len < LZ4HC_MINMATCH) md.len = 0;
    if (favorDecSpeed && (md.len > 18) && (md.len <= 36)) md.len = 18;   /* decoded by a single copy */
    return md;
}

/* Updates the positions which @match reaches from @cur; positions after @lastPos + LZ4HC_TRAILING_LITERALS
 * are not reached yet. @return : new value of lastPos, the end of the furthest match */
LZ4HC_INLINE int LZ4HC_addMatch(LZ4HC_optimal_t* opt, int cur, LZ4HC_match_t match, int lastPos, const int favorDecSpeed)
{
    int const ll = opt[cur].litlen;
    /* price at the start of the literals ending at cur; 0 if they started before the first position */
    int const basePrice = ((ll <= cur) ? opt[cur - ll].price : 0) + (favorDecSpeed ? LZ4HC_SEQ_PRICE_FDS : 0);
    int ml, addLit;
    LZ4HC_assert(cur + match.len < LZ4HC_OPT_NUM);
    for (ml = LZ4HC_MINMATCH; ml <= match.len; ml++) {
        int const pos = cur + ml;
        int const price = basePrice + LZ4HC_sequencePrice(ll, ml);
        /* on equal price, favorDecSpeed keeps the existing solution */
        if ((pos > lastPos + LZ4HC_TRAILING_LITERALS) || (price <= opt[pos].price - (favorDecSpeed != 0))) {
            LZ4HC_setCell(opt + pos, ml, match.off, 0, price);
            if ((ml == match.len) && (lastPos < pos)) lastPos = pos;
    }   }
    for (addLit = 1; addLit <= LZ4HC_TRAILING_LITERALS; addLit++)
        LZ4HC_setCell(opt + lastPos + addLit, 1, 0, addLit, opt[lastPos].price + LZ4HC_literalsPrice(addLit));
    return lastPos;
}

/* @opt : LZ4HC_OPT_SIZE cells */
static int LZ4HC_compressOptimal(LZ4HC_CCtx_internal* const ctx, const char* const src, char* const dst,
                                 int* srcSizePtr, int const dstCapacity, const LZ4HC_params_t params,
                                 const LZ4HC_limit_e limit, const int useDictCtx, const int favorDecSpeed,
                                 LZ4HC_optimal_t* const opt)
{
    const LZ4_byte* ip = (const LZ4_byte*)src;
    const LZ4_byte* const iend = ip + *srcSizePtr;
    const LZ4_byte* mflimit;      /* set after the size check : they would precede a small input */
    const LZ4_byte* matchlimit;
    int const sufficientLength = LZ4HC_MIN(params.targetLength, LZ4HC_OPT_NUM - 1);
    LZ4HC_writer_t w = LZ4HC_writer(src, dst, dstCapacity, limit);

    if (*srcSizePtr < LZ4HC_MINLENGTH) goto _last_literals;
    mflimit = iend - LZ4HC_MFLIMIT;
    matchlimit = iend - LZ4HC_LASTLITERALS;

    while (ip <= mflimit) {
        int lastSeqPos = 0;     /* the path to encode ends with the match lastSeq, at this position */
        LZ4HC_match_t lastSeq = LZ4HC_findLongestMatch(ctx, ip, matchlimit, params.nbSearches, useDictCtx, favorDecSpeed);
        if (lastSeq.len == 0) { ip++; continue; }

        if (lastSeq.len <= sufficientLength) {   /* else, it is encoded at once */
            int cur, lastPos;
            /* All solutions start with the same literals since anchor, so only price differences matter :
             * they depend on that length only through its position relative to the 255-steps of its field.
             * It is reduced accordingly, as the prices of long runs would overflow. */
            int llen = (int)(ip - w.anchor);
            lastSeqPos = -1;
            if (llen >= LZ4HC_NIBBLE_MAX + 255)
                llen = LZ4HC_NIBBLE_MAX + 255 + (llen - LZ4HC_NIBBLE_MAX) % 255;
            for (cur = 0; cur < LZ4HC_MINMATCH; cur++)
                LZ4HC_setCell(opt + cur, 1, 0, llen + cur, LZ4HC_literalsPrice(llen + cur));
            lastPos = LZ4HC_addMatch(opt, 0, lastSeq, 0, favorDecSpeed);

            for (cur = 1; cur < lastPos; cur++) {
                const LZ4_byte* const curPtr = ip + cur;
                LZ4HC_match_t newMatch;
                int nbSearches = params.nbSearches;
                if (curPtr > mflimit) break;
                /* useless if the next position doesn't cost more */
                if (opt[cur+1].price <= opt[cur].price) continue;
                /* favorDecSpeed : it costs less than one more byte, so the difference comes from sequences.
                 * A match starting here might save some : worth a cheaper search, close to lastPos */
                if (favorDecSpeed && (opt[cur+1].price < opt[cur].price + LZ4HC_PRICE_SCALE)) {
                    if (lastPos - cur > LZ4HC_SEQ_SEARCH_DIST) continue;
                    nbSearches = params.nbSearchesSeq;
                }
                newMatch = LZ4HC_findLongestMatch(ctx, curPtr, matchlimit, nbSearches, useDictCtx, favorDecSpeed);
                if (!newMatch.len) continue;
                if ((newMatch.len > sufficientLength) || (newMatch.len + cur >= LZ4HC_OPT_NUM)) {
                    lastSeq = newMatch;   /* encoded at once */
                    lastSeqPos = cur;
                    break;
                }
                lastPos = LZ4HC_addMatch(opt, cur, newMatch, lastPos, favorDecSpeed);
            }
            if (lastSeqPos < 0) {
                LZ4HC_assert(lastPos < LZ4HC_OPT_SIZE);
                lastSeq.len = opt[lastPos].mlen;
                lastSeq.off = opt[lastPos].off;
                lastSeqPos = lastPos - lastSeq.len;
        }   }

        /* opt[pos] holds the step ending at pos : walks the path backward, moving each step to its start */
        {   int pos = lastSeqPos;
            int mlen = lastSeq.len;
            int off = lastSeq.off;
            while (pos > 0) {
                int const prevMlen = opt[pos].mlen;
                int const prevOff = opt[pos].off;
                opt[pos].mlen = mlen;
                opt[pos].off = off;
                mlen = prevMlen;
                off = prevOff;
                LZ4HC_assert((0 < mlen) && (mlen <= pos));
                pos -= mlen;
            }
            opt[0].mlen = mlen;
            opt[0].off = off;
        }

        {   int pos = 0;
            while (pos <= lastSeqPos) {
                int const mlen = opt[pos].mlen;
                int const off = opt[pos].off;
                pos += mlen;
                if (mlen == 1) { ip++; continue; }
                if (LZ4HC_putSequence(&w, &ip, mlen, off, limit)) {
                    if (limit != LZ4HC_fillOutput) return 0;
                    LZ4HC_putLastSequence(&w, ip, mlen, off);
                    goto _last_literals;
        }   }   }
    }

_last_literals:
    return LZ4HC_putLastLiterals(&w, src, dst, iend, srcSizePtr, limit);
}


/*===   Block compression   ===*/
static int LZ4HC_compressBlock(LZ4HC_CCtx_internal* const ctx, const char* const src, char* const dst,
                               int* const srcSizePtr, int const dstCapacity, int cLevel,
                               const LZ4HC_limit_e limit, const int useDictCtx)
{
    LZ4HC_params_t const params = LZ4HC_getParams(cLevel);
    int const srcSize = *srcSizePtr;
    int result;
    LZ4HC_TRACE(5, (stderr, "LZ4HC_compressBlock(srcSize=%d, dstCapacity=%d, level=%d, limit=%d, dictCtx=%d)",
                    srcSize, dstCapacity, cLevel, (int)limit, useDictCtx));

    if ((LZ4_u32)srcSize > (LZ4_u32)LZ4_MAX_INPUT_SIZE) return 0;   /* too large, or negative */
    if (dstCapacity < 1) return 0;
    if (srcSize == 0) { *dst = 0; return 1; }
    LZ4HC_assert(src != NULL);

    ctx->end += srcSize;
    if (params.strat == LZ4HC_mid) {
        result = LZ4HC_compressMid(ctx, src, dst, srcSizePtr, dstCapacity, limit, useDictCtx);
    } else if (params.strat == LZ4HC_chain) {
        result = LZ4HC_compressChain(ctx, src, dst, srcSizePtr, dstCapacity, params.nbSearches, limit, useDictCtx);
    } else if (ctx->hasWorkspace) {
        /* the state is followed by the table */
        LZ4HC_optimal_t* const opt = (LZ4HC_optimal_t*)(void*)((LZ4_byte*)ctx + sizeof(LZ4_streamHC_t));
        result = LZ4HC_compressOptimal(ctx, src, dst, srcSizePtr, dstCapacity, params, limit, useDictCtx, ctx->favorDecSpeed, opt);
    } else {
#if defined(LZ4HC_HEAPMODE) && LZ4HC_HEAPMODE==1
        LZ4HC_optimal_t* const opt = (LZ4HC_optimal_t*)LZ4HC_ALLOC(sizeof(LZ4HC_optimal_t) * LZ4HC_OPT_SIZE);
        if (opt == NULL) return 0;
        result = LZ4HC_compressOptimal(ctx, src, dst, srcSizePtr, dstCapacity, params, limit, useDictCtx, ctx->favorDecSpeed, opt);
        LZ4HC_FREE(opt);
#else
        LZ4HC_optimal_t opt[LZ4HC_OPT_SIZE];   /* ~64 KB of stack */
        result = LZ4HC_compressOptimal(ctx, src, dst, srcSizePtr, dstCapacity, params, limit, useDictCtx, ctx->favorDecSpeed, opt);
#endif
    }

    if ((limit == LZ4HC_fillOutput) && (result > 0) && (*srcSizePtr < srcSize)) {
        /* The rest of input is left to the next block : it isn't history yet,
         * and the positions already inserted into it are dropped (level 2 drops its own).
         * A failed compression is different : lz4frame stores the block uncompressed, and later blocks reference it. */
        const LZ4_byte* const consumedEnd = (const LZ4_byte*)src + *srcSizePtr;
        LZ4_u32 const consumedIdx = ctx->dictLimit + (LZ4_u32)(consumedEnd - ctx->prefixStart);
        if ((params.strat != LZ4HC_mid) && (ctx->nextToUpdate > consumedIdx)) {
            LZ4HC_dropPositions(ctx, consumedEnd, consumedEnd + (ctx->nextToUpdate - consumedIdx), 0);
            ctx->nextToUpdate = consumedIdx;
        }
        ctx->end = consumedEnd;
    }
    return result;
}

static int LZ4HC_compressGeneric(LZ4HC_CCtx_internal* const ctx, const char* const src, char* const dst,
                                 int* const srcSizePtr, int const dstCapacity, int cLevel, LZ4HC_limit_e limit)
{
    int useDictCtx = 0;
    if (ctx->dictCtx != NULL) {
        size_t const position = (size_t)(ctx->end - ctx->prefixStart) + (ctx->dictLimit - ctx->lowLimit);
        if (position >= LZ4HC_64KB) {   /* out of reach */
            ctx->dictCtx = NULL;
        } else if ( (position == 0) && (*srcSizePtr >= LZ4HC_getParams(cLevel).dictCopyMin)
                 && (LZ4HC_isMid(ctx) == LZ4HC_isMid(ctx->dictCtx)) ) {
            /* The dictionary state is copied, and becomes an external dictionary : this compresses as well
             * or better, and pays off sooner at levels which search more.
             * Parameters and workspace belong to the working state. */
            signed char const favorDecSpeed = ctx->favorDecSpeed;
            signed char const hasWorkspace = ctx->hasWorkspace;
            LZ4HC_memcpy(ctx, ctx->dictCtx, sizeof(*ctx));
            LZ4HC_setExternalDict(ctx, (const LZ4_byte*)src);
            ctx->compressionLevel = (short)cLevel;
            ctx->favorDecSpeed = favorDecSpeed;
            ctx->hasWorkspace = hasWorkspace;
        } else {
            useDictCtx = 1;
    }   }
    return LZ4HC_compressBlock(ctx, src, dst, srcSizePtr, dstCapacity, cLevel, limit, useDictCtx);
}

static int LZ4HC_isAligned(const void* state)
{
#if !defined(LZ4_ALIGN_TEST) || LZ4_ALIGN_TEST
    typedef struct { char c; LZ4_streamHC_t t; } LZ4HC_probe_t;
    return ((size_t)state & (sizeof(LZ4HC_probe_t) - sizeof(LZ4_streamHC_t) - 1)) == 0;
#else
    (void)state;
    return 1;
#endif
}

int LZ4_sizeofStateHC(void) { return (int)sizeof(LZ4_streamHC_t); }

int LZ4_compress_HC_extStateHC_fastReset(void* state, const char* src, char* dst, int srcSize, int dstCapacity, int compressionLevel)
{
    LZ4HC_CCtx_internal* const ctx = &((LZ4_streamHC_t*)state)->internal_donotuse;
    LZ4HC_limit_e const limit = (dstCapacity < LZ4_compressBound(srcSize)) ? LZ4HC_limitedOutput : LZ4HC_notLimited;
    if (!LZ4HC_isAligned(state)) return 0;
    LZ4_resetStreamHC_fast((LZ4_streamHC_t*)state, compressionLevel);
    LZ4HC_startAt(ctx, (const LZ4_byte*)src);
    return LZ4HC_compressGeneric(ctx, src, dst, &srcSize, dstCapacity, compressionLevel, limit);
}

int LZ4_compress_HC_extStateHC(void* state, const char* src, char* dst, int srcSize, int dstCapacity, int compressionLevel)
{
    if (LZ4_initStreamHC(state, sizeof(LZ4_streamHC_t)) == NULL) return 0;
    return LZ4_compress_HC_extStateHC_fastReset(state, src, dst, srcSize, dstCapacity, compressionLevel);
}

int LZ4_compress_HC(const char* src, char* dst, int srcSize, int dstCapacity, int compressionLevel)
{
    int cSize;
#if defined(LZ4HC_HEAPMODE) && LZ4HC_HEAPMODE==1
    /* a single allocation, which includes the workspace of levels >= 10 */
    LZ4_streamHC_t* const state = LZ4_initStreamHC(LZ4HC_ALLOC(LZ4_STREAMHC_EXTSIZE), LZ4_STREAMHC_EXTSIZE);
    if (state == NULL) return 0;
    cSize = LZ4_compress_HC_extStateHC_fastReset(state, src, dst, srcSize, dstCapacity, compressionLevel);
    LZ4HC_FREE(state);
#else
    LZ4_streamHC_t state;
    cSize = LZ4_compress_HC_extStateHC(&state, src, dst, srcSize, dstCapacity, compressionLevel);
#endif
    return cSize;
}

int LZ4_compress_HC_destSize(void* state, const char* source, char* dest, int* sourceSizePtr, int targetDestSize, int cLevel)
{
    LZ4_streamHC_t* const ctx = LZ4_initStreamHC(state, sizeof(*ctx));
    if (ctx == NULL) return 0;
    LZ4HC_startAt(&ctx->internal_donotuse, (const LZ4_byte*)source);
    LZ4_setCompressionLevel(ctx, cLevel);
    return LZ4HC_compressGeneric(&ctx->internal_donotuse, source, dest, sourceSizePtr, targetDestSize, cLevel, LZ4HC_fillOutput);
}


/*===   Streaming   ===*/
LZ4_streamHC_t* LZ4_createStreamHC(void)
{
    /* zeroed, hence initialized */
    LZ4_streamHC_t* const state = (LZ4_streamHC_t*)LZ4HC_ALLOC_AND_ZERO(LZ4_STREAMHC_EXTSIZE);
    if (state == NULL) return NULL;
    state->internal_donotuse.hasWorkspace = 1;
    LZ4_setCompressionLevel(state, LZ4HC_CLEVEL_DEFAULT);
    return state;
}

int LZ4_freeStreamHC(LZ4_streamHC_t* LZ4_streamHCPtr)
{
    if (LZ4_streamHCPtr != NULL) LZ4HC_FREE(LZ4_streamHCPtr);
    return 0;
}

LZ4_streamHC_t* LZ4_initStreamHC(void* buffer, size_t size)
{
    LZ4_streamHC_t* const stream = (LZ4_streamHC_t*)buffer;
    LZ4HC_TRACE(4, (stderr, "LZ4_initStreamHC(size=%u)", (unsigned)size));
    if (buffer == NULL) return NULL;
    if (size < sizeof(LZ4_streamHC_t)) return NULL;
    if (!LZ4HC_isAligned(buffer)) return NULL;
    LZ4HC_memset(&stream->internal_donotuse, 0, sizeof(stream->internal_donotuse));
    stream->internal_donotuse.hasWorkspace = (size >= LZ4_STREAMHC_EXTSIZE);
    LZ4_setCompressionLevel(stream, LZ4HC_CLEVEL_DEFAULT);
    return stream;
}

/* the state may hold anything, so its hasWorkspace can't be trusted : it is initialized without */
void LZ4_resetStreamHC(LZ4_streamHC_t* LZ4_streamHCPtr, int compressionLevel)
{
    LZ4_initStreamHC(LZ4_streamHCPtr, sizeof(*LZ4_streamHCPtr));
    LZ4_setCompressionLevel(LZ4_streamHCPtr, compressionLevel);
}

void LZ4_resetStreamHC_fast(LZ4_streamHC_t* LZ4_streamHCPtr, int compressionLevel)
{
    LZ4HC_CCtx_internal* const s = &LZ4_streamHCPtr->internal_donotuse;
    LZ4HC_TRACE(5, (stderr, "LZ4_resetStreamHC_fast(level=%d)", compressionLevel));
    /* the indexes of previous content, also of a failed compression, become out of reach */
    LZ4HC_assert(s->end >= s->prefixStart);
    s->dictLimit += (LZ4_u32)(s->end - s->prefixStart);
    s->prefixStart = NULL;
    s->end = NULL;
    s->dictCtx = NULL;
    LZ4_setCompressionLevel(LZ4_streamHCPtr, compressionLevel);
}

void LZ4_setCompressionLevel(LZ4_streamHC_t* LZ4_streamHCPtr, int compressionLevel)
{
    if (compressionLevel < 1) compressionLevel = LZ4HC_CLEVEL_DEFAULT;
    if (compressionLevel > LZ4HC_CLEVEL_MAX) compressionLevel = LZ4HC_CLEVEL_MAX;
    LZ4_streamHCPtr->internal_donotuse.compressionLevel = (short)compressionLevel;
}

void LZ4_favorDecompressionSpeed(LZ4_streamHC_t* LZ4_streamHCPtr, int favor)
{
    LZ4_streamHCPtr->internal_donotuse.favorDecSpeed = (favor != 0);
}

int LZ4_loadDictHC(LZ4_streamHC_t* LZ4_streamHCPtr, const char* dictionary, int dictSize)
{
    LZ4HC_CCtx_internal* const ctx = &LZ4_streamHCPtr->internal_donotuse;
    LZ4HC_TRACE(4, (stderr, "LZ4_loadDictHC(dictSize=%d, level=%d)", dictSize, ctx->compressionLevel));
    if (dictSize < 0) dictSize = 0;
    if (dictSize > LZ4HC_64KB) {
        dictionary += (size_t)dictSize - LZ4HC_64KB;
        dictSize = LZ4HC_64KB;
    }
    /* full initialization, which keeps the parameters and the workspace */
    {   int const cLevel = ctx->compressionLevel;
        signed char const favorDecSpeed = ctx->favorDecSpeed;
        LZ4_initStreamHC(LZ4_streamHCPtr, ctx->hasWorkspace ? LZ4_STREAMHC_EXTSIZE : sizeof(*LZ4_streamHCPtr));
        LZ4_setCompressionLevel(LZ4_streamHCPtr, cLevel);
        ctx->favorDecSpeed = favorDecSpeed;
    }
    LZ4HC_startAt(ctx, (const LZ4_byte*)dictionary);
    ctx->end = (const LZ4_byte*)dictionary + dictSize;
    if (LZ4HC_isMid(ctx))
        LZ4HC_midFill(ctx, (const LZ4_byte*)dictionary, (size_t)dictSize);
    else if (dictSize >= LZ4HC_HASHSIZE)
        LZ4HC_insert(ctx, ctx->end - 3);
    return dictSize;
}

void LZ4_attach_HC_dictionary(LZ4_streamHC_t* working_stream, const LZ4_streamHC_t* dictionary_stream)
{
    LZ4HC_CCtx_internal* const ctx = &working_stream->internal_donotuse;
    const LZ4HC_CCtx_internal* dictCtx = (dictionary_stream == NULL) ? NULL : &dictionary_stream->internal_donotuse;
    /* a state without content (new, or reset since loading) is an empty dictionary :
     * its tables match no buffer, so it isn't attached */
    if ((dictCtx != NULL) && (dictCtx->end == dictCtx->prefixStart)) dictCtx = NULL;
    /* the dictionary replaces the history */
    if ((dictCtx != NULL) && (ctx->prefixStart != NULL))
        LZ4_resetStreamHC_fast(working_stream, ctx->compressionLevel);
    ctx->dictCtx = dictCtx;
}

static int LZ4HC_compressContinue(LZ4_streamHC_t* LZ4_streamHCPtr, const char* src, char* dst,
                                  int* srcSizePtr, int dstCapacity, LZ4HC_limit_e limit)
{
    LZ4HC_CCtx_internal* const ctx = &LZ4_streamHCPtr->internal_donotuse;
    if (ctx->prefixStart == NULL)   /* new or reset stream */
        LZ4HC_startAt(ctx, (const LZ4_byte*)src);

    /* indexes are about to overflow : restart them, keeping the last 64 KB */
    if ((size_t)(ctx->end - ctx->prefixStart) + ctx->dictLimit > (1U << 31)) {
        size_t const dictSize = LZ4HC_MIN((size_t)(ctx->end - ctx->prefixStart), LZ4HC_64KB);
        LZ4_loadDictHC(LZ4_streamHCPtr, (const char*)ctx->end - dictSize, (int)dictSize);
    }

    if ((const LZ4_byte*)src != ctx->end)   /* this block doesn't follow the previous one */
        LZ4HC_setExternalDict(ctx, (const LZ4_byte*)src);

    /* the part of the external dictionary which this block overwrites is lost */
    {   const LZ4_byte* srcEnd = (const LZ4_byte*)src + *srcSizePtr;
        const LZ4_byte* const dictEnd = ctx->dictStart + (ctx->dictLimit - ctx->lowLimit);
        if ((srcEnd > ctx->dictStart) && ((const LZ4_byte*)src < dictEnd)) {
            if (srcEnd > dictEnd) srcEnd = dictEnd;
            ctx->lowLimit += (LZ4_u32)(srcEnd - ctx->dictStart);
            ctx->dictStart = srcEnd;
            if (ctx->dictLimit - ctx->lowLimit < LZ4HC_HASHSIZE) {   /* too small to be of use */
                ctx->lowLimit = ctx->dictLimit;
                ctx->dictStart = ctx->prefixStart;
    }   }   }

    return LZ4HC_compressGeneric(ctx, src, dst, srcSizePtr, dstCapacity, ctx->compressionLevel, limit);
}

int LZ4_compress_HC_continue(LZ4_streamHC_t* LZ4_streamHCPtr, const char* src, char* dst, int srcSize, int dstCapacity)
{
    LZ4HC_limit_e const limit = (dstCapacity < LZ4_compressBound(srcSize)) ? LZ4HC_limitedOutput : LZ4HC_notLimited;
    return LZ4HC_compressContinue(LZ4_streamHCPtr, src, dst, &srcSize, dstCapacity, limit);
}

int LZ4_compress_HC_continue_destSize(LZ4_streamHC_t* LZ4_streamHCPtr, const char* src, char* dst, int* srcSizePtr, int targetDestSize)
{
    return LZ4HC_compressContinue(LZ4_streamHCPtr, src, dst, srcSizePtr, targetDestSize, LZ4HC_fillOutput);
}

int LZ4_saveDictHC(LZ4_streamHC_t* LZ4_streamHCPtr, char* safeBuffer, int dictSize)
{
    LZ4HC_CCtx_internal* const s = &LZ4_streamHCPtr->internal_donotuse;
    size_t const prefixSize = (size_t)(s->end - s->prefixStart);   /* can exceed INT_MAX */
    LZ4HC_TRACE(5, (stderr, "LZ4_saveDictHC(dictSize=%d)", dictSize));
    /* nothing compressed yet : nothing to save, and the stream (with its attached dictionary)
     * remains to be started by the next compression */
    if (s->prefixStart == NULL) return 0;
    if (dictSize > LZ4HC_64KB) dictSize = LZ4HC_64KB;
    if (dictSize < 4) dictSize = 0;
    if ((size_t)dictSize > prefixSize) dictSize = (int)prefixSize;
    LZ4HC_assert((safeBuffer != NULL) || (dictSize == 0));
    if (dictSize > 0)
        LZ4HC_memmove(safeBuffer, s->end - dictSize, (size_t)dictSize);
    {   LZ4_u32 const endIdx = s->dictLimit + (LZ4_u32)prefixSize;
        s->end = (safeBuffer == NULL) ? NULL : (const LZ4_byte*)safeBuffer + dictSize;
        s->prefixStart = (const LZ4_byte*)safeBuffer;
        s->dictStart = s->prefixStart;
        s->dictLimit = endIdx - (LZ4_u32)dictSize;
        s->lowLimit = s->dictLimit;
        if (s->nextToUpdate < s->dictLimit) s->nextToUpdate = s->dictLimit;
    }
    return dictSize;
}


/*===   Obsolete functions   ===
 * No longer declared in lz4hc.h, still exported for programs linked to previous versions. */
#if defined (__cplusplus)
extern "C" {
#endif

LZ4LIB_API int LZ4_compressHC(const char* src, char* dst, int srcSize);
LZ4LIB_API int LZ4_compressHC_limitedOutput(const char* src, char* dst, int srcSize, int maxDstSize);
LZ4LIB_API int LZ4_compressHC2(const char* src, char* dst, int srcSize, int cLevel);
LZ4LIB_API int LZ4_compressHC2_limitedOutput(const char* src, char* dst, int srcSize, int maxDstSize, int cLevel);
LZ4LIB_API int LZ4_compressHC_withStateHC(void* state, const char* src, char* dst, int srcSize);
LZ4LIB_API int LZ4_compressHC_limitedOutput_withStateHC(void* state, const char* src, char* dst, int srcSize, int maxDstSize);
LZ4LIB_API int LZ4_compressHC2_withStateHC(void* state, const char* src, char* dst, int srcSize, int cLevel);
LZ4LIB_API int LZ4_compressHC2_limitedOutput_withStateHC(void* state, const char* src, char* dst, int srcSize, int maxDstSize, int cLevel);
LZ4LIB_API int LZ4_compressHC_continue(LZ4_streamHC_t* ctx, const char* src, char* dst, int srcSize);
LZ4LIB_API int LZ4_compressHC_limitedOutput_continue(LZ4_streamHC_t* ctx, const char* src, char* dst, int srcSize, int maxDstSize);
LZ4LIB_API void* LZ4_createHC(const char* inputBuffer);
LZ4LIB_API int LZ4_freeHC(void* LZ4HC_Data);
LZ4LIB_API char* LZ4_slideInputBufferHC(void* LZ4HC_Data);
LZ4LIB_API int LZ4_compressHC2_continue(void* LZ4HC_Data, const char* src, char* dst, int srcSize, int cLevel);
LZ4LIB_API int LZ4_compressHC2_limitedOutput_continue(void* LZ4HC_Data, const char* src, char* dst, int srcSize, int dstCapacity, int cLevel);
LZ4LIB_API int LZ4_sizeofStreamStateHC(void);
LZ4LIB_API int LZ4_resetStreamStateHC(void* state, char* inputBuffer);

#if defined (__cplusplus)
}
#endif

int LZ4_compressHC(const char* src, char* dst, int srcSize)
{
    return LZ4_compress_HC(src, dst, srcSize, LZ4_compressBound(srcSize), 0);
}
int LZ4_compressHC_limitedOutput(const char* src, char* dst, int srcSize, int maxDstSize)
{
    return LZ4_compress_HC(src, dst, srcSize, maxDstSize, 0);
}
int LZ4_compressHC2(const char* src, char* dst, int srcSize, int cLevel)
{
    return LZ4_compress_HC(src, dst, srcSize, LZ4_compressBound(srcSize), cLevel);
}
int LZ4_compressHC2_limitedOutput(const char* src, char* dst, int srcSize, int maxDstSize, int cLevel)
{
    return LZ4_compress_HC(src, dst, srcSize, maxDstSize, cLevel);
}
int LZ4_compressHC_withStateHC(void* state, const char* src, char* dst, int srcSize)
{
    return LZ4_compress_HC_extStateHC(state, src, dst, srcSize, LZ4_compressBound(srcSize), 0);
}
int LZ4_compressHC_limitedOutput_withStateHC(void* state, const char* src, char* dst, int srcSize, int maxDstSize)
{
    return LZ4_compress_HC_extStateHC(state, src, dst, srcSize, maxDstSize, 0);
}
int LZ4_compressHC2_withStateHC(void* state, const char* src, char* dst, int srcSize, int cLevel)
{
    return LZ4_compress_HC_extStateHC(state, src, dst, srcSize, LZ4_compressBound(srcSize), cLevel);
}
int LZ4_compressHC2_limitedOutput_withStateHC(void* state, const char* src, char* dst, int srcSize, int maxDstSize, int cLevel)
{
    return LZ4_compress_HC_extStateHC(state, src, dst, srcSize, maxDstSize, cLevel);
}
int LZ4_compressHC_continue(LZ4_streamHC_t* ctx, const char* src, char* dst, int srcSize)
{
    return LZ4_compress_HC_continue(ctx, src, dst, srcSize, LZ4_compressBound(srcSize));
}
int LZ4_compressHC_limitedOutput_continue(LZ4_streamHC_t* ctx, const char* src, char* dst, int srcSize, int maxDstSize)
{
    return LZ4_compress_HC_continue(ctx, src, dst, srcSize, maxDstSize);
}

int LZ4_sizeofStreamStateHC(void) { return LZ4_sizeofStateHC(); }

/* @return : 0 on success */
int LZ4_resetStreamStateHC(void* state, char* inputBuffer)
{
    LZ4_streamHC_t* const hc4 = LZ4_initStreamHC(state, sizeof(*hc4));
    if (hc4 == NULL) return 1;
    LZ4HC_startAt(&hc4->internal_donotuse, (const LZ4_byte*)inputBuffer);
    return 0;
}

void* LZ4_createHC(const char* inputBuffer)
{
    LZ4_streamHC_t* const hc4 = LZ4_createStreamHC();
    if (hc4 != NULL) LZ4HC_startAt(&hc4->internal_donotuse, (const LZ4_byte*)inputBuffer);
    return hc4;
}

int LZ4_freeHC(void* LZ4HC_Data)
{
    return LZ4_freeStreamHC((LZ4_streamHC_t*)LZ4HC_Data);
}

int LZ4_compressHC2_continue(void* LZ4HC_Data, const char* src, char* dst, int srcSize, int cLevel)
{
    return LZ4_compressHC2_limitedOutput_continue(LZ4HC_Data, src, dst, srcSize, LZ4_compressBound(srcSize), cLevel);
}

int LZ4_compressHC2_limitedOutput_continue(void* LZ4HC_Data, const char* src, char* dst, int srcSize, int dstCapacity, int cLevel)
{
    LZ4_setCompressionLevel((LZ4_streamHC_t*)LZ4HC_Data, cLevel);
    return LZ4_compress_HC_continue((LZ4_streamHC_t*)LZ4HC_Data, src, dst, srcSize, dstCapacity);
}

/* @return : start of the history, which the caller moves; the stream is restarted by the next compression */
char* LZ4_slideInputBufferHC(void* LZ4HC_Data)
{
    LZ4HC_CCtx_internal* const s = &((LZ4_streamHC_t*)LZ4HC_Data)->internal_donotuse;
    const LZ4_byte* const bufferStart = s->prefixStart - s->dictLimit + s->lowLimit;
    char* result;
    LZ4_resetStreamHC_fast((LZ4_streamHC_t*)LZ4HC_Data, s->compressionLevel);
    LZ4HC_memcpy(&result, &bufferStart, sizeof(result));   /* drops const without a cast */
    return result;
}
