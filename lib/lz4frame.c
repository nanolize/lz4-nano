/*
 * LZ4 auto-framing library
 * Copyright (c) Yann Collet. All rights reserved.
 *
 * BSD 2-Clause License (http://www.opensource.org/licenses/bsd-license.php)
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 * - Redistributions of source code must retain the above copyright
 *   notice, this list of conditions and the following disclaimer.
 * - Redistributions in binary form must reproduce the above
 *   copyright notice, this list of conditions and the following disclaimer
 *   in the documentation and/or other materials provided with the
 *   distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 * You can contact the author at :
 * - LZ4 homepage : http://www.lz4.org
 * - LZ4 source repository : https://github.com/lz4/lz4
 */

#include <limits.h>
#ifdef _MSC_VER
#  pragma warning(disable : 4127)   /* conditional expression is constant */
#endif

/* 1 : LZ4F_compressFrame() takes its compression state from the heap instead of the stack */
#ifndef LZ4F_HEAPMODE
#  define LZ4F_HEAPMODE 0
#endif

/* 1 : worker threads (pthread or Windows threads) serve LZ4F_preferences_t.nbWorkers ;
 * 0 : the calling thread processes jobs alone, with the same output */
#ifndef LZ4F_MULTITHREAD
#  define LZ4F_MULTITHREAD 0
#endif
#if (defined(LZ4_FREESTANDING) && (LZ4_FREESTANDING == 1)) \
 || (defined(__MINGW32__) && !defined(__MINGW64_VERSION_MAJOR))   /* MinGW.org lacks condition variables */
#  undef  LZ4F_MULTITHREAD
#  define LZ4F_MULTITHREAD 0
#endif

#ifndef LZ4F_STATIC_LINKING_ONLY
#  define LZ4F_STATIC_LINKING_ONLY
#endif
#include "lz4frame.h"
#ifndef LZ4_STATIC_LINKING_ONLY
#  define LZ4_STATIC_LINKING_ONLY
#endif
#include "lz4.h"
#ifndef LZ4_HC_STATIC_LINKING_ONLY
#  define LZ4_HC_STATIC_LINKING_ONLY
#endif
#include "lz4hc.h"
#ifndef XXH_STATIC_LINKING_ONLY
#  define XXH_STATIC_LINKING_ONLY
#endif
#include "xxhash.h"


/* ---   Memory   --- */
#if !defined(LZ4_FREESTANDING) || (LZ4_FREESTANDING != 1)
#  include <string.h>
#endif
#ifdef LZ4_memcpy
#  define LZ4F_memcpy LZ4_memcpy
#else
#  define LZ4F_memcpy memcpy
#endif
#ifdef LZ4_memmove
#  define LZ4F_memmove LZ4_memmove
#else
#  define LZ4F_memmove memmove
#endif
#ifdef LZ4_memset
#  define LZ4F_memset LZ4_memset
#else
#  define LZ4F_memset memset
#endif

/* allocator used where LZ4F_CustomMem names none */
#if defined(LZ4_USER_MEMORY_FUNCTIONS)
#  ifndef LZ4_SRC_INCLUDED   /* else lz4.c, earlier in this translation unit, declares them */
void* LZ4_malloc(size_t s);
void* LZ4_calloc(size_t n, size_t s);
void  LZ4_free(void* p);
#  endif
#  define LZ4F_STD_MALLOC(s) LZ4_malloc(s)
#  define LZ4F_STD_CALLOC(s) LZ4_calloc(1, (s))
#  define LZ4F_STD_FREE(p)   LZ4_free(p)
#elif defined(LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION)
#  define LZ4F_STD_MALLOC(s) NULL
#  define LZ4F_STD_CALLOC(s) NULL
#  define LZ4F_STD_FREE(p)   ((void)(p))
#else
#  include <stdlib.h>
#  define LZ4F_STD_MALLOC(s) malloc(s)
#  define LZ4F_STD_CALLOC(s) calloc(1, (s))
#  define LZ4F_STD_FREE(p)   free(p)
#endif

static void* LZ4F_alloc(size_t size, LZ4F_CustomMem cmem)
{
    if (cmem.customAlloc) return cmem.customAlloc(cmem.opaqueState, size);
    return LZ4F_STD_MALLOC(size);
}

static void* LZ4F_zalloc(size_t size, LZ4F_CustomMem cmem)
{
    void* p;
    if (cmem.customCalloc) return cmem.customCalloc(cmem.opaqueState, size);
    if (!cmem.customAlloc) return LZ4F_STD_CALLOC(size);
    p = cmem.customAlloc(cmem.opaqueState, size);
    if (p) LZ4F_memset(p, 0, size);
    return p;
}

static void LZ4F_release(void* p, LZ4F_CustomMem cmem)
{
    if (!p) return;
    if (cmem.customFree) cmem.customFree(cmem.opaqueState, p);
    else LZ4F_STD_FREE(p);
}

#if defined(LZ4_DEBUG) && (LZ4_DEBUG>=1)
#  include <assert.h>
#elif !defined(assert)
#  define assert(condition) ((void)0)
#endif


/* ---   Types, constants, small helpers   --- */
typedef unsigned char LZ4F_byte;
typedef unsigned long long LZ4F_u64;

#define LZ4F_64KB ((size_t)64 << 10)
#define LZ4F_BH   ((size_t)LZ4F_BLOCK_HEADER_SIZE)
#define LZ4F_CRC  ((size_t)LZ4F_BLOCK_CHECKSUM_SIZE)
#define LZ4F_STORED_FLAG 0x80000000U
#define LZ4F_LOWEST(a,b) ((a) < (b) ? (a) : (b))

#define LZ4F_ERR(name) ((size_t)-(ptrdiff_t)LZ4F_ERROR_##name)

static unsigned LZ4F_get32(const void* src)
{
    const LZ4F_byte* const p = (const LZ4F_byte*)src;
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static void LZ4F_put32(void* dst, unsigned v)
{
    LZ4F_byte* const p = (LZ4F_byte*)dst;
    int n;
    for (n = 0; n < 4; n++) p[n] = (LZ4F_byte)(v >> (8*n));
}

static LZ4F_byte LZ4F_headerChecksum(const void* descriptor, size_t size)
{
    return (LZ4F_byte)(XXH32(descriptor, size, 0) >> 8);
}

struct LZ4F_CDict_s {
    LZ4F_CustomMem cmem;
    void* content;
    LZ4_stream_t* fast;
    LZ4_streamHC_t* hc;
};

typedef enum { LZ4F_noState = 0, LZ4F_fastState, LZ4F_hcState } LZ4F_stateType;

struct LZ4F_mt_s;

struct LZ4F_cctx_s {
    LZ4F_CustomMem cmem;
    LZ4F_preferences_t prefs;
    unsigned version;
    unsigned stage;        /* 0 : no frame ; 1 : frame in progress ; 2 : LZ4F_compressEnd() started */
    unsigned flushStage;   /* 0 : none ; 1 : blocks being emitted ; 2 : footer being emitted ; 3 : footer emitted */
    const LZ4F_CDict* cdict;
    size_t blockSize;
    LZ4F_byte* buf;        /* single-threaded mode : history of linked blocks, then buffered input */
    size_t bufCapacity;
    LZ4F_byte* in;         /* buffered input, within buf */
    size_t inSize;
    LZ4F_u64 totalIn;
    XXH32_state_t xxh;
    void* state;           /* LZ4_stream_t or extended LZ4_streamHC_t */
    LZ4F_stateType stateAlloc;   /* what state is large enough for */
    LZ4F_stateType stateType;    /* what state is initialized as */
    int raw;               /* buffered input is stored uncompressed */
    struct LZ4F_mt_s* mt;  /* kept across frames */
    int mtActive;          /* current frame is cut into jobs */
    const LZ4F_byte* pending;   /* output which did not fit into dstBuffer yet : within stageBuf, or footer */
    size_t pendingSize;
    LZ4F_byte* stageBuf;   /* one block */
    size_t stageCapacity;
    LZ4F_byte footer[8];
    LZ4F_CDict rawDict;    /* dictionary of LZ4F_compressBegin_usingDict(), digested into rawFast or rawHC */
    LZ4_stream_t* rawFast;
    LZ4_streamHC_t* rawHC;
};

static void   LZ4F_mt_abort(struct LZ4F_mt_s* mt);
static size_t LZ4F_mt_begin(LZ4F_cctx* cctx);
static void   LZ4F_mt_free(struct LZ4F_mt_s* mt, LZ4F_CustomMem cmem);
static size_t LZ4F_mt_sizeof(const struct LZ4F_mt_s* mt);


/* ---   Errors, versions, sizes   --- */
#define LZ4F_ERROR_NAME(name) #name,
static const char* const LZ4F_errorNames[] = { LZ4F_LIST_ERRORS(LZ4F_ERROR_NAME) };

unsigned LZ4F_isError(LZ4F_errorCode_t code)
{
    return code > LZ4F_ERR(maxCode);
}

const char* LZ4F_getErrorName(LZ4F_errorCode_t code)
{
    if (!LZ4F_isError(code)) return "Unspecified error code";
    return LZ4F_errorNames[(size_t)0 - code];
}

LZ4F_errorCodes LZ4F_getErrorCode(size_t functionResult)
{
    if (!LZ4F_isError(functionResult)) return LZ4F_OK_NoError;
    return (LZ4F_errorCodes)((size_t)0 - functionResult);
}

/* the frame can't continue : its jobs are discarded, and operations fail until the next LZ4F_compressBegin() */
static void LZ4F_dropFrame(LZ4F_cctx* cctx)
{
    if (cctx->mtActive) LZ4F_mt_abort(cctx->mt);
    cctx->stage = 0;
}

unsigned LZ4F_getVersion(void) { return LZ4F_VERSION; }

int LZ4F_compressionLevel_max(void) { return LZ4HC_CLEVEL_MAX; }

size_t LZ4F_getBlockSize(LZ4F_blockSizeID_t blockSizeID)
{
    if (blockSizeID == LZ4F_default) blockSizeID = LZ4F_max64KB;
    if (blockSizeID < LZ4F_max64KB || blockSizeID > LZ4F_max4MB) return LZ4F_ERR(maxBlockSize_invalid);
    return LZ4F_64KB << (2 * ((int)blockSizeID - (int)LZ4F_max64KB));
}

/* 4 MB stands for an invalid id, in bounds */
static size_t LZ4F_blockSizeOrMax(const LZ4F_preferences_t* prefs)
{
    size_t const blockSize = LZ4F_getBlockSize(prefs ? prefs->frameInfo.blockSizeID : LZ4F_default);
    return LZ4F_isError(blockSize) ? LZ4F_64KB << 6 : blockSize;
}

/* @return : most bytes which @srcSize bytes can become as blocks of at most @blockSize bytes */
static size_t LZ4F_blocksBound(size_t srcSize, size_t blockSize, unsigned crcFlag)
{
    size_t const nbBlocks = srcSize / blockSize + (srcSize % blockSize != 0);
    return srcSize + nbBlocks * (LZ4F_BH + crcFlag * LZ4F_CRC);
}

static size_t LZ4F_footerBound(const LZ4F_preferences_t* prefs)
{
    return LZ4F_BH + prefs->frameInfo.contentChecksumFlag * LZ4F_CRC;
}

size_t LZ4F_compressFrameBound(size_t srcSize, const LZ4F_preferences_t* preferencesPtr)
{
    const LZ4F_frameInfo_t* const info = preferencesPtr ? &preferencesPtr->frameInfo : NULL;
    return LZ4F_HEADER_SIZE_MAX
         + LZ4F_blocksBound(srcSize, LZ4F_getBlockSize(info ? info->blockSizeID : LZ4F_default),
                            info ? (unsigned)info->blockChecksumFlag : 0)
         + LZ4F_BH + (info ? info->contentChecksumFlag * LZ4F_CRC : 0);
}


/* ---   Jobs of multi-threaded compression : sizes   --- */
#ifndef LZ4F_NBWORKERS_MAX
#  define LZ4F_NBWORKERS_MAX ((sizeof(size_t) >= 8) ? 1024u : 128u)
#endif
/* job slots per worker thread : jobs complete out of order, and are output in order */
#ifndef LZ4F_MT_SLOTS_PER_THREAD
#  define LZ4F_MT_SLOTS_PER_THREAD 2
#endif
/* input buffers beyond one per worker thread : at least the one being filled */
#ifndef LZ4F_MT_EXTRA_INBUFFS
#  define LZ4F_MT_EXTRA_INBUFFS 1
#endif

/* jobs are cut at fixed positions of the content, restarting at each flush : with linked blocks
 * each job starts a new stream from the 64 KB before it, so this size is part of what defines the output */
static size_t LZ4F_jobSize(size_t blockSize)
{
    if (blockSize >= LZ4F_MT_JOBSIZE) return blockSize;
    return LZ4F_MT_JOBSIZE - LZ4F_MT_JOBSIZE % blockSize;
}

unsigned LZ4F_getMaxNbWorkers(void)
{
#if LZ4F_MULTITHREAD
    return LZ4F_NBWORKERS_MAX;
#else
    return 0;
#endif
}

/* 1 : a frame with these preferences is cut into jobs.
 * Without threads, only linked blocks are : their output depends on it, the output of independent blocks does not. */
static int LZ4F_usesJobs(const LZ4F_preferences_t* prefs)
{
    if (!prefs->nbWorkers) return 0;
    if (prefs->frameInfo.blockMode == LZ4F_blockLinked) return 1;
    return LZ4F_MULTITHREAD && (prefs->frameInfo.blockMode == LZ4F_blockIndependent);
}

size_t LZ4F_compressBound(size_t srcSize, const LZ4F_preferences_t* preferencesPtr)
{
    size_t const blockSize = LZ4F_blockSizeOrMax(preferencesPtr);
    if (!preferencesPtr)
        return (srcSize / blockSize + 1) * (blockSize + LZ4F_BH + LZ4F_CRC) + LZ4F_BH + LZ4F_CRC;
    if (preferencesPtr->autoFlush) {
        /* + 1 : LZ4F_flush() and LZ4F_compressEnd() never fill such a buffer, which would ask for another invocation */
        return LZ4F_blocksBound(srcSize, LZ4F_getBlockSize(preferencesPtr->frameInfo.blockSizeID),
                                preferencesPtr->frameInfo.blockChecksumFlag)
             + LZ4F_footerBound(preferencesPtr) + (srcSize == 0);
    }
    if (LZ4F_usesJobs(preferencesPtr)) {
        /* an update only has to output a job to start another one while every slot is busy */
        size_t const jobSize = LZ4F_jobSize(blockSize);
        size_t const nbJobs = srcSize ? srcSize / jobSize + (srcSize % jobSize != 0) : 1;
        return nbJobs * LZ4F_blocksBound(jobSize, blockSize, preferencesPtr->frameInfo.blockChecksumFlag)
             + LZ4F_footerBound(preferencesPtr);
    }
    /* full blocks only, after up to blockSize-1 bytes already buffered */
    return (srcSize / blockSize + 1) * (blockSize + LZ4F_BH + preferencesPtr->frameInfo.blockChecksumFlag * LZ4F_CRC)
         + LZ4F_footerBound(preferencesPtr);
}


/* ---   Dictionaries   --- */
LZ4F_CDict* LZ4F_createCDict_advanced(LZ4F_CustomMem cmem, const void* dictBuffer, size_t dictSize)
{
    const char* dict = (const char*)dictBuffer;
    LZ4F_CDict* cdict;
    if (!dict) return NULL;
    cdict = (LZ4F_CDict*)LZ4F_alloc(sizeof(*cdict), cmem);
    if (!cdict) return NULL;
    if (dictSize > LZ4F_64KB) {
        dict += dictSize - LZ4F_64KB;
        dictSize = LZ4F_64KB;
    }
    cdict->cmem = cmem;
    cdict->content = LZ4F_alloc(dictSize, cmem);
    cdict->fast = (LZ4_stream_t*)LZ4F_alloc(sizeof(LZ4_stream_t), cmem);
    cdict->hc = (LZ4_streamHC_t*)LZ4F_alloc(sizeof(LZ4_streamHC_t), cmem);
    if (!cdict->content || !cdict->fast || !cdict->hc) {
        LZ4F_freeCDict(cdict);
        return NULL;
    }
    LZ4F_memcpy(cdict->content, dict, dictSize);
    LZ4_initStream(cdict->fast, sizeof(LZ4_stream_t));
    LZ4_loadDictSlow(cdict->fast, (const char*)cdict->content, (int)dictSize);
    LZ4_initStreamHC(cdict->hc, sizeof(LZ4_streamHC_t));
    LZ4_setCompressionLevel(cdict->hc, LZ4HC_CLEVEL_DEFAULT);   /* the level of its future frames is unknown */
    LZ4_loadDictHC(cdict->hc, (const char*)cdict->content, (int)dictSize);
    return cdict;
}

LZ4F_CDict* LZ4F_createCDict(const void* dictBuffer, size_t dictSize)
{
    return LZ4F_createCDict_advanced(LZ4F_defaultCMem, dictBuffer, dictSize);
}

void LZ4F_freeCDict(LZ4F_CDict* cdict)
{
    if (!cdict) return;
    LZ4F_release(cdict->content, cdict->cmem);
    LZ4F_release(cdict->fast, cdict->cmem);
    LZ4F_release(cdict->hc, cdict->cmem);
    LZ4F_release(cdict, cdict->cmem);
}

/* digests the dictionary in place (no copy) for the level of the current frame, into a state owned by cctx.
 * @return : cctx->rawDict, or NULL if allocation failed */
static const LZ4F_CDict* LZ4F_digestDict(LZ4F_cctx* cctx, const char* dict, size_t dictSize)
{
    LZ4F_CDict* const cdict = &cctx->rawDict;
    if (dictSize > LZ4F_64KB) {
        dict += dictSize - LZ4F_64KB;
        dictSize = LZ4F_64KB;
    }
    cdict->fast = NULL;
    cdict->hc = NULL;
    if (cctx->prefs.compressionLevel < LZ4HC_CLEVEL_MIN) {
        if (!cctx->rawFast) cctx->rawFast = (LZ4_stream_t*)LZ4F_alloc(sizeof(LZ4_stream_t), cctx->cmem);
        if (!cctx->rawFast) return NULL;
        LZ4_initStream(cctx->rawFast, sizeof(LZ4_stream_t));
        LZ4_loadDict(cctx->rawFast, dict, (int)dictSize);
        cdict->fast = cctx->rawFast;
    } else {
        if (!cctx->rawHC) cctx->rawHC = (LZ4_streamHC_t*)LZ4F_alloc(sizeof(LZ4_streamHC_t), cctx->cmem);
        if (!cctx->rawHC) return NULL;
        LZ4_initStreamHC(cctx->rawHC, sizeof(LZ4_streamHC_t));
        LZ4_setCompressionLevel(cctx->rawHC, cctx->prefs.compressionLevel);
        LZ4_loadDictHC(cctx->rawHC, dict, (int)dictSize);
        cdict->hc = cctx->rawHC;
    }
    return cdict;
}


/* ---   Compression context   --- */
LZ4F_cctx* LZ4F_createCompressionContext_advanced(LZ4F_CustomMem customMem, unsigned version)
{
    LZ4F_cctx* const cctx = (LZ4F_cctx*)LZ4F_zalloc(sizeof(LZ4F_cctx), customMem);
    if (cctx) {
        cctx->cmem = customMem;
        cctx->version = version;
    }
    return cctx;
}

LZ4F_errorCode_t LZ4F_createCompressionContext(LZ4F_cctx** cctxPtr, unsigned version)
{
    if (!cctxPtr) return LZ4F_ERR(parameter_null);
    *cctxPtr = LZ4F_createCompressionContext_advanced(LZ4F_defaultCMem, version);
    return *cctxPtr ? (size_t)LZ4F_OK_NoError : LZ4F_ERR(allocation_failed);
}

LZ4F_errorCode_t LZ4F_freeCompressionContext(LZ4F_cctx* cctx)
{
    if (cctx) {
        LZ4F_mt_free(cctx->mt, cctx->cmem);   /* first : jobs may still read the other buffers */
        LZ4F_release(cctx->state, cctx->cmem);
        LZ4F_release(cctx->buf, cctx->cmem);
        LZ4F_release(cctx->stageBuf, cctx->cmem);
        LZ4F_release(cctx->rawFast, cctx->cmem);
        LZ4F_release(cctx->rawHC, cctx->cmem);
        LZ4F_release(cctx, cctx->cmem);
    }
    return LZ4F_OK_NoError;
}

/* HC states are extended, so that levels >= 10 allocate nothing by themselves (worker threads never allocate) */
static size_t LZ4F_stateSize(LZ4F_stateType type)
{
    if (type == LZ4F_fastState) return sizeof(LZ4_stream_t);
    if (type == LZ4F_hcState) return LZ4_STREAMHC_EXTSIZE;
    return 0;
}

static void LZ4F_initState(void* state, LZ4F_stateType type, int level)
{
    if (type == LZ4F_fastState) {
        LZ4_initStream(state, sizeof(LZ4_stream_t));
    } else {
        LZ4_initStreamHC(state, LZ4_STREAMHC_EXTSIZE);
        LZ4_setCompressionLevel((LZ4_streamHC_t*)state, level);
    }
}

size_t LZ4F_cctx_size(const LZ4F_cctx* cctx)
{
    if (!cctx) return 0;
    return sizeof(*cctx) + cctx->bufCapacity + cctx->stageCapacity + LZ4F_stateSize(cctx->stateAlloc)
         + (cctx->rawFast ? sizeof(LZ4_stream_t) : 0) + (cctx->rawHC ? sizeof(LZ4_streamHC_t) : 0)
         + LZ4F_mt_sizeof(cctx->mt);
}

/* Starts a stream of linked blocks at the level of @prefs : from @cdict, or from the @dictSize bytes of history
 * at @dict (not both), or from nothing. Independent blocks start their own stream, see LZ4F_lz4Block(). */
static void LZ4F_startStream(void* state, const LZ4F_preferences_t* prefs,
                             const LZ4F_CDict* cdict, const void* dict, size_t dictSize)
{
    int const level = prefs->compressionLevel;
    int const linked = (prefs->frameInfo.blockMode == LZ4F_blockLinked);
    if (level < LZ4HC_CLEVEL_MIN) {
        LZ4_stream_t* const s = (LZ4_stream_t*)state;
        if (linked) {
            if (cdict) {
                LZ4_resetStream_fast(s);
                LZ4_attach_dictionary(s, cdict->fast);
            } else {
                LZ4_initStream(s, sizeof(LZ4_stream_t));
            }
        }
        if (dict) LZ4_loadDict(s, (const char*)dict, (int)dictSize);
    } else {
        LZ4_streamHC_t* const s = (LZ4_streamHC_t*)state;
        if (linked) {
            LZ4_resetStreamHC_fast(s, level);
            if (cdict) LZ4_attach_HC_dictionary(s, cdict->hc);
        }
        LZ4_favorDecompressionSpeed(s, (int)prefs->favorDecSpeed);
        if (dict) LZ4_loadDictHC(s, (const char*)dict, (int)dictSize);
    }
}

/* one LZ4 block : linked blocks continue the stream of @state, independent ones start from @cdict (or nothing).
 * @return : compressed size, 0 if it doesn't fit */
static int LZ4F_lz4Block(void* state, const LZ4F_preferences_t* prefs, const LZ4F_CDict* cdict,
                         const char* src, int srcSize, char* dst, int dstCapacity)
{
    int const level = prefs->compressionLevel;
    int const linked = (prefs->frameInfo.blockMode != LZ4F_blockIndependent);
    if (level < LZ4HC_CLEVEL_MIN) {
        LZ4_stream_t* const s = (LZ4_stream_t*)state;
        /* levels below 0 : acceleration 1 - level, capped before the subtraction could overflow */
        int const acceleration = (level >= 0) ? 1
                               : (level < 1 - LZ4_ACCELERATION_MAX) ? LZ4_ACCELERATION_MAX : 1 - level;
        if (!linked) {
            if (!cdict) return LZ4_compress_fast_extState_fastReset(state, src, dst, srcSize, dstCapacity, acceleration);
            LZ4_resetStream_fast(s);
            LZ4_attach_dictionary(s, cdict->fast);
        }
        return LZ4_compress_fast_continue(s, src, dst, srcSize, dstCapacity, acceleration);
    }
    {   LZ4_streamHC_t* const s = (LZ4_streamHC_t*)state;
        if (!linked) {
            if (!cdict) return LZ4_compress_HC_extStateHC_fastReset(state, src, dst, srcSize, dstCapacity, level);
            LZ4_resetStreamHC_fast(s, level);
            LZ4_attach_HC_dictionary(s, cdict->hc);
        }
        return LZ4_compress_HC_continue(s, src, dst, srcSize, dstCapacity);
    }
}

/* One block of the frame : header, data (stored as it is when @raw, or when compression saves nothing), checksum.
 * @return : its size, or an error code if it doesn't fit ; LZ4F_blocksBound() always fits */
static size_t LZ4F_makeBlock(void* dst, size_t dstCapacity, const void* src, size_t srcSize,
                             void* state, const LZ4F_preferences_t* prefs, const LZ4F_CDict* cdict, int raw)
{
    LZ4F_byte* const header = (LZ4F_byte*)dst;
    LZ4F_byte* const data = header + LZ4F_BH;
    size_t const crcSize = prefs->frameInfo.blockChecksumFlag * LZ4F_CRC;
    size_t room, cSize = 0;
    if (dstCapacity <= LZ4F_BH + crcSize) return LZ4F_ERR(dstCapacity_tooSmall);
    room = dstCapacity - LZ4F_BH - crcSize;
    if (!raw) {
        size_t const worthIt = (srcSize > 1) ? srcSize - 1 : 1;
        cSize = (size_t)LZ4F_lz4Block(state, prefs, cdict, (const char*)src, (int)srcSize,
                                      (char*)data, (int)LZ4F_LOWEST(worthIt, room));
    }
    if (cSize == 0 || cSize >= srcSize) {
        if (room < srcSize) return LZ4F_ERR(dstCapacity_tooSmall);
        cSize = srcSize;
        LZ4F_put32(header, (unsigned)cSize | LZ4F_STORED_FLAG);
        LZ4F_memcpy(data, src, srcSize);
    } else {
        LZ4F_put32(header, (unsigned)cSize);
    }
    if (crcSize) LZ4F_put32(data + cSize, XXH32(data, cSize, 0));
    return LZ4F_BH + cSize + crcSize;
}

/* @src as blocks of @blockSize bytes, the last one possibly shorter.
 * @return : their total size, or an error code if they don't fit */
static size_t LZ4F_makeBlocks(void* dst, size_t dstCapacity, const void* src, size_t srcSize, size_t blockSize,
                              void* state, const LZ4F_preferences_t* prefs, const LZ4F_CDict* cdict, int raw)
{
    const LZ4F_byte* ip = (const LZ4F_byte*)src;
    LZ4F_byte* const out = (LZ4F_byte*)dst;
    size_t pos = 0;
    while (srcSize) {
        size_t const size = LZ4F_LOWEST(srcSize, blockSize);
        size_t const written = LZ4F_makeBlock(out + pos, dstCapacity - pos, ip, size, state, prefs, cdict, raw);
        if (LZ4F_isError(written)) return written;
        pos += written;
        ip += size;
        srcSize -= size;
    }
    return pos;
}

static size_t LZ4F_begin(LZ4F_cctx* cctx, void* dstBuffer, size_t dstCapacity,
                         const void* dict, size_t dictSize, const LZ4F_CDict* cdict,
                         const LZ4F_preferences_t* prefsPtr)
{
    LZ4F_preferences_t const noPrefs = LZ4F_INIT_PREFERENCES;
    LZ4F_byte* const dst = (LZ4F_byte*)dstBuffer;
    LZ4F_frameInfo_t* const info = &cctx->prefs.frameInfo;
    LZ4F_stateType stateType;
    size_t pos = 4;
    size_t bufNeeded;
    int linked, jobs;

    /* arguments are checked before anything changes : a frame in progress survives their rejection */
    if (!prefsPtr) prefsPtr = &noPrefs;
    if (dstCapacity < (size_t)LZ4F_HEADER_SIZE_MIN + (prefsPtr->frameInfo.contentSize ? 8 : 0)
                                                   + (prefsPtr->frameInfo.dictID ? 4 : 0))
        return LZ4F_ERR(dstCapacity_tooSmall);
    {   size_t const blockSize = LZ4F_getBlockSize(prefsPtr->frameInfo.blockSizeID);
        if (LZ4F_isError(blockSize)) return blockSize;
        if (dictSize > INT_MAX) return LZ4F_ERR(parameter_invalid);
        LZ4F_dropFrame(cctx);   /* its jobs end before cctx changes */
        cctx->blockSize = blockSize;
    }
    cctx->mtActive = 0;
    cctx->flushStage = 0;
    cctx->pendingSize = 0;
    LZ4F_memcpy(&cctx->prefs, prefsPtr, sizeof(cctx->prefs));   /* an assignment may call memcpy(), absent when freestanding */
    if (info->blockSizeID == LZ4F_default) info->blockSizeID = LZ4F_max64KB;
    linked = (info->blockMode == LZ4F_blockLinked);
    jobs = LZ4F_usesJobs(&cctx->prefs);

    stateType = (cctx->prefs.compressionLevel < LZ4HC_CLEVEL_MIN) ? LZ4F_fastState : LZ4F_hcState;
    if (LZ4F_stateSize(cctx->stateAlloc) < LZ4F_stateSize(stateType)) {
        LZ4F_release(cctx->state, cctx->cmem);
        cctx->stateAlloc = LZ4F_noState;
        cctx->stateType = LZ4F_noState;
        cctx->state = LZ4F_alloc(LZ4F_stateSize(stateType), cctx->cmem);
        if (!cctx->state) return LZ4F_ERR(allocation_failed);
        cctx->stateAlloc = stateType;
    }
    if (cctx->stateType != stateType) {
        LZ4F_initState(cctx->state, stateType, cctx->prefs.compressionLevel);
        cctx->stateType = stateType;
    }

    /* A raw dictionary serves every independent block, or every job, like a CDict.
     * Single-threaded linked blocks have it as history instead, in front of buffered input (below). */
    if (dict && (!linked || jobs)) {
        cdict = LZ4F_digestDict(cctx, (const char*)dict, dictSize);
        if (!cdict) return LZ4F_ERR(allocation_failed);
        dict = NULL;
    }

    /* jobs have their own buffers ; else : a block of buffered input (none with autoFlush),
     * after 64 KB of history and up to 64 KB of short inputs (linked blocks) */
    bufNeeded = jobs ? 0 : (cctx->prefs.autoFlush ? 0 : cctx->blockSize) + (linked ? 2 * LZ4F_64KB : 0);
    if (cctx->bufCapacity < bufNeeded) {
        cctx->bufCapacity = 0;
        LZ4F_release(cctx->buf, cctx->cmem);
        cctx->buf = (LZ4F_byte*)LZ4F_alloc(bufNeeded, cctx->cmem);
        if (!cctx->buf) return LZ4F_ERR(allocation_failed);
        cctx->bufCapacity = bufNeeded;
    }
    cctx->in = cctx->buf;
    cctx->inSize = 0;
    if (dict) {
        if (dictSize > LZ4F_64KB) {
            dict = (const LZ4F_byte*)dict + (dictSize - LZ4F_64KB);
            dictSize = LZ4F_64KB;
        }
        LZ4F_memcpy(cctx->buf, dict, dictSize);
        dict = cctx->buf;
        cctx->in += dictSize;
    }
    (void)XXH32_reset(&cctx->xxh, 0);
    cctx->totalIn = 0;
    cctx->cdict = cdict;
    cctx->raw = 0;
    LZ4F_startStream(cctx->state, &cctx->prefs, cdict, dict, dictSize);

    LZ4F_put32(dst, LZ4F_MAGICNUMBER);
    dst[pos++] = (LZ4F_byte)( (1 << 6)   /* version */
                            + ((info->blockMode & 1) << 5)
                            + ((info->blockChecksumFlag & 1) << 4)
                            + (info->contentSize ? 8 : 0)
                            + ((info->contentChecksumFlag & 1) << 2)
                            +  (info->dictID != 0) );
    dst[pos++] = (LZ4F_byte)((info->blockSizeID & 7) << 4);
    if (info->contentSize) {
        LZ4F_put32(dst + pos, (unsigned)info->contentSize);
        LZ4F_put32(dst + pos + 4, (unsigned)(info->contentSize >> 32));
        pos += 8;
    }
    if (info->dictID) {
        LZ4F_put32(dst + pos, info->dictID);
        pos += 4;
    }
    dst[pos] = LZ4F_headerChecksum(dst + 4, pos - 4);
    pos++;

    if (jobs) {
        size_t const r = LZ4F_mt_begin(cctx);
        if (LZ4F_isError(r)) return r;
    }
    cctx->stage = 1;
    return pos;
}

size_t LZ4F_compressBegin(LZ4F_cctx* cctx, void* dstBuffer, size_t dstCapacity,
                          const LZ4F_preferences_t* prefsPtr)
{
    return LZ4F_begin(cctx, dstBuffer, dstCapacity, NULL, 0, NULL, prefsPtr);
}

size_t LZ4F_compressBegin_usingDict(LZ4F_cctx* cctx, void* dstBuffer, size_t dstCapacity,
                                    const void* dictBuffer, size_t dictSize,
                                    const LZ4F_preferences_t* prefsPtr)
{
    return LZ4F_begin(cctx, dstBuffer, dstCapacity, dictBuffer, dictSize, NULL, prefsPtr);
}

size_t LZ4F_compressBegin_usingCDict(LZ4F_cctx* cctx, void* dstBuffer, size_t dstCapacity,
                                     const LZ4F_CDict* cdict,
                                     const LZ4F_preferences_t* prefsPtr)
{
    return LZ4F_begin(cctx, dstBuffer, dstCapacity, NULL, 0, cdict, prefsPtr);
}


/* ---   Single-threaded streaming   --- */

/* moves the history of the stream (up to 64 KB) to the start of buf : buffered input goes after it */
static void LZ4F_saveHistory(LZ4F_cctx* cctx)
{
    int const saved = (cctx->prefs.compressionLevel < LZ4HC_CLEVEL_MIN)
                    ? LZ4_saveDict((LZ4_stream_t*)cctx->state, (char*)cctx->buf, (int)LZ4F_64KB)
                    : LZ4_saveDictHC((LZ4_streamHC_t*)cctx->state, (char*)cctx->buf, (int)LZ4F_64KB);
    cctx->in = cctx->buf + saved;
}

static size_t LZ4F_copyPending(LZ4F_cctx* cctx, LZ4F_byte* dst, size_t room)
{
    size_t const n = LZ4F_LOWEST(cctx->pendingSize, room);
    if (n) LZ4F_memcpy(dst, cctx->pending, n);
    cctx->pending += n;
    cctx->pendingSize -= n;
    return n;
}

/* buffered input becomes a block. @return : its size, or an error code (the frame is dropped) */
static size_t LZ4F_flushBuffered(LZ4F_cctx* cctx, void* dst, size_t dstCapacity)
{
    size_t written;
    if (!cctx->inSize) return 0;
    written = LZ4F_makeBlock(dst, dstCapacity, cctx->in, cctx->inSize,
                             cctx->state, &cctx->prefs, cctx->cdict, cctx->raw);
    if (LZ4F_isError(written)) {
        LZ4F_dropFrame(cctx);
        return written;
    }
    if (cctx->prefs.frameInfo.blockMode == LZ4F_blockLinked) cctx->in += cctx->inSize;
    cctx->inSize = 0;
    if (cctx->in + cctx->blockSize > cctx->buf + cctx->bufCapacity) LZ4F_saveHistory(cctx);
    return written;
}

static size_t LZ4F_fail(LZ4F_cctx* cctx, size_t errorCode)
{
    LZ4F_dropFrame(cctx);
    return errorCode;
}

/* Input completes the buffered block ; then full blocks (with autoFlush : everything) are compressed
 * straight from srcBuffer, and the rest is buffered. */
static size_t LZ4F_st_update(LZ4F_cctx* cctx, void* dstBuffer, size_t dstCapacity,
                             const void* srcBuffer, size_t srcSize,
                             const LZ4F_compressOptions_t* options, int raw)
{
    size_t const blockSize = cctx->blockSize;
    int const linked = (cctx->prefs.frameInfo.blockMode == LZ4F_blockLinked);
    const LZ4F_byte* ip = (const LZ4F_byte*)srcBuffer;
    size_t left = srcSize;
    LZ4F_byte* const dst = (LZ4F_byte*)dstBuffer;
    size_t pos, written, direct;
    int fromSrc = 0;   /* the last block was compressed from srcBuffer : the stream refers to it */

    if (cctx->stage != 1) return LZ4F_ERR(compressionState_uninitialized);

    /* what an incomplete LZ4F_flush() left comes first, whole */
    cctx->flushStage = 0;
    if (cctx->pendingSize > dstCapacity) return LZ4F_fail(cctx, LZ4F_ERR(dstCapacity_tooSmall));
    pos = LZ4F_copyPending(cctx, dst, dstCapacity);

    if (cctx->raw != raw) {
        written = LZ4F_flushBuffered(cctx, dst + pos, dstCapacity - pos);
        if (LZ4F_isError(written)) return written;
        pos += written;
        cctx->raw = raw;
        /* the decoder's history will hold stored data which the stream never saw : it restarts from nothing */
        if (raw && linked) LZ4F_startStream(cctx->state, &cctx->prefs, NULL, NULL, 0);
    }

    if (cctx->inSize) {
        size_t const missing = blockSize - cctx->inSize;
        size_t const added = LZ4F_LOWEST(missing, left);
        LZ4F_memcpy(cctx->in + cctx->inSize, ip, added);
        cctx->inSize += added;
        ip += added;
        left -= added;
        if (added == missing) {
            written = LZ4F_makeBlock(dst + pos, dstCapacity - pos, cctx->in, blockSize,
                                     cctx->state, &cctx->prefs, cctx->cdict, raw);
            if (LZ4F_isError(written)) return LZ4F_fail(cctx, written);
            pos += written;
            if (linked) cctx->in += blockSize;
            cctx->inSize = 0;
        }
    }

    direct = cctx->prefs.autoFlush ? left : left - left % blockSize;
    if (direct) {
        if (cctx->prefs.autoFlush && linked && !options->stableSrc && !raw && direct < LZ4F_64KB) {
            /* A short unstable input would be the only history left to next blocks if compressed in place :
             * it is compressed after the saved history instead, which stays whole. */
            if (cctx->in + direct > cctx->buf + cctx->bufCapacity) LZ4F_saveHistory(cctx);
            LZ4F_memcpy(cctx->in, ip, direct);
            written = LZ4F_makeBlock(dst + pos, dstCapacity - pos, cctx->in, direct,
                                     cctx->state, &cctx->prefs, cctx->cdict, raw);
            cctx->in += direct;
        } else {
            written = LZ4F_makeBlocks(dst + pos, dstCapacity - pos, ip, direct, blockSize,
                                      cctx->state, &cctx->prefs, cctx->cdict, raw);
            fromSrc = 1;
        }
        if (LZ4F_isError(written)) return LZ4F_fail(cctx, written);
        pos += written;
        ip += direct;
        left -= direct;
    }

    if (linked && fromSrc) {
        if (options->stableSrc) cctx->in = cctx->buf;   /* history stays within srcBuffer */
        else LZ4F_saveHistory(cctx);
    }
    if (!cctx->prefs.autoFlush && (cctx->in + blockSize > cctx->buf + cctx->bufCapacity))
        LZ4F_saveHistory(cctx);   /* room for the next block */

    if (left) {
        LZ4F_memcpy(cctx->in, ip, left);
        cctx->inSize = left;
    }
    if (cctx->prefs.frameInfo.contentChecksumFlag == LZ4F_contentChecksumEnabled)
        (void)XXH32_update(&cctx->xxh, srcBuffer, srcSize);
    cctx->totalIn += srcSize;
    return pos;
}


/* ---   Multi-threaded compression   ---
 * With nbWorkers >= 1, content is cut into jobs (LZ4F_jobSize()), compressed by worker threads kept within the
 * context, and output in order by the calling thread, which also allocates everything (LZ4F_CustomMem needs no
 * thread safety). With a content checksum, one more thread hashes jobs in order. */

typedef struct {
    const LZ4F_byte* src;   /* content ; its prefixSize bytes of history lie right before */
    size_t srcSize;
    size_t prefixSize;
    LZ4F_byte* inBuf;       /* holds history and content when they are copied ; NULL when read in place */
    LZ4F_byte* out;
    size_t cSize;           /* size of the blocks within out, or error code */
    int raw;
    int todo;               /* tasks left : compression, hashing (guarded by lock) */
} LZ4F_job;

#if LZ4F_MULTITHREAD

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
   /* condition variables need the Windows Vista API */
#  if !defined(_WIN32_WINNT) || (_WIN32_WINNT < 0x0600)
#    if defined(_WINDOWS_)
#      error "LZ4F_MULTITHREAD requires Windows Vista API : define _WIN32_WINNT >= 0x0600 before including <windows.h>, or disable LZ4F_MULTITHREAD"
#    endif
#    undef  _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
   typedef HANDLE             LZ4F_thread_t;
   typedef CRITICAL_SECTION   LZ4F_mutex_t;
   typedef CONDITION_VARIABLE LZ4F_cond_t;
#  define LZ4F_mutex_init(m)     (InitializeCriticalSection(m), 0)
#  define LZ4F_mutex_destroy(m)  DeleteCriticalSection(m)
#  define LZ4F_mutex_lock(m)     EnterCriticalSection(m)
#  define LZ4F_mutex_unlock(m)   LeaveCriticalSection(m)
#  define LZ4F_cond_init(c)      (InitializeConditionVariable(c), 0)
#  define LZ4F_cond_destroy(c)   ((void)(c))
#  define LZ4F_cond_wait(c, m)   SleepConditionVariableCS((c), (m), INFINITE)
#  define LZ4F_cond_signal(c)    WakeConditionVariable(c)
#  define LZ4F_cond_broadcast(c) WakeAllConditionVariable(c)
#else
#  include <pthread.h>
#  include <signal.h>
   typedef pthread_t       LZ4F_thread_t;
   typedef pthread_mutex_t LZ4F_mutex_t;
   typedef pthread_cond_t  LZ4F_cond_t;
#  define LZ4F_mutex_init(m)     pthread_mutex_init((m), NULL)
#  define LZ4F_mutex_destroy(m)  pthread_mutex_destroy(m)
#  define LZ4F_mutex_lock(m)     pthread_mutex_lock(m)
#  define LZ4F_mutex_unlock(m)   pthread_mutex_unlock(m)
#  define LZ4F_cond_init(c)      pthread_cond_init((c), NULL)
#  define LZ4F_cond_destroy(c)   pthread_cond_destroy(c)
#  define LZ4F_cond_wait(c, m)   pthread_cond_wait((c), (m))
#  define LZ4F_cond_signal(c)    pthread_cond_signal(c)
#  define LZ4F_cond_broadcast(c) pthread_cond_broadcast(c)
   /* Threads of the library leave process-directed signals to the application, except faults :
    * a blocked fault would kill the process without running the application's handler. */
#  if defined(SIG_SETMASK) && (!defined(_POSIX_C_SOURCE) || (_POSIX_C_SOURCE >= 199506L))
#    define LZ4F_MT_BLOCK_SIGNALS 1
#  else
#    define LZ4F_MT_BLOCK_SIGNALS 0
#  endif
#endif

/* compression uses large stack buffers, default thread stacks can be small */
#define LZ4F_MT_STACKSIZE ((size_t)1 << 20)

typedef struct { struct LZ4F_mt_s* mt; unsigned id; } LZ4F_worker;   /* id 0 : hashing thread */

#  define LZ4F_LOCK(mt)   LZ4F_mutex_lock(&(mt)->lock)
#  define LZ4F_UNLOCK(mt) LZ4F_mutex_unlock(&(mt)->lock)
#  define LZ4F_WAIT(mt)   LZ4F_cond_wait(&(mt)->done, &(mt)->lock)
#else
#  define LZ4F_LOCK(mt)   ((void)(mt))
#  define LZ4F_UNLOCK(mt) ((void)(mt))
#  define LZ4F_WAIT(mt)   break   /* jobs complete when submitted */
#endif

typedef struct LZ4F_mt_s {
    LZ4F_job* jobs;         /* ring */
    unsigned nbSlots;
    unsigned first;         /* oldest submitted job */
    unsigned count;         /* submitted jobs, not entirely output yet */
    int filling;            /* the slot after them holds a job being filled */
    size_t emitted;         /* bytes of the oldest job already output */
    void** states;          /* LZ4 state of each worker ; [0] : the one of cctx, for jobs run by the calling thread */
    unsigned nbStates;
    LZ4F_stateType statesType;
    LZ4F_byte** inFree;     /* input buffers which no job holds */
    unsigned nbInFree;
    unsigned nbIn;          /* input buffers allocated */
    unsigned maxIn;
    size_t inCapacity;
    size_t outCapacity;
    LZ4F_byte* history;     /* last 64 KB of submitted content (linked blocks) */
    size_t historySize;
    const LZ4F_byte* stableEnd;   /* end of the previous input, when it stays readable (LZ4F_srcStableUntilFlush) */
    size_t stableRun;       /* readable bytes right before stableEnd, up to 64 KB */
    unsigned maxThreads;    /* worker threads this context may start ; 0 without multi-threading support */
    unsigned nbThreads;     /* started so far : more start when jobs wait */
    /* current frame */
    const LZ4F_preferences_t* prefs;
    const LZ4F_CDict* cdict;
    size_t blockSize;
    size_t jobSize;
    XXH32_state_t* xxh;     /* content checksum, fed with jobs in order ; NULL : none */
#if LZ4F_MULTITHREAD
    LZ4F_mutex_t lock;
    LZ4F_cond_t wake[2];    /* to worker threads [0], to the hashing thread [1] : job queued, or shutdown */
    LZ4F_cond_t done;       /* to the calling thread : a job completed */
    LZ4F_thread_t* threads; /* [0] : hashing thread ; [id] : worker ; NULL : lock and conditions don't exist */
    LZ4F_worker* workers;
    int hasher;             /* hashing thread started ; else the calling thread hashes */
    unsigned queued[2];     /* jobs waiting for a worker [0], for the hashing thread [1] : the last submitted ones */
    unsigned next[2];       /* slot of the first of them */
    unsigned busy;          /* workers compressing */
    int shutdown;
    int cancel;             /* frame dropped : its queued jobs complete without being processed */
#endif
} LZ4F_mt;

/* Linked blocks : the job starts a stream from the history before it, or from the dictionary when there is none
 * (start of frame). Independent blocks : each one uses the dictionary. */
static size_t LZ4F_compressJob(const LZ4F_mt* mt, void* state, const LZ4F_job* job)
{
    if (!job->raw) {
        if (job->prefixSize) LZ4F_startStream(state, mt->prefs, NULL, job->src - job->prefixSize, job->prefixSize);
        else LZ4F_startStream(state, mt->prefs, mt->cdict, NULL, 0);
    }
    return LZ4F_makeBlocks(job->out, mt->outCapacity, job->src, job->srcSize, mt->blockSize,
                           state, mt->prefs, mt->cdict, job->raw);
}

#if LZ4F_MULTITHREAD

static void LZ4F_threadLoop(LZ4F_worker* w)
{
    LZ4F_mt* const mt = w->mt;
    int const q = (w->id == 0);
    LZ4F_mutex_lock(&mt->lock);
    for (;;) {
        LZ4F_job* job;
        int cancel;
        while (!mt->queued[q] && !mt->shutdown) LZ4F_cond_wait(&mt->wake[q], &mt->lock);
        if (!mt->queued[q]) break;
        job = mt->jobs + mt->next[q];
        mt->next[q] = (mt->next[q] + 1) % mt->nbSlots;
        mt->queued[q]--;
        if (!q) mt->busy++;
        cancel = mt->cancel;
        LZ4F_mutex_unlock(&mt->lock);
        if (q) {
            if (!cancel) (void)XXH32_update(mt->xxh, job->src, job->srcSize);
        } else {
            job->cSize = cancel ? 0 : LZ4F_compressJob(mt, mt->states[w->id], job);
        }
        LZ4F_mutex_lock(&mt->lock);
        if (!q) mt->busy--;
        if (--job->todo == 0) LZ4F_cond_broadcast(&mt->done);
    }
    LZ4F_mutex_unlock(&mt->lock);
}

#if defined(_WIN32)
static DWORD WINAPI LZ4F_threadMain(LPVOID arg)
{
    LZ4F_threadLoop((LZ4F_worker*)arg);
    return 0;
}
#else
static void* LZ4F_threadMain(void* arg)
{
    LZ4F_threadLoop((LZ4F_worker*)arg);
    return NULL;
}
#endif

/* @return : 1 if thread @id (0 : hashing thread) started */
static int LZ4F_startThread(LZ4F_mt* mt, unsigned id)
{
    int started;
    mt->workers[id].mt = mt;
    mt->workers[id].id = id;
#if defined(_WIN32)
    /* the stack size is reserved, and committed on demand */
    mt->threads[id] = CreateThread(NULL, LZ4F_MT_STACKSIZE, LZ4F_threadMain, &mt->workers[id],
                                   STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    started = (mt->threads[id] != NULL);
#else
    {   pthread_attr_t attr;
        int const attrOK = !pthread_attr_init(&attr);
        size_t stackSize;
#  if LZ4F_MT_BLOCK_SIGNALS
        sigset_t blocked, previous;
        sigfillset(&blocked);
        sigdelset(&blocked, SIGBUS);
        sigdelset(&blocked, SIGSEGV);
        sigdelset(&blocked, SIGFPE);
        sigdelset(&blocked, SIGILL);
        pthread_sigmask(SIG_SETMASK, &blocked, &previous);   /* inherited by the new thread */
#  endif
        if (attrOK && !pthread_attr_getstacksize(&attr, &stackSize) && (stackSize < LZ4F_MT_STACKSIZE))
            (void)pthread_attr_setstacksize(&attr, LZ4F_MT_STACKSIZE);
        started = !pthread_create(&mt->threads[id], attrOK ? &attr : NULL, LZ4F_threadMain, &mt->workers[id]);
#  if LZ4F_MT_BLOCK_SIGNALS
        pthread_sigmask(SIG_SETMASK, &previous, NULL);
#  endif
        if (attrOK) pthread_attr_destroy(&attr);
    }
#endif
    return started;
}

/* requires : no job in flight */
static void LZ4F_stopThreads(LZ4F_mt* mt, LZ4F_CustomMem cmem)
{
    unsigned id;
    if (!mt->threads) return;
    LZ4F_mutex_lock(&mt->lock);
    mt->shutdown = 1;
    LZ4F_cond_broadcast(&mt->wake[0]);
    LZ4F_cond_broadcast(&mt->wake[1]);
    LZ4F_mutex_unlock(&mt->lock);
    for (id = mt->hasher ? 0 : 1; id <= mt->nbThreads; id++) {
#if defined(_WIN32)
        WaitForSingleObject(mt->threads[id], INFINITE);   /* never returns under the loader lock */
        CloseHandle(mt->threads[id]);
#else
        pthread_join(mt->threads[id], NULL);
#endif
    }
    LZ4F_cond_destroy(&mt->done);
    LZ4F_cond_destroy(&mt->wake[1]);
    LZ4F_cond_destroy(&mt->wake[0]);
    LZ4F_mutex_destroy(&mt->lock);
    LZ4F_release(mt->threads, cmem);
    LZ4F_release(mt->workers, cmem);
    mt->threads = NULL;
    mt->workers = NULL;
    mt->maxThreads = mt->nbThreads = 0;
    mt->hasher = mt->shutdown = 0;
}

/* @return : 1 with one worker thread started, up to @nbWorkers later ; 0 if it failed */
static int LZ4F_setupThreads(LZ4F_mt* mt, unsigned nbWorkers, LZ4F_CustomMem cmem)
{
    mt->threads = (LZ4F_thread_t*)LZ4F_alloc((nbWorkers + 1) * sizeof(*mt->threads), cmem);
    mt->workers = (LZ4F_worker*)LZ4F_alloc((nbWorkers + 1) * sizeof(*mt->workers), cmem);
    if (mt->threads && mt->workers && !LZ4F_mutex_init(&mt->lock)) {
        if (!LZ4F_cond_init(&mt->wake[0])) {
            if (!LZ4F_cond_init(&mt->wake[1])) {
                if (!LZ4F_cond_init(&mt->done)) {
                    mt->maxThreads = nbWorkers;
                    mt->nbThreads = (unsigned)LZ4F_startThread(mt, 1);
                    if (mt->nbThreads) return 1;
                    LZ4F_stopThreads(mt, cmem);
                    return 0;
                }
                LZ4F_cond_destroy(&mt->wake[1]);
            }
            LZ4F_cond_destroy(&mt->wake[0]);
        }
        LZ4F_mutex_destroy(&mt->lock);
    }
    LZ4F_release(mt->threads, cmem);
    LZ4F_release(mt->workers, cmem);
    mt->threads = NULL;
    mt->workers = NULL;
    return 0;
}

#endif  /* LZ4F_MULTITHREAD */

static LZ4F_job* LZ4F_mt_slot(const LZ4F_mt* mt, unsigned n)   /* n-th submitted job ; n == count : the one being filled */
{
    return mt->jobs + (mt->first + n) % mt->nbSlots;
}

static int LZ4F_mt_isDone(LZ4F_mt* mt, const LZ4F_job* job)
{
    int done;
    LZ4F_LOCK(mt);
    done = !job->todo;
    LZ4F_UNLOCK(mt);
    return done;
}

static void LZ4F_mt_wait(LZ4F_mt* mt, const LZ4F_job* job)
{
    LZ4F_LOCK(mt);
    while (job->todo) { LZ4F_WAIT(mt); }
    LZ4F_UNLOCK(mt);
}

/* @return : 1 when worker @id has its LZ4 state */
static int LZ4F_mt_allocState(LZ4F_mt* mt, unsigned id, int level, LZ4F_CustomMem cmem)
{
    if (!mt->states[id]) {
        void* const state = LZ4F_alloc(LZ4F_stateSize(mt->statesType), cmem);
        if (!state) return 0;
        LZ4F_initState(state, mt->statesType, level);
        mt->states[id] = state;
    }
    return 1;
}

static void LZ4F_mt_addHistory(LZ4F_mt* mt, const LZ4F_byte* content, size_t size)
{
    size_t kept = 0;
    if (size < LZ4F_64KB) {
        kept = LZ4F_LOWEST(mt->historySize, LZ4F_64KB - size);
        LZ4F_memmove(mt->history, mt->history + mt->historySize - kept, kept);
    } else {
        content += size - LZ4F_64KB;
        size = LZ4F_64KB;
    }
    LZ4F_memcpy(mt->history + kept, content, size);
    mt->historySize = kept + size;
}

/* The job being filled goes to the worker threads, or runs right now (@here) with the state of cctx :
 * what a caller about to wait for every job does when no other job is in flight. Same output either way. */
static void LZ4F_mt_submit(LZ4F_mt* mt, LZ4F_CustomMem cmem, int here)
{
    unsigned const slot = (mt->first + mt->count) % mt->nbSlots;
    LZ4F_job* const job = mt->jobs + slot;
    int hashHere = (mt->xxh != NULL);
    mt->filling = 0;
    mt->count++;
#if LZ4F_MULTITHREAD
    {   int moreThreads = 0;
        LZ4F_mutex_lock(&mt->lock);
        job->todo = 1 + hashHere;
        if (!here) {
            if (mt->queued[0]++ == 0) mt->next[0] = slot;
            moreThreads = (mt->queued[0] > mt->nbThreads - mt->busy) && (mt->nbThreads < mt->maxThreads);
            LZ4F_cond_signal(&mt->wake[0]);
        }
        if (hashHere && mt->hasher) {
            if (mt->queued[1]++ == 0) mt->next[1] = slot;
            LZ4F_cond_signal(&mt->wake[1]);
            hashHere = 0;
        }
        LZ4F_mutex_unlock(&mt->lock);
        /* a failure (allocation, system limit) leaves compression to the threads already there */
        if (moreThreads && LZ4F_mt_allocState(mt, mt->nbThreads + 1, mt->prefs->compressionLevel, cmem)
                        && LZ4F_startThread(mt, mt->nbThreads + 1))
            mt->nbThreads++;
    }
#else
    (void)cmem;
    job->todo = 1 + hashHere;
    here = 1;
#endif
    if (here) {
        job->cSize = LZ4F_compressJob(mt, mt->states[0], job);
        LZ4F_LOCK(mt);
        job->todo--;
        LZ4F_UNLOCK(mt);
    }
    if (hashHere) {
        (void)XXH32_update(mt->xxh, job->src, job->srcSize);
        LZ4F_LOCK(mt);
        job->todo--;
        LZ4F_UNLOCK(mt);
    }
    if (mt->prefs->frameInfo.blockMode == LZ4F_blockLinked) LZ4F_mt_addHistory(mt, job->src, job->srcSize);
}

/* the oldest job leaves : its slot and its input buffer are free */
static void LZ4F_mt_retire(LZ4F_mt* mt)
{
    LZ4F_job* const job = mt->jobs + mt->first;
    if (job->inBuf) mt->inFree[mt->nbInFree++] = job->inBuf;
    job->inBuf = NULL;
    mt->first = (mt->first + 1) % mt->nbSlots;
    mt->count--;
    mt->emitted = 0;
}

/* @return : an input buffer, or NULL if allocation failed */
static LZ4F_byte* LZ4F_mt_takeInBuf(LZ4F_mt* mt, LZ4F_CustomMem cmem)
{
    LZ4F_byte* buf = NULL;
    if (mt->nbInFree) return mt->inFree[--mt->nbInFree];
    if (mt->nbIn < mt->nbThreads + LZ4F_MT_EXTRA_INBUFFS) {
        buf = (LZ4F_byte*)LZ4F_alloc(mt->inCapacity, cmem);
        if (buf) mt->nbIn++;
        return buf;
    }
    /* submitted jobs hold them all : the first one to complete gives its own */
    LZ4F_LOCK(mt);
    for (;;) {
        unsigned n;
        for (n = 0; (n < mt->count) && !buf; n++) {
            LZ4F_job* const job = LZ4F_mt_slot(mt, n);
            if (job->inBuf && !job->todo) {
                buf = job->inBuf;
                job->inBuf = NULL;
            }
        }
        if (buf) break;
        LZ4F_WAIT(mt);
    }
    LZ4F_UNLOCK(mt);
    return buf;
}

/* waits for the oldest job, and outputs what remains of it.
 * @return : nb of bytes written, or an error code : the job then stays, the caller drops the frame */
static size_t LZ4F_mt_emitOldest(LZ4F_mt* mt, LZ4F_byte* dst, size_t room)
{
    const LZ4F_job* const job = mt->jobs + mt->first;
    size_t size;
    LZ4F_mt_wait(mt, job);
    if (LZ4F_isError(job->cSize)) return job->cSize;
    size = job->cSize - mt->emitted;
    if (size > room) return LZ4F_ERR(dstCapacity_tooSmall);
    LZ4F_memcpy(dst, job->out + mt->emitted, size);
    LZ4F_mt_retire(mt);
    return size;
}

/* outputs jobs in order : every one (@all), or those already completed, as long as they fit (the rest waits) */
static size_t LZ4F_mt_emit(LZ4F_mt* mt, LZ4F_byte* dst, size_t room, int all)
{
    size_t pos = 0;
    while (mt->count) {
        const LZ4F_job* const job = mt->jobs + mt->first;
        size_t r;
        /* an error code doesn't fit either : it is reported when its job has to be output */
        if (!all && (!LZ4F_mt_isDone(mt, job) || (job->cSize - mt->emitted > room - pos))) break;
        r = LZ4F_mt_emitOldest(mt, dst + pos, room - pos);
        if (LZ4F_isError(r)) return r;
        pos += r;
    }
    return pos;
}

/* every job being completed : outputs them in order until @dst is full, the last one possibly in part */
static size_t LZ4F_mt_emitPartial(LZ4F_mt* mt, LZ4F_byte* dst, size_t room)
{
    size_t pos = 0;
    while (mt->count) {
        const LZ4F_job* const job = mt->jobs + mt->first;
        size_t n;
        if (LZ4F_isError(job->cSize)) return job->cSize;
        n = LZ4F_LOWEST(job->cSize - mt->emitted, room - pos);
        if (n) LZ4F_memcpy(dst + pos, job->out + mt->emitted, n);
        pos += n;
        mt->emitted += n;
        if (mt->emitted < job->cSize) break;
        LZ4F_mt_retire(mt);
    }
    return pos;
}

static void LZ4F_mt_setCancel(LZ4F_mt* mt, int cancel)
{
#if LZ4F_MULTITHREAD
    LZ4F_mutex_lock(&mt->lock);
    mt->cancel = cancel;
    LZ4F_mutex_unlock(&mt->lock);
#else
    (void)mt; (void)cancel;
#endif
}

/* discards the jobs of the frame : waits for those which started, the others don't run */
static void LZ4F_mt_abort(LZ4F_mt* mt)
{
    if (mt->count) {
        LZ4F_mt_setCancel(mt, 1);
        while (mt->count) {
            LZ4F_mt_wait(mt, mt->jobs + mt->first);
            LZ4F_mt_retire(mt);
        }
        LZ4F_mt_setCancel(mt, 0);
    }
    if (mt->filling) {
        mt->count = 1;   /* the job being filled leaves like a submitted one */
        LZ4F_mt_retire(mt);
    }
    mt->filling = 0;
    mt->stableEnd = NULL;
}

static void LZ4F_mt_freeStates(LZ4F_mt* mt, LZ4F_CustomMem cmem)
{
    unsigned n;
    for (n = 1; n < mt->nbStates; n++) LZ4F_release(mt->states[n], cmem);
    LZ4F_release(mt->states, cmem);
    mt->states = NULL;
    mt->nbStates = 0;
}

static void LZ4F_mt_freeJobs(LZ4F_mt* mt, LZ4F_CustomMem cmem)
{
    unsigned n;
    for (n = 0; n < mt->nbSlots; n++) LZ4F_release(mt->jobs[n].out, cmem);
    LZ4F_release(mt->jobs, cmem);
    mt->jobs = NULL;
    mt->nbSlots = 0;
}

/* requires : no job in flight, so that every buffer is free */
static void LZ4F_mt_freeInBufs(LZ4F_mt* mt, LZ4F_CustomMem cmem)
{
    assert(mt->nbInFree == mt->nbIn);
    while (mt->nbInFree) LZ4F_release(mt->inFree[--mt->nbInFree], cmem);
    LZ4F_release(mt->inFree, cmem);
    mt->inFree = NULL;
    mt->nbIn = mt->maxIn = 0;
}

static void LZ4F_mt_free(LZ4F_mt* mt, LZ4F_CustomMem cmem)
{
    if (!mt) return;
    LZ4F_mt_abort(mt);
#if LZ4F_MULTITHREAD
    LZ4F_stopThreads(mt, cmem);
#endif
    LZ4F_mt_freeStates(mt, cmem);
    LZ4F_mt_freeJobs(mt, cmem);
    LZ4F_mt_freeInBufs(mt, cmem);
    LZ4F_release(mt->history, cmem);
    LZ4F_release(mt, cmem);
}

static size_t LZ4F_mt_sizeof(const LZ4F_mt* mt)
{
    size_t size;
    unsigned n;
    if (!mt) return 0;
    size = sizeof(*mt) + LZ4F_64KB
         + mt->nbStates * sizeof(void*)
         + mt->nbSlots * sizeof(LZ4F_job)
         + mt->maxIn * sizeof(LZ4F_byte*) + mt->nbIn * mt->inCapacity;
#if LZ4F_MULTITHREAD
    if (mt->threads) size += (mt->maxThreads + 1) * (sizeof(*mt->threads) + sizeof(*mt->workers));
#endif
    for (n = 1; n < mt->nbStates; n++) if (mt->states[n]) size += LZ4F_stateSize(mt->statesType);
    for (n = 0; n < mt->nbSlots; n++) if (mt->jobs[n].out) size += mt->outCapacity;
    return size;
}

/* Prepares the resources of a frame cut into jobs : they stay within cctx for the next frames,
 * sized for the largest nb of threads, and allocated when first needed.
 * Requires cctx prepared by LZ4F_begin(), and no job in flight. @return : 0, or an error code */
static size_t LZ4F_mt_begin(LZ4F_cctx* cctx)
{
    LZ4F_CustomMem const cmem = cctx->cmem;
    size_t const jobSize = LZ4F_jobSize(cctx->blockSize);
    size_t const inCapacity = LZ4F_64KB + jobSize;
    size_t const outCapacity = LZ4F_blocksBound(jobSize, cctx->blockSize, 1);
    int const checksum = (cctx->prefs.frameInfo.contentChecksumFlag == LZ4F_contentChecksumEnabled);
    LZ4F_mt* mt = cctx->mt;
    unsigned nbSlots, maxIn, n;

    if (!mt) {
        mt = (LZ4F_mt*)LZ4F_zalloc(sizeof(*mt), cmem);
        if (!mt) return LZ4F_ERR(allocation_failed);
        mt->history = (LZ4F_byte*)LZ4F_alloc(LZ4F_64KB, cmem);
        if (!mt->history) {
            LZ4F_release(mt, cmem);
            return LZ4F_ERR(allocation_failed);
        }
        cctx->mt = mt;
    }

#if LZ4F_MULTITHREAD
    {   unsigned const maxWorkers = (unsigned)LZ4F_NBWORKERS_MAX;
        unsigned const nbWorkers = LZ4F_LOWEST(cctx->prefs.nbWorkers, maxWorkers);
        /* a frame needs one worker thread at least ; fewer threads than requested are kept as they are */
        if (!mt->threads || (mt->maxThreads != nbWorkers)) {
            LZ4F_stopThreads(mt, cmem);
            if (!LZ4F_setupThreads(mt, nbWorkers, cmem)) return LZ4F_ERR(allocation_failed);
        }
        if (checksum && !mt->hasher) mt->hasher = LZ4F_startThread(mt, 0);
    }
#endif
    nbSlots = mt->maxThreads ? mt->maxThreads * LZ4F_MT_SLOTS_PER_THREAD + 1 : 1;
    maxIn = mt->maxThreads + LZ4F_MT_EXTRA_INBUFFS;

    if ((mt->nbStates != mt->maxThreads + 1) || (mt->statesType != cctx->stateType)) {
        LZ4F_mt_freeStates(mt, cmem);
        mt->states = (void**)LZ4F_zalloc((mt->maxThreads + 1) * sizeof(void*), cmem);
        if (!mt->states) return LZ4F_ERR(allocation_failed);
        mt->nbStates = mt->maxThreads + 1;
        mt->statesType = cctx->stateType;
    }
    for (n = 1; n <= mt->nbThreads; n++)
        if (!LZ4F_mt_allocState(mt, n, cctx->prefs.compressionLevel, cmem)) return LZ4F_ERR(allocation_failed);
    mt->states[0] = cctx->state;

    if (mt->nbSlots != nbSlots) {
        LZ4F_mt_freeJobs(mt, cmem);
        mt->jobs = (LZ4F_job*)LZ4F_zalloc(nbSlots * sizeof(LZ4F_job), cmem);
        if (!mt->jobs) return LZ4F_ERR(allocation_failed);
        mt->nbSlots = nbSlots;
    }
    if (mt->outCapacity < outCapacity) {
        for (n = 0; n < nbSlots; n++) {
            LZ4F_release(mt->jobs[n].out, cmem);
            mt->jobs[n].out = NULL;
        }
        mt->outCapacity = outCapacity;
    }

    if ((mt->maxIn != maxIn) || (mt->inCapacity < inCapacity)) {
        LZ4F_mt_freeInBufs(mt, cmem);
        mt->inFree = (LZ4F_byte**)LZ4F_alloc(maxIn * sizeof(LZ4F_byte*), cmem);
        if (!mt->inFree) return LZ4F_ERR(allocation_failed);
        mt->maxIn = maxIn;
        mt->inCapacity = inCapacity;
    }

    mt->prefs = &cctx->prefs;
    mt->cdict = cctx->cdict;
    mt->blockSize = cctx->blockSize;
    mt->jobSize = jobSize;
    mt->xxh = checksum ? &cctx->xxh : NULL;
    mt->first = mt->count = 0;
    mt->filling = 0;
    mt->emitted = 0;
    mt->historySize = 0;
    mt->stableEnd = NULL;
    mt->stableRun = 0;
    cctx->mtActive = 1;
    return 0;
}

/* Input is copied into jobs, submitted when full ; or read in place when it stays readable until its job
 * completes : LZ4F_srcStableUntilFlush, or autoFlush, which waits for every job before returning.
 * A change of @raw submits the job being filled, so that blocks are cut as in single-threaded mode.
 * Output is only needed to start a job while every slot is busy ; with autoFlush, for everything. */
static size_t LZ4F_mt_update(LZ4F_cctx* cctx, void* dstBuffer, size_t dstCapacity,
                             const void* srcBuffer, size_t srcSize,
                             const LZ4F_compressOptions_t* options, int raw)
{
    LZ4F_mt* const mt = cctx->mt;
    LZ4F_CustomMem const cmem = cctx->cmem;
    const LZ4F_byte* const src = (const LZ4F_byte*)srcBuffer;
    LZ4F_byte* const dst = (LZ4F_byte*)dstBuffer;
    int const linked = (cctx->prefs.frameInfo.blockMode == LZ4F_blockLinked);
    int const autoFlush = (cctx->prefs.autoFlush != 0);
    int const stable = (options->stableSrc == LZ4F_srcStableUntilFlush);
    /* stable input which follows the previous one : history can be read in place across them */
    size_t const before = (stable && srcSize && (src == mt->stableEnd)) ? mt->stableRun : 0;
    size_t consumed = 0;
    size_t pos = 0;
    size_t r;

    if (cctx->stage != 1) return LZ4F_ERR(compressionState_uninitialized);
    cctx->flushStage = 0;   /* an incomplete LZ4F_flush() ends here : its jobs are output like the others */
    if (mt->filling && (LZ4F_mt_slot(mt, mt->count)->raw != raw)) LZ4F_mt_submit(mt, cmem, 0);

    while (consumed < srcSize) {
        LZ4F_job* const job = LZ4F_mt_slot(mt, mt->count);
        size_t const left = srcSize - consumed;
        if (!mt->filling) {
            size_t const prefixSize = linked ? mt->historySize : 0;
            if (mt->count >= (mt->nbThreads ? mt->nbThreads * LZ4F_MT_SLOTS_PER_THREAD + 1 : 1)) {
                r = LZ4F_mt_emitOldest(mt, dst + pos, dstCapacity - pos);
                if (LZ4F_isError(r)) return LZ4F_fail(cctx, r);
                pos += r;
            }
            if (!job->out) {
                job->out = (LZ4F_byte*)LZ4F_alloc(mt->outCapacity, cmem);
                if (!job->out) return LZ4F_fail(cctx, LZ4F_ERR(allocation_failed));
            }
            job->raw = raw;
            job->prefixSize = prefixSize;
            if ( (autoFlush || (stable && (left >= mt->jobSize)))
              && (before + consumed >= prefixSize) ) {
                size_t const size = LZ4F_LOWEST(left, mt->jobSize);
                job->src = src + consumed;
                job->srcSize = size;
                LZ4F_mt_submit(mt, cmem, autoFlush && (size == left) && !mt->count);
                consumed += size;
                continue;
            }
            job->inBuf = LZ4F_mt_takeInBuf(mt, cmem);
            if (!job->inBuf) return LZ4F_fail(cctx, LZ4F_ERR(allocation_failed));
            mt->filling = 1;
            job->src = job->inBuf + LZ4F_64KB;
            job->srcSize = 0;
            LZ4F_memcpy(job->inBuf + LZ4F_64KB - prefixSize, mt->history + mt->historySize - prefixSize, prefixSize);
        }
        {   size_t const added = LZ4F_LOWEST(mt->jobSize - job->srcSize, left);
            LZ4F_memcpy(job->inBuf + LZ4F_64KB + job->srcSize, src + consumed, added);
            job->srcSize += added;
            consumed += added;
            if (job->srcSize == mt->jobSize) LZ4F_mt_submit(mt, cmem, 0);
        }
    }
    cctx->totalIn += srcSize;
    if (srcSize) {
        mt->stableEnd = stable ? src + srcSize : NULL;
        mt->stableRun = LZ4F_LOWEST(before + srcSize, LZ4F_64KB);
    }

    if (autoFlush && mt->filling) LZ4F_mt_submit(mt, cmem, !mt->count);
    r = LZ4F_mt_emit(mt, dst + pos, dstCapacity - pos, autoFlush);
    if (LZ4F_isError(r)) return LZ4F_fail(cctx, r);
    return pos + r;
}


/* ---   Update, flush, end   --- */
static const LZ4F_compressOptions_t LZ4F_noOptions = { 0, 0, 0, 0 };

size_t LZ4F_compressUpdate(LZ4F_cctx* cctx, void* dstBuffer, size_t dstCapacity,
                           const void* srcBuffer, size_t srcSize,
                           const LZ4F_compressOptions_t* cOptPtr)
{
    int raw;
    if (!cOptPtr) cOptPtr = &LZ4F_noOptions;
    raw = (cOptPtr->uncompressed == 1);
    if (cctx->mtActive) return LZ4F_mt_update(cctx, dstBuffer, dstCapacity, srcBuffer, srcSize, cOptPtr, raw);
    return LZ4F_st_update(cctx, dstBuffer, dstCapacity, srcBuffer, srcSize, cOptPtr, raw);
}

size_t LZ4F_uncompressedUpdate(LZ4F_cctx* cctx, void* dstBuffer, size_t dstCapacity,
                               const void* srcBuffer, size_t srcSize,
                               const LZ4F_compressOptions_t* cOptPtr)
{
    LZ4F_compressOptions_t options = LZ4F_noOptions;
    if (cOptPtr) options = *cOptPtr;
    options.uncompressed = 1;
    return LZ4F_compressUpdate(cctx, dstBuffer, dstCapacity, srcBuffer, srcSize, &options);
}

static int LZ4F_outputPending(const LZ4F_cctx* cctx)
{
    return cctx->pendingSize || (cctx->mtActive && cctx->mt->count);
}

/* outputs what fits of the pending block or footer, then of the jobs.
 * @return : position within @dst after them, or an error code (the frame is dropped) */
static size_t LZ4F_emitPending(LZ4F_cctx* cctx, LZ4F_byte* dst, size_t dstCapacity, size_t pos)
{
    pos += LZ4F_copyPending(cctx, dst + pos, dstCapacity - pos);
    if (cctx->mtActive && !cctx->pendingSize) {
        size_t const r = LZ4F_mt_emitPartial(cctx->mt, dst + pos, dstCapacity - pos);
        if (LZ4F_isError(r)) return LZ4F_fail(cctx, r);
        pos += r;
    }
    return pos;
}

/* Flush point : everything buffered gets compressed, input is no longer read.
 * @return : nb of bytes written into @dst, or an error code (the frame is dropped) */
static size_t LZ4F_flushPoint(LZ4F_cctx* cctx, LZ4F_byte* dst, size_t dstCapacity)
{
    size_t written = 0;
    if (cctx->mtActive) {
        LZ4F_mt* const mt = cctx->mt;
        unsigned n;
        if (mt->filling) LZ4F_mt_submit(mt, cctx->cmem, !mt->count);
        for (n = 0; n < mt->count; n++) LZ4F_mt_wait(mt, LZ4F_mt_slot(mt, n));
    } else if (!cctx->inSize
            || (dstCapacity >= cctx->inSize + LZ4F_BH + cctx->prefs.frameInfo.blockChecksumFlag * LZ4F_CRC)) {
        written = LZ4F_flushBuffered(cctx, dst, dstCapacity);
    } else {
        /* the block may not fit : it is compressed aside, with the capacity it would have, hence the same block */
        size_t const needed = cctx->blockSize + LZ4F_BH + LZ4F_CRC;
        if (cctx->stageCapacity < needed) {
            LZ4F_release(cctx->stageBuf, cctx->cmem);
            cctx->stageCapacity = 0;
            cctx->stageBuf = (LZ4F_byte*)LZ4F_alloc(needed, cctx->cmem);
            if (!cctx->stageBuf) return LZ4F_fail(cctx, LZ4F_ERR(allocation_failed));
            cctx->stageCapacity = needed;
        }
        written = LZ4F_flushBuffered(cctx, cctx->stageBuf, cctx->stageCapacity);
        if (LZ4F_isError(written)) return written;
        cctx->pending = cctx->stageBuf;
        cctx->pendingSize = written;
        written = 0;
    }
    if (!LZ4F_isError(written)) cctx->flushStage = 1;
    return written;
}

size_t LZ4F_flush(LZ4F_cctx* cctx, void* dstBuffer, size_t dstCapacity,
                  const LZ4F_compressOptions_t* cOptPtr)
{
    LZ4F_byte* const dst = (LZ4F_byte*)dstBuffer;
    size_t pos = 0;
    (void)cOptPtr;
    if (cctx->stage != 1) return LZ4F_ERR(compressionState_uninitialized);
    if (!dstCapacity) {
        /* nothing can be output : an error if there is something, which leaves the frame as it is */
        int const buffered = cctx->mtActive ? cctx->mt->filling : (cctx->inSize != 0);
        if (buffered || LZ4F_outputPending(cctx)) return LZ4F_ERR(dstCapacity_tooSmall);
        cctx->flushStage = 0;
        return 0;
    }
    if (!cctx->flushStage) {
        pos = LZ4F_flushPoint(cctx, dst, dstCapacity);
        if (LZ4F_isError(pos)) return pos;
    }
    pos = LZ4F_emitPending(cctx, dst, dstCapacity, pos);
    if (LZ4F_isError(pos)) return pos;
    if (pos < dstCapacity) cctx->flushStage = 0;
    return pos;
}

size_t LZ4F_compressEnd(LZ4F_cctx* cctx, void* dstBuffer, size_t dstCapacity,
                        const LZ4F_compressOptions_t* cOptPtr)
{
    LZ4F_byte* const dst = (LZ4F_byte*)dstBuffer;
    size_t pos = 0;
    (void)cOptPtr;
    if ((cctx->stage != 1) && (cctx->stage != 2)) return LZ4F_ERR(compressionState_uninitialized);
    if (!dstCapacity) return LZ4F_ERR(dstCapacity_tooSmall);   /* the frame stays as it is */

    if (cctx->stage == 1) {
        if (cctx->prefs.frameInfo.contentSize && (cctx->prefs.frameInfo.contentSize != cctx->totalIn))
            return LZ4F_fail(cctx, LZ4F_ERR(frameSize_wrong));
        cctx->stage = 2;
        if (!cctx->flushStage) {
            pos = LZ4F_flushPoint(cctx, dst, dstCapacity);
            if (LZ4F_isError(pos)) return pos;
        }
    }
    if (cctx->flushStage == 1) {
        pos = LZ4F_emitPending(cctx, dst, dstCapacity, pos);
        if (LZ4F_isError(pos) || LZ4F_outputPending(cctx)) return pos;
        LZ4F_put32(cctx->footer, 0);   /* endMark */
        cctx->pendingSize = LZ4F_ENDMARK_SIZE;
        if (cctx->prefs.frameInfo.contentChecksumFlag == LZ4F_contentChecksumEnabled) {
            LZ4F_put32(cctx->footer + LZ4F_ENDMARK_SIZE, XXH32_digest(&cctx->xxh));
            cctx->pendingSize += LZ4F_CONTENT_CHECKSUM_SIZE;
        }
        cctx->pending = cctx->footer;
        cctx->flushStage = 2;
    }
    if (cctx->flushStage == 2) {
        pos += LZ4F_copyPending(cctx, dst + pos, dstCapacity - pos);
        if (cctx->pendingSize) return pos;
        cctx->flushStage = 3;
    }
    /* a full dstBuffer asks for one more invocation, which returns 0 */
    if (pos < dstCapacity) cctx->stage = cctx->flushStage = 0;
    return pos;
}


/* ---   One-shot compression   --- */
size_t LZ4F_compressFrame_usingCDict(LZ4F_cctx* cctx, void* dstBuffer, size_t dstCapacity,
                                     const void* srcBuffer, size_t srcSize,
                                     const LZ4F_CDict* cdict,
                                     const LZ4F_preferences_t* preferencesPtr)
{
    LZ4F_preferences_t prefs;
    LZ4F_compressOptions_t options;
    LZ4F_byte* const dst = (LZ4F_byte*)dstBuffer;
    LZ4F_blockSizeID_t bsid = LZ4F_max64KB;
    size_t pos, r, blockSize;

    if (preferencesPtr) LZ4F_memcpy(&prefs, preferencesPtr, sizeof(prefs));
    else LZ4F_memset(&prefs, 0, sizeof(prefs));
    LZ4F_memset(&options, 0, sizeof(options));
    if (prefs.frameInfo.contentSize) prefs.frameInfo.contentSize = srcSize;   /* the true size */
    blockSize = LZ4F_getBlockSize(prefs.frameInfo.blockSizeID);
    if (LZ4F_isError(blockSize)) return blockSize;
    /* smallest block size holding all the content, up to the requested one */
    while ((bsid < prefs.frameInfo.blockSizeID) && (srcSize > LZ4F_getBlockSize(bsid)))
        bsid = (LZ4F_blockSizeID_t)((int)bsid + 1);
    prefs.frameInfo.blockSizeID = bsid;
    blockSize = LZ4F_getBlockSize(bsid);
    prefs.autoFlush = 1;
    if (srcSize <= blockSize) prefs.frameInfo.blockMode = LZ4F_blockIndependent;   /* a single block links nothing */
    if (srcSize <= LZ4F_jobSize(blockSize)) prefs.nbWorkers = 0;   /* a single job : same output without threads */
    options.stableSrc = LZ4F_srcStableUntilFlush;

    pos = LZ4F_compressBegin_usingCDict(cctx, dst, dstCapacity, cdict, &prefs);
    if (LZ4F_isError(pos)) return pos;
    r = LZ4F_compressUpdate(cctx, dst + pos, dstCapacity - pos, srcBuffer, srcSize, &options);
    if (LZ4F_isError(r)) return r;
    pos += r;
    r = LZ4F_compressEnd(cctx, dst + pos, dstCapacity - pos, &options);
    if (LZ4F_isError(r) || (cctx->stage && (cctx->flushStage != 3))) {
        LZ4F_dropFrame(cctx);
        return LZ4F_isError(r) ? r : LZ4F_ERR(dstCapacity_tooSmall);
    }
    cctx->stage = cctx->flushStage = 0;
    return pos + r;
}

size_t LZ4F_compressFrame(void* dstBuffer, size_t dstCapacity,
                          const void* srcBuffer, size_t srcSize,
                          const LZ4F_preferences_t* preferencesPtr)
{
    size_t result;
#if (LZ4F_HEAPMODE)
    LZ4F_cctx* const cctx = LZ4F_createCompressionContext_advanced(LZ4F_defaultCMem, LZ4F_VERSION);
    if (!cctx) return LZ4F_ERR(allocation_failed);
    result = LZ4F_compressFrame_usingCDict(cctx, dstBuffer, dstCapacity, srcBuffer, srcSize, NULL, preferencesPtr);
    LZ4F_freeCompressionContext(cctx);
#else
    LZ4F_cctx cctx;
    LZ4_stream_t fastState;
    LZ4F_memset(&cctx, 0, sizeof(cctx));
    cctx.version = LZ4F_VERSION;
    cctx.bufCapacity = (size_t)8 << 20;   /* pretends buf exists : unused with autoFlush and stable input */
    if (!preferencesPtr || (preferencesPtr->compressionLevel < LZ4HC_CLEVEL_MIN)) {
        LZ4_initStream(&fastState, sizeof(fastState));
        cctx.state = &fastState;
        cctx.stateAlloc = cctx.stateType = LZ4F_fastState;
    }
    result = LZ4F_compressFrame_usingCDict(&cctx, dstBuffer, dstCapacity, srcBuffer, srcSize, NULL, preferencesPtr);
    LZ4F_mt_free(cctx.mt, cctx.cmem);
    if (cctx.state != &fastState) LZ4F_release(cctx.state, cctx.cmem);
    LZ4F_release(cctx.stageBuf, cctx.cmem);
#endif
    return result;
}


/* ---   Decompression   --- */

/* its value is what LZ4F_freeDecompressionContext() returns : 0 between frames */
typedef enum {
    LZ4F_dHeader = 0,       /* nothing of the frame header read yet */
    LZ4F_dStoreHeader,      /* frame header being gathered */
    LZ4F_dInit,             /* frame header decoded */
    LZ4F_dBlockHeader,
    LZ4F_dStored,           /* within an uncompressed block */
    LZ4F_dStoredChecksum,
    LZ4F_dBlock,            /* compressed block being gathered */
    LZ4F_dFlush,            /* decoded block within tmpOut, being output */
    LZ4F_dSuffix,           /* endMark read */
    LZ4F_dSkipSize,         /* skippable frame : size field */
    LZ4F_dSkip
} LZ4F_dStage;

struct LZ4F_dctx_s {
    LZ4F_CustomMem cmem;
    LZ4F_frameInfo_t frameInfo;
    unsigned version;
    LZ4F_dStage stage;
    LZ4F_u64 frameRemaining;    /* content not decoded yet, when the frame tells its content size */
    size_t maxBlockSize;
    LZ4F_byte* tmpIn;           /* gathers a block, or a smaller field, cut by input boundaries */
    size_t tmpInCapacity;
    size_t tmpInSize;
    size_t tmpInTarget;         /* size of what is being gathered, or of what remains to copy or skip */
    unsigned progressive;       /* LZ4F_setProgressiveDecoding() */
    unsigned progressiveFrame;  /* its value at the start of the current frame */
    size_t tmpInDecoded;        /* first block, incomplete : bytes of tmpIn already decoded */
    size_t blockDecoded;        /* and what they decoded to */
    const LZ4F_byte* blockDict; /* dictionary before that block : back in place after it (independent blocks) */
    size_t blockDictSize;
    unsigned blockNb;           /* blocks of the frame started, up to 2 */
    LZ4F_byte* tmpOutBuffer;    /* saved history, then tmpOut */
    size_t tmpOutCapacity;
    const LZ4F_byte* dict;      /* history : the dictSize bytes which precede the next output */
    size_t dictSize;
    LZ4F_byte* tmpOut;          /* block decoded aside, when dstBuffer may be too small for it */
    size_t tmpOutSize;
    size_t tmpOutStart;         /* part of it already output */
    XXH32_state_t xxh;
    XXH32_state_t blockXxh;
    int skipBlockChecksum;
    int skipContentChecksum;
    unsigned frameEnded;        /* frameInfo describes the frame which just ended */
    LZ4F_byte header[LZ4F_HEADER_SIZE_MAX];
};

LZ4F_dctx* LZ4F_createDecompressionContext_advanced(LZ4F_CustomMem customMem, unsigned version)
{
    LZ4F_dctx* const dctx = (LZ4F_dctx*)LZ4F_zalloc(sizeof(LZ4F_dctx), customMem);
    if (dctx) {
        dctx->cmem = customMem;
        dctx->version = version;
    }
    return dctx;
}

LZ4F_errorCode_t LZ4F_createDecompressionContext(LZ4F_dctx** dctxPtr, unsigned version)
{
    if (!dctxPtr) return LZ4F_ERR(parameter_null);
    *dctxPtr = LZ4F_createDecompressionContext_advanced(LZ4F_defaultCMem, version);
    return *dctxPtr ? (size_t)LZ4F_OK_NoError : LZ4F_ERR(allocation_failed);
}

LZ4F_errorCode_t LZ4F_freeDecompressionContext(LZ4F_dctx* dctx)
{
    LZ4F_errorCode_t stage = 0;
    if (dctx) {
        stage = (LZ4F_errorCode_t)dctx->stage;
        LZ4F_release(dctx->tmpIn, dctx->cmem);
        LZ4F_release(dctx->tmpOutBuffer, dctx->cmem);
        LZ4F_release(dctx, dctx->cmem);
    }
    return stage;
}

size_t LZ4F_dctx_size(const LZ4F_dctx* dctx)
{
    return dctx ? sizeof(*dctx) + dctx->tmpInCapacity + dctx->tmpOutCapacity : 0;
}

void LZ4F_setProgressiveDecoding(LZ4F_dctx* dctx, unsigned enable)
{
    dctx->progressive = (enable != 0);
}

void LZ4F_resetDecompressionContext(LZ4F_dctx* dctx)
{
    dctx->stage = LZ4F_dHeader;
    dctx->dict = NULL;
    dctx->dictSize = 0;
    dctx->skipBlockChecksum = 0;
    dctx->skipContentChecksum = 0;
    dctx->frameRemaining = 0;
    dctx->frameEnded = 0;
}

static size_t LZ4F_endFrame(LZ4F_dctx* dctx)
{
    LZ4F_resetDecompressionContext(dctx);
    dctx->frameEnded = 1;
    return 0;
}

static int LZ4F_isSkippableMagic(const void* src)
{
    return (LZ4F_get32(src) & 0xFFFFFFF0U) == LZ4F_MAGIC_SKIPPABLE_START;
}

static size_t LZ4F_descriptorSize(unsigned flg)
{
    return (size_t)LZ4F_HEADER_SIZE_MIN + ((flg & 8) ? 8 : 0) + ((flg & 1) ? 4 : 0);
}

/* @src : start of a frame, @srcSize >= LZ4F_HEADER_SIZE_MIN ; fewer bytes than the header has only when
 * they are gathered within dctx->header : tmpInTarget then becomes the header size.
 * @return : nb of bytes read, or an error code */
static size_t LZ4F_decodeHeader(LZ4F_dctx* dctx, const void* src, size_t srcSize)
{
    const LZ4F_byte* const p = (const LZ4F_byte*)src;
    LZ4F_frameInfo_t* const info = &dctx->frameInfo;
    unsigned flg, bd;
    size_t headerSize;

    LZ4F_memset(info, 0, sizeof(*info));
    dctx->frameEnded = 0;

    if (LZ4F_isSkippableMagic(p)) {
        info->frameType = LZ4F_skippableFrame;
        dctx->stage = LZ4F_dSkipSize;
        if (p != dctx->header) {
            dctx->tmpInSize = 0;
            return 4;
        }
        dctx->tmpInSize = srcSize - 4;   /* start of the size field, already within header + 4 */
        return srcSize;
    }
#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
    if (LZ4F_get32(p) != LZ4F_MAGICNUMBER) return LZ4F_ERR(frameType_unknown);
#endif
    flg = p[4];
    if (flg & 2) return LZ4F_ERR(reservedFlag_set);
    if ((flg >> 6) != 1) return LZ4F_ERR(headerVersion_wrong);
    headerSize = LZ4F_descriptorSize(flg);
    if (srcSize < headerSize) {
        dctx->tmpInTarget = headerSize;
        return srcSize;
    }
    bd = p[5];
    if (bd & 0x80) return LZ4F_ERR(reservedFlag_set);
    if ((bd >> 4) < 4) return LZ4F_ERR(maxBlockSize_invalid);
    if (bd & 0x0F) return LZ4F_ERR(reservedFlag_set);
#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
    if (LZ4F_headerChecksum(p + 4, headerSize - 5) != p[headerSize - 1]) return LZ4F_ERR(headerChecksum_invalid);
#endif

    info->blockMode = (LZ4F_blockMode_t)((flg >> 5) & 1);
    info->blockChecksumFlag = (LZ4F_blockChecksum_t)((flg >> 4) & 1);
    info->contentChecksumFlag = (LZ4F_contentChecksum_t)((flg >> 2) & 1);
    info->blockSizeID = (LZ4F_blockSizeID_t)(bd >> 4);
    dctx->maxBlockSize = LZ4F_getBlockSize(info->blockSizeID);
    if (flg & 8) {
        info->contentSize = LZ4F_get32(p + 6) | ((LZ4F_u64)LZ4F_get32(p + 10) << 32);
        dctx->frameRemaining = info->contentSize;
    }
    if (flg & 1) info->dictID = LZ4F_get32(p + headerSize - 5);
    dctx->stage = LZ4F_dInit;
    return headerSize;
}

size_t LZ4F_headerSize(const void* src, size_t srcSize)
{
    if (!src) return LZ4F_ERR(srcPtr_wrong);
    if (srcSize < LZ4F_MIN_SIZE_TO_KNOW_HEADER_LENGTH) return LZ4F_ERR(frameHeader_incomplete);
    if (LZ4F_isSkippableMagic(src)) return 8;
#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
    if (LZ4F_get32(src) != LZ4F_MAGICNUMBER) return LZ4F_ERR(frameType_unknown);
#endif
    return LZ4F_descriptorSize(((const LZ4F_byte*)src)[4]);
}

LZ4F_errorCode_t LZ4F_getFrameInfo(LZ4F_dctx* dctx, LZ4F_frameInfo_t* frameInfoPtr,
                                   const void* srcBuffer, size_t* srcSizePtr)
{
    size_t const srcSize = srcSizePtr ? *srcSizePtr : 0;
    size_t result;
    if (!frameInfoPtr || !srcSizePtr) return LZ4F_ERR(parameter_null);
    *srcSizePtr = 0;

    if (dctx->stage > LZ4F_dStoreHeader) {   /* header already decoded */
        size_t noOutput = 0, noInput = 0;
        *frameInfoPtr = dctx->frameInfo;
        return LZ4F_decompress(dctx, NULL, &noOutput, NULL, &noInput, NULL);
    }
    if (dctx->stage == LZ4F_dStoreHeader) return LZ4F_ERR(frameDecoding_alreadyStarted);
    if (dctx->frameEnded && !srcSize) {
        *frameInfoPtr = dctx->frameInfo;
        return 0;
    }
    result = LZ4F_headerSize(srcBuffer, srcSize);
    if (LZ4F_isError(result)) return result;
    if (srcSize < result) return LZ4F_ERR(frameHeader_incomplete);
    result = LZ4F_decodeHeader(dctx, srcBuffer, result);
    if (!LZ4F_isError(result)) {
        *srcSizePtr = result;
        result = LZ4F_BH;
    }
    *frameInfoPtr = dctx->frameInfo;
    return result;
}

/* A block decoded into tmpOut is being output while the history before it lies elsewhere : the end of that history
 * moves in front of tmpOut (up to 64 KB with the block), so that history is within tmpOutBuffer, up to the
 * output part of tmpOut. @flushSize : bytes being output, not counted in tmpOutStart yet. */
static void LZ4F_dictBeforeTmpOut(LZ4F_dctx* dctx, size_t flushSize)
{
    size_t const reserved = (size_t)(dctx->tmpOut - dctx->tmpOutBuffer);
    const LZ4F_byte* const historyEnd = dctx->dict + dctx->dictSize - dctx->tmpOutStart;
    size_t moved = (dctx->tmpOutSize > LZ4F_64KB) ? 0 : LZ4F_64KB - dctx->tmpOutSize;
    if (moved > reserved) moved = reserved;
    LZ4F_memcpy(dctx->tmpOut - moved, historyEnd - moved, moved);
    dctx->dict = dctx->tmpOutBuffer;
    dctx->dictSize = reserved + dctx->tmpOutStart + flushSize;
}

/* After @size bytes were output at @out (!= NULL), records where the history of the next linked block is :
 * [dict, dict+dictSize) ends with them. It stays within dstBuffer (which starts at @dstStart) when that holds
 * 64 KB of it or all of it, else it goes to tmpOutBuffer. @fromTmp : the bytes come from tmpOut. */
static void LZ4F_updateDict(LZ4F_dctx* dctx, const LZ4F_byte* out, size_t size,
                            const LZ4F_byte* dstStart, int fromTmp)
{
    LZ4F_byte* const tmp = dctx->tmpOutBuffer;
    if (!dctx->dictSize) dctx->dict = out;

    /* output follows the history ; a history filling tmpOutBuffer is followed by another allocation, not by output */
    if ( (dctx->dict + dctx->dictSize == out)
      && !((dctx->dict == tmp) && (dctx->dictSize >= dctx->tmpOutCapacity)) ) {
        dctx->dictSize += size;
        return;
    }
    if ((size_t)(out - dstStart) + size >= LZ4F_64KB) {
        dctx->dict = dstStart;
        dctx->dictSize = (size_t)(out - dstStart) + size;
        return;
    }
    if (fromTmp) {
        if (dctx->dict == tmp) dctx->dictSize += size;   /* tmpOut follows the history within tmpOutBuffer */
        else LZ4F_dictBeforeTmpOut(dctx, size);
        return;
    }
    /* size < 64 KB : history, cut to what completes 64 KB unless it is within tmpOutBuffer with room left,
     * then these bytes */
    {   size_t kept = dctx->dictSize;
        if ((dctx->dict != tmp) || (kept + size > dctx->tmpOutCapacity)) {
            if (kept > LZ4F_64KB - size) kept = LZ4F_64KB - size;
            LZ4F_memcpy(tmp, dctx->dict + dctx->dictSize - kept, kept);
        }
        LZ4F_memcpy(tmp + kept, out, size);
        dctx->dict = tmp;
        dctx->dictSize = kept + size;
    }
}

/* The endMark of the frame is in the input, @skip bytes after @ip : no block will need the history. */
static int LZ4F_endMarkFollows(const LZ4F_byte* ip, const LZ4F_byte* iend, size_t skip)
{
    return ((size_t)(iend - ip) >= skip + LZ4F_BH) && (LZ4F_get32(ip + skip) == 0);
}

/* History not in front of @dst : nothing beyond the first 64 KB of the block can reach it. That part (and what
 * LZ4_decompress_incomplete() leaves aside) is decoded with it, the rest faster with the part as prefix.
 * A failure (a match crossing the limit into the history, or bad data) decodes the whole block the plain way. */
#define LZ4F_DETACHED_PART ((int)LZ4F_64KB + 512)
static int LZ4F_lz4Decode(const char* src, int srcSize, char* dst, int dstCapacity, const char* dict, int dictSize)
{
    if ( (dstCapacity > LZ4F_DETACHED_PART) && (dictSize > 0) && (dict + dictSize != dst)
      && (((size_t)(src + srcSize) <= (size_t)dst) || ((size_t)src >= (size_t)(dst + dstCapacity))) ) {   /* not in place */
        int partSrcSize = srcSize;
        int const partSize = LZ4_decompress_incomplete(src, dst, &partSrcSize, LZ4F_DETACHED_PART, dict, dictSize);
        if (partSize >= 0) {
            int const rest = LZ4_decompress_safe_usingDict(src + partSrcSize, dst + partSize,
                                                           srcSize - partSrcSize, dstCapacity - partSize,
                                                           dst, partSize);
            if (rest >= 0) return partSize + rest;
        }
    }
    return LZ4_decompress_safe_usingDict(src, dst, srcSize, dstCapacity, dict, dictSize);
}

/* Decodes a compressed block (without its checksum) with the current history, and accounts for its content.
 * @seqSizePtr != NULL : the block is incomplete : decodes its complete sequences, *seqSizePtr = their size.
 * @return : decoded size, or an error code */
static size_t LZ4F_decodeBlock(LZ4F_dctx* dctx, const LZ4F_byte* src, size_t srcSize,
                               LZ4F_byte* dst, size_t dstCapacity, size_t* seqSizePtr)
{
    const char* dict = (const char*)dctx->dict;
    size_t dictSize = dctx->dictSize;
    int decoded;
    if (dict && (dictSize > ((size_t)1 << 30))) {   /* must fit an int */
        dict += dictSize - LZ4F_64KB;
        dictSize = LZ4F_64KB;
    }
    if (seqSizePtr) {
        int seqSize = (int)srcSize;
        decoded = LZ4_decompress_incomplete((const char*)src, (char*)dst, &seqSize, (int)dstCapacity,
                                            dict, (int)dictSize);
        *seqSizePtr = (size_t)seqSize;
    } else {
        decoded = LZ4F_lz4Decode((const char*)src, (int)srcSize, (char*)dst, (int)dstCapacity, dict, (int)dictSize);
    }
    if (decoded < 0) return LZ4F_ERR(decompressionFailed);
    if (dctx->frameInfo.contentSize) {
        if ((LZ4F_u64)decoded > dctx->frameRemaining) return LZ4F_ERR(frameSize_wrong);
        dctx->frameRemaining -= (LZ4F_u64)decoded;
    }
    if (dctx->frameInfo.contentChecksumFlag && !dctx->skipContentChecksum)
        (void)XXH32_update(&dctx->xxh, dst, (size_t)decoded);
    return (size_t)decoded;
}

/* a block ends : what was decoded of it ahead of time is no history for the next one (independent blocks) */
static void LZ4F_endBlock(LZ4F_dctx* dctx)
{
    if (dctx->blockDecoded && (dctx->frameInfo.blockMode == LZ4F_blockIndependent)) {
        dctx->dict = dctx->blockDict;
        dctx->dictSize = dctx->blockDictSize;
    }
    dctx->tmpInDecoded = 0;
    dctx->blockDecoded = 0;
}

/* @return : @wanted contiguous input bytes : within the input when it has them all and nothing is gathered yet,
 * else gathered into @buffer (tmpInSize bytes so far) ; NULL when the input ends before, all of it being gathered */
static const LZ4F_byte* LZ4F_gather(LZ4F_dctx* dctx, LZ4F_byte* buffer, size_t wanted,
                                    const LZ4F_byte** ipPtr, const LZ4F_byte* iend)
{
    const LZ4F_byte* const ip = *ipPtr;
    size_t const available = (size_t)(iend - ip);
    size_t added;
    if (!dctx->tmpInSize && (available >= wanted)) {
        *ipPtr = ip + wanted;
        return ip;
    }
    added = LZ4F_LOWEST(wanted - dctx->tmpInSize, available);
    LZ4F_memcpy(buffer + dctx->tmpInSize, ip, added);
    dctx->tmpInSize += added;
    *ipPtr = ip + added;
    if (dctx->tmpInSize < wanted) return NULL;
    dctx->tmpInSize = 0;
    return buffer;
}

#define LZ4F_DFAIL(name) { hint = LZ4F_ERR(name); goto finish; }

size_t LZ4F_decompress(LZ4F_dctx* dctx,
                       void* dstBuffer, size_t* dstSizePtr,
                       const void* srcBuffer, size_t* srcSizePtr,
                       const LZ4F_decompressOptions_t* dOptPtr)
{
    static const LZ4F_byte noInput = 0;   /* stands for a NULL srcBuffer : NULL+0 and memcpy(, NULL, 0) are undefined */
    const LZ4F_byte* const srcStart = srcBuffer ? (const LZ4F_byte*)srcBuffer : &noInput;
    const LZ4F_byte* const srcEnd = srcBuffer ? srcStart + *srcSizePtr : srcStart;
    const LZ4F_byte* ip = srcStart;
    LZ4F_byte* const dstStart = (LZ4F_byte*)dstBuffer;
    LZ4F_byte* const dstEnd = dstStart ? dstStart + *dstSizePtr : NULL;
    LZ4F_byte* op = dstStart;
    unsigned const skip = dOptPtr ? dOptPtr->skipChecksums : (unsigned)LZ4F_verifyChecksums;
    int const stableDst = dOptPtr && dOptPtr->stableDst;
    LZ4F_frameInfo_t* const info = &dctx->frameInfo;
    const LZ4F_byte* in;
    size_t hint = 1;
    int goOn = 1;

    *srcSizePtr = 0;
    *dstSizePtr = 0;
    if (skip > LZ4F_skipBlockChecksums) return LZ4F_ERR(parameter_invalid);
    if ((skip == LZ4F_skipAllChecksums) || (skip == LZ4F_skipBlockChecksums)) dctx->skipBlockChecksum = 1;
    if ((skip == LZ4F_skipAllChecksums) || (skip == LZ4F_skipContentChecksum)) dctx->skipContentChecksum = 1;

    while (goOn) {
        size_t const crcSize = info->blockChecksumFlag ? LZ4F_CRC : 0;
        switch (dctx->stage)
        {
        case LZ4F_dHeader:
            if ((size_t)(srcEnd - ip) >= LZ4F_HEADER_SIZE_MAX) {   /* any header is whole */
                size_t const r = LZ4F_decodeHeader(dctx, ip, (size_t)(srcEnd - ip));
                if (LZ4F_isError(r)) { hint = r; goto finish; }
                ip += r;
                break;
            }
            dctx->tmpInSize = 0;
            if (ip == srcEnd) return LZ4F_HEADER_SIZE_MIN;
            dctx->tmpInTarget = LZ4F_HEADER_SIZE_MIN;
            dctx->stage = LZ4F_dStoreHeader;
            /* fall-through */

        case LZ4F_dStoreHeader:
            {   size_t const added = LZ4F_LOWEST(dctx->tmpInTarget - dctx->tmpInSize, (size_t)(srcEnd - ip));
                LZ4F_memcpy(dctx->header + dctx->tmpInSize, ip, added);
                dctx->tmpInSize += added;
                ip += added;
            }
            if (dctx->tmpInSize < dctx->tmpInTarget) {
                hint = (dctx->tmpInTarget - dctx->tmpInSize) + LZ4F_BH;
                goOn = 0;
                break;
            }
            {   size_t const r = LZ4F_decodeHeader(dctx, dctx->header, dctx->tmpInTarget);
                if (LZ4F_isError(r)) { hint = r; goto finish; }
            }
            break;

        case LZ4F_dInit:
            if (info->contentChecksumFlag) (void)XXH32_reset(&dctx->xxh, 0);
            {   size_t const tmpInNeeded = dctx->maxBlockSize + LZ4F_CRC;
                /* history in front of tmpOut : linked blocks, or first block decoded progressively */
                size_t const tmpOutNeeded = dctx->maxBlockSize
                    + (((info->blockMode == LZ4F_blockLinked) || dctx->progressive) ? 2 * LZ4F_64KB : 0);
                if ((tmpInNeeded > dctx->tmpInCapacity) || (tmpOutNeeded > dctx->tmpOutCapacity)) {
                    /* a capacity stays 0 until its allocation succeeds : the next invocation tries again */
                    LZ4F_release(dctx->tmpIn, dctx->cmem);
                    dctx->tmpInCapacity = 0;
                    dctx->tmpIn = (LZ4F_byte*)LZ4F_alloc(tmpInNeeded, dctx->cmem);
                    if (!dctx->tmpIn) LZ4F_DFAIL(allocation_failed)
                    dctx->tmpInCapacity = tmpInNeeded;
                    LZ4F_release(dctx->tmpOutBuffer, dctx->cmem);
                    dctx->tmpOutCapacity = 0;
                    dctx->tmpOutBuffer = (LZ4F_byte*)LZ4F_alloc(tmpOutNeeded, dctx->cmem);
                    if (!dctx->tmpOutBuffer) LZ4F_DFAIL(allocation_failed)
                    dctx->tmpOutCapacity = tmpOutNeeded;
            }   }
            dctx->tmpInSize = 0;
            dctx->tmpInTarget = 0;
            dctx->progressiveFrame = dctx->progressive;
            dctx->tmpInDecoded = 0;
            dctx->blockDecoded = 0;
            dctx->blockNb = 0;
            dctx->tmpOut = dctx->tmpOutBuffer;
            dctx->tmpOutStart = 0;
            dctx->tmpOutSize = 0;
            dctx->stage = LZ4F_dBlockHeader;
            /* fall-through */

        case LZ4F_dBlockHeader:
            in = LZ4F_gather(dctx, dctx->tmpIn, LZ4F_BH, &ip, srcEnd);
            if (!in) {
                hint = LZ4F_BH - dctx->tmpInSize;
                goOn = 0;
                break;
            }
            {   unsigned const blockHeader = LZ4F_get32(in);
                size_t const blockSize = blockHeader & ~LZ4F_STORED_FLAG;
                if (!blockHeader) {
                    dctx->stage = LZ4F_dSuffix;
                    break;
                }
                if (dctx->blockNb < 2) dctx->blockNb++;
                if (blockSize > dctx->maxBlockSize) LZ4F_DFAIL(maxBlockSize_invalid)
                if (blockHeader & LZ4F_STORED_FLAG) {
                    if (info->contentSize && (blockSize > dctx->frameRemaining)) LZ4F_DFAIL(frameSize_wrong)
                    dctx->tmpInTarget = blockSize;
                    if (crcSize) (void)XXH32_reset(&dctx->blockXxh, 0);
                    dctx->stage = LZ4F_dStored;
                    break;
                }
                dctx->tmpInTarget = blockSize + crcSize;
                dctx->stage = LZ4F_dBlock;
                if ((op == dstEnd) || (ip == srcEnd)) {
                    hint = LZ4F_BH + blockSize + crcSize;
                    goOn = 0;
                }
            }
            break;

        case LZ4F_dStored:
            {   size_t copied = 0;
                if (op) {
                    copied = LZ4F_LOWEST((size_t)(srcEnd - ip), (size_t)(dstEnd - op));
                    copied = LZ4F_LOWEST(copied, dctx->tmpInTarget);
                    LZ4F_memcpy(op, ip, copied);
                    if (crcSize && !dctx->skipBlockChecksum) (void)XXH32_update(&dctx->blockXxh, ip, copied);
                    if (info->contentChecksumFlag && !dctx->skipContentChecksum)
                        (void)XXH32_update(&dctx->xxh, ip, copied);
                    if (info->contentSize) dctx->frameRemaining -= copied;
                    if ( (info->blockMode == LZ4F_blockLinked)
                      && !((copied == dctx->tmpInTarget) && LZ4F_endMarkFollows(ip + copied, srcEnd, crcSize)) )
                        LZ4F_updateDict(dctx, op, copied, dstStart, 0);
                    ip += copied;
                    op += copied;
                }
                dctx->tmpInTarget -= copied;
            }
            if (!dctx->tmpInTarget) {
                dctx->stage = crcSize ? LZ4F_dStoredChecksum : LZ4F_dBlockHeader;
                break;
            }
            hint = dctx->tmpInTarget + crcSize + LZ4F_BH;
            goOn = 0;
            break;

        case LZ4F_dStoredChecksum:
            in = LZ4F_gather(dctx, dctx->tmpIn, LZ4F_CRC, &ip, srcEnd);
            if (!in) {
                hint = (LZ4F_CRC - dctx->tmpInSize) + LZ4F_BH;
                goOn = 0;
                break;
            }
#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
            if (!dctx->skipBlockChecksum && (LZ4F_get32(in) != XXH32_digest(&dctx->blockXxh)))
                LZ4F_DFAIL(blockChecksum_invalid)
#endif
            dctx->stage = LZ4F_dBlockHeader;
            break;

        case LZ4F_dBlock:
            in = LZ4F_gather(dctx, dctx->tmpIn, dctx->tmpInTarget, &ip, srcEnd);
            if (!in) {
                /* first block of the frame : what its gathered part decodes to is output right away,
                 * unless a block checksum has to be verified first */
                if (dctx->progressiveFrame && (dctx->blockNb == 1) && !crcSize && op) {
                    size_t seqSize;
                    size_t const room = LZ4F_LOWEST((size_t)(dstEnd - op), dctx->maxBlockSize - dctx->blockDecoded);
                    size_t const decoded = LZ4F_decodeBlock(dctx, dctx->tmpIn + dctx->tmpInDecoded,
                                                            dctx->tmpInSize - dctx->tmpInDecoded, op, room, &seqSize);
                    if (LZ4F_isError(decoded)) { hint = decoded; goto finish; }
                    if (decoded) {
                        if (!dctx->blockDecoded) {
                            dctx->blockDict = dctx->dict;
                            dctx->blockDictSize = dctx->dictSize;
                        }
                        /* the rest of the block has this output as history, after the history of the block */
                        LZ4F_updateDict(dctx, op, decoded, (info->blockMode == LZ4F_blockLinked) ? dstStart : op, 0);
                        dctx->tmpInDecoded += seqSize;
                        dctx->blockDecoded += decoded;
                        op += decoded;
                    }
                }
                hint = (dctx->tmpInTarget - dctx->tmpInSize) + LZ4F_BH;
                goOn = 0;
                break;
            }
            /* the block is whole (a block partly decoded already is within tmpIn, and has no checksum) */
            if (crcSize) {
                dctx->tmpInTarget -= crcSize;
#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
                if ( !dctx->skipBlockChecksum
                  && (LZ4F_get32(in + dctx->tmpInTarget) != XXH32(in, dctx->tmpInTarget, 0)) )
                    LZ4F_DFAIL(blockChecksum_invalid)
#endif
            }
            {   const LZ4F_byte* const cSrc = in + dctx->tmpInDecoded;
                size_t const cSize = dctx->tmpInTarget - dctx->tmpInDecoded;
                size_t const maxSize = dctx->maxBlockSize - dctx->blockDecoded;
                size_t decoded;
                /* Straight into dstBuffer when any block fits ; except after a history within tmpOutBuffer,
                 * which decoding there follows as a prefix : faster, unless the start of the block is in dstBuffer. */
                if ( ((size_t)(dstEnd - op) >= maxSize)
                  && (dctx->blockDecoded || !(dctx->dict && (dctx->dict + dctx->dictSize == dctx->tmpOut))) ) {
                    decoded = LZ4F_decodeBlock(dctx, cSrc, cSize, op, maxSize, NULL);
                    if (LZ4F_isError(decoded)) { hint = decoded; goto finish; }
                    if ((info->blockMode == LZ4F_blockLinked) && !LZ4F_endMarkFollows(ip, srcEnd, 0))
                        LZ4F_updateDict(dctx, op, decoded, dstStart, 0);
                    op += decoded;
                    LZ4F_endBlock(dctx);
                    dctx->stage = LZ4F_dBlockHeader;
                    break;
                }
                /* into tmpOut, after room for the history : linked blocks, or start of this block */
                if ((info->blockMode == LZ4F_blockLinked) || dctx->blockDecoded) {
                    if (dctx->dict == dctx->tmpOutBuffer) {
                        if (dctx->dictSize > 2 * LZ4F_64KB) {
                            LZ4F_memcpy(dctx->tmpOutBuffer, dctx->dict + dctx->dictSize - LZ4F_64KB, LZ4F_64KB);
                            dctx->dictSize = LZ4F_64KB;
                        }
                        dctx->tmpOut = dctx->tmpOutBuffer + dctx->dictSize;
                    } else {
                        dctx->tmpOut = dctx->tmpOutBuffer + LZ4F_LOWEST(dctx->dictSize, LZ4F_64KB);
                    }
                }
                decoded = LZ4F_decodeBlock(dctx, cSrc, cSize, dctx->tmpOut, maxSize, NULL);
                if (LZ4F_isError(decoded)) { hint = decoded; goto finish; }
                LZ4F_endBlock(dctx);
                dctx->tmpOutSize = decoded;
                dctx->tmpOutStart = 0;
                dctx->stage = LZ4F_dFlush;
            }
            /* fall-through */

        case LZ4F_dFlush:
            if (op) {
                size_t const copied = LZ4F_LOWEST(dctx->tmpOutSize - dctx->tmpOutStart, (size_t)(dstEnd - op));
                LZ4F_memcpy(op, dctx->tmpOut + dctx->tmpOutStart, copied);
                if ( (info->blockMode == LZ4F_blockLinked)
                  && !((dctx->tmpOutStart + copied == dctx->tmpOutSize) && LZ4F_endMarkFollows(ip, srcEnd, 0)) )
                    LZ4F_updateDict(dctx, op, copied, dstStart, 1);
                dctx->tmpOutStart += copied;
                op += copied;
            }
            if (dctx->tmpOutStart == dctx->tmpOutSize) {
                dctx->stage = LZ4F_dBlockHeader;
                break;
            }
            hint = LZ4F_BH;
            goOn = 0;
            break;

        case LZ4F_dSuffix:
            if (dctx->frameRemaining) LZ4F_DFAIL(frameSize_wrong)
            if (info->contentChecksumFlag) {
                in = LZ4F_gather(dctx, dctx->tmpIn, LZ4F_CONTENT_CHECKSUM_SIZE, &ip, srcEnd);
                if (!in) {
                    hint = LZ4F_CONTENT_CHECKSUM_SIZE - dctx->tmpInSize;
                    goOn = 0;
                    break;
                }
#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
                if (!dctx->skipContentChecksum && (LZ4F_get32(in) != XXH32_digest(&dctx->xxh)))
                    LZ4F_DFAIL(contentChecksum_invalid)
#endif
            }
            hint = LZ4F_endFrame(dctx);
            goOn = 0;
            break;

        case LZ4F_dSkipSize:
            in = LZ4F_gather(dctx, dctx->header + 4, 4, &ip, srcEnd);
            if (!in) {
                hint = 4 - dctx->tmpInSize;
                goOn = 0;
                break;
            }
            dctx->tmpInTarget = LZ4F_get32(in);
            info->contentSize = dctx->tmpInTarget;
            dctx->stage = LZ4F_dSkip;
            break;

        case LZ4F_dSkip:
            {   size_t const skipped = LZ4F_LOWEST(dctx->tmpInTarget, (size_t)(srcEnd - ip));
                ip += skipped;
                dctx->tmpInTarget -= skipped;
                hint = dctx->tmpInTarget;
                if (!hint) (void)LZ4F_endFrame(dctx);
                goOn = 0;
            }
            break;
        }
    }

    /* dstBuffer may change before the next invocation : the history it holds moves to tmpOutBuffer.
     * Within a frame only, for linked blocks, or for the rest of a block decoded progressively. */
    if ( ((info->blockMode == LZ4F_blockLinked) || (dctx->blockDecoded && (dctx->stage == LZ4F_dBlock)))
      && dctx->dict && (dctx->dict != dctx->tmpOutBuffer)
      && !stableDst
      && (dctx->stage >= LZ4F_dInit) && (dctx->stage < LZ4F_dSuffix) ) {
        if (dctx->stage == LZ4F_dFlush) {
            LZ4F_dictBeforeTmpOut(dctx, 0);
        } else {
            size_t const kept = LZ4F_LOWEST(dctx->dictSize, LZ4F_64KB);
            LZ4F_memcpy(dctx->tmpOutBuffer, dctx->dict + dctx->dictSize - kept, kept);
            dctx->dict = dctx->tmpOutBuffer;
            dctx->dictSize = kept;
            dctx->tmpOut = dctx->tmpOutBuffer + kept;
        }
    }

finish:   /* errors come here straight : progress is reported, history is not saved */
    *srcSizePtr = (size_t)(ip - srcStart);
    *dstSizePtr = dstStart ? (size_t)(op - dstStart) : 0;
    return hint;
}

size_t LZ4F_decompress_usingDict(LZ4F_dctx* dctx,
                                 void* dstBuffer, size_t* dstSizePtr,
                                 const void* srcBuffer, size_t* srcSizePtr,
                                 const void* dict, size_t dictSize,
                                 const LZ4F_decompressOptions_t* decompressOptionsPtr)
{
    if (dctx->stage <= LZ4F_dInit) {
        dctx->dict = (const LZ4F_byte*)dict;
        dctx->dictSize = dictSize;
    }
    return LZ4F_decompress(dctx, dstBuffer, dstSizePtr, srcBuffer, srcSizePtr, decompressOptionsPtr);
}

size_t LZ4F_resumeFrame(LZ4F_dctx* dctx, const LZ4F_frameInfo_t* frameInfo,
                        unsigned long long decodedPos,
                        const void* dict, size_t dictSize)
{
    if (!frameInfo || (!dict && dictSize)) return LZ4F_ERR(parameter_null);
    if (frameInfo->frameType != LZ4F_frame) return LZ4F_ERR(frameType_unknown);
    if ((frameInfo->blockSizeID < LZ4F_max64KB) || (frameInfo->blockSizeID > LZ4F_max4MB))
        return LZ4F_ERR(maxBlockSize_invalid);
    if ((unsigned)frameInfo->blockMode > 1) return LZ4F_ERR(blockMode_invalid);
    if (((unsigned)frameInfo->blockChecksumFlag > 1) || ((unsigned)frameInfo->contentChecksumFlag > 1))
        return LZ4F_ERR(parameter_invalid);
    if (frameInfo->contentSize && (decodedPos > frameInfo->contentSize)) return LZ4F_ERR(frameSize_wrong);

    LZ4F_resetDecompressionContext(dctx);
    dctx->frameInfo = *frameInfo;
    dctx->maxBlockSize = LZ4F_getBlockSize(frameInfo->blockSizeID);
    if (frameInfo->contentSize) dctx->frameRemaining = frameInfo->contentSize - decodedPos;
    dctx->dict = (const LZ4F_byte*)dict;
    dctx->dictSize = dictSize;
    dctx->skipContentChecksum = 1;   /* it covers the whole frame */
    dctx->stage = LZ4F_dInit;
    return 0;
}
