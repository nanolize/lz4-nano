/*
   LZ4 HC - High Compression Mode of LZ4
   Header File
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
#ifndef LZ4_HC_H_19834876238432
#define LZ4_HC_H_19834876238432

#include "lz4.h"

#if defined (__cplusplus)
extern "C" {
#endif

#define LZ4HC_CLEVEL_MIN      2
#define LZ4HC_CLEVEL_DEFAULT  9
#define LZ4HC_CLEVEL_OPT_MIN 10
#define LZ4HC_CLEVEL_MAX     12

/* compressionLevel : < 1 means LZ4HC_CLEVEL_DEFAULT, > LZ4HC_CLEVEL_MAX means LZ4HC_CLEVEL_MAX, 1 is the same as 2.
 * All compression functions return the number of bytes written into dst, 0 on failure. */
LZ4LIB_API int LZ4_compress_HC(const char* src, char* dst, int srcSize, int dstCapacity, int compressionLevel);

/* stateHC : LZ4_sizeofStateHC() bytes, aligned on 8 bytes */
LZ4LIB_API int LZ4_sizeofStateHC(void);
LZ4LIB_API int LZ4_compress_HC_extStateHC(void* stateHC, const char* src, char* dst, int srcSize, int maxDstSize, int compressionLevel);

/* compresses as much of src as fits into targetDstSize bytes : *srcSizePtr becomes the number of bytes consumed */
LZ4LIB_API int LZ4_compress_HC_destSize(void* stateHC, const char* src, char* dst, int* srcSizePtr, int targetDstSize, int compressionLevel);

typedef union LZ4_streamHC_u LZ4_streamHC_t;

LZ4_NOALLOC_WARNING LZ4LIB_API LZ4_streamHC_t* LZ4_createStreamHC(void);
LZ4LIB_API int LZ4_freeStreamHC(LZ4_streamHC_t* streamHCPtr);

/* Streaming : previous blocks (up to 64 KB) and the dictionary must stay readable and unmodified
 * while the next blocks are compressed. After a failed compression, the state must be reset. */
LZ4LIB_API void LZ4_resetStreamHC_fast(LZ4_streamHC_t* streamHCPtr, int compressionLevel);
/* the compression level must be set before loading; @return : nb of bytes loaded (<= 64 KB) */
LZ4LIB_API int LZ4_loadDictHC(LZ4_streamHC_t* streamHCPtr, const char* dictionary, int dictSize);
LZ4LIB_API int LZ4_compress_HC_continue(LZ4_streamHC_t* streamHCPtr, const char* src, char* dst, int srcSize, int maxDstSize);
LZ4LIB_API int LZ4_compress_HC_continue_destSize(LZ4_streamHC_t* LZ4_streamHCPtr, const char* src, char* dst, int* srcSizePtr, int targetDstSize);
/* moves the history into safeBuffer; @return : nb of bytes saved (<= 64 KB) */
LZ4LIB_API int LZ4_saveDictHC(LZ4_streamHC_t* streamHCPtr, char* safeBuffer, int maxDictSize);
/* dictionary_stream : prepared by LZ4_loadDictHC(), or NULL to detach; replaces the history of working_stream,
 * until its next reset */
LZ4LIB_API void LZ4_attach_HC_dictionary(LZ4_streamHC_t* working_stream, const LZ4_streamHC_t* dictionary_stream);


/* Private definitions, only exposed for the static allocation of LZ4_streamHC_t */
#define LZ4HC_DICTIONARY_LOGSIZE 16
#define LZ4HC_MAXD (1<<LZ4HC_DICTIONARY_LOGSIZE)
#define LZ4HC_MAXD_MASK (LZ4HC_MAXD - 1)

#define LZ4HC_HASH_LOG 15
#define LZ4HC_HASHTABLESIZE (1 << LZ4HC_HASH_LOG)
#define LZ4HC_HASH_MASK (LZ4HC_HASHTABLESIZE - 1)

typedef struct LZ4HC_CCtx_internal LZ4HC_CCtx_internal;
struct LZ4HC_CCtx_internal
{
    LZ4_u32 hashTable[LZ4HC_HASHTABLESIZE];
    LZ4_u16 chainTable[LZ4HC_MAXD];
    const LZ4_byte* end;          /* end of the current prefix : a block starting here continues it */
    const LZ4_byte* prefixStart;  /* has index dictLimit */
    const LZ4_byte* dictStart;    /* external dictionary, has index lowLimit */
    LZ4_u32 dictLimit;            /* indexes below are in the external dictionary */
    LZ4_u32 lowLimit;             /* no history below this index */
    LZ4_u32 nextToUpdate;         /* first index not yet inserted into the tables */
    short   compressionLevel;
    signed char favorDecSpeed;
    signed char hasWorkspace;     /* the state is followed by the buffer of levels >= 10 (LZ4_STREAMHC_EXTSIZE) */
    const LZ4HC_CCtx_internal* dictCtx;
};

#define LZ4_STREAMHC_MINSIZE  262200
union LZ4_streamHC_u {
    char minStateSize[LZ4_STREAMHC_MINSIZE];
    LZ4HC_CCtx_internal internal_donotuse;
};

/* required before the first use of a statically allocated LZ4_streamHC_t;
 * @return : NULL if buffer is too small or misaligned */
LZ4LIB_API LZ4_streamHC_t* LZ4_initStreamHC(void* buffer, size_t size);

LZ4_DEPRECATED("use LZ4_initStreamHC(s, sizeof(*s)) then LZ4_resetStreamHC_fast(s, level) instead") LZ4LIB_API void LZ4_resetStreamHC (LZ4_streamHC_t* streamHCPtr, int compressionLevel);

#if defined (__cplusplus)
}
#endif

#endif /* LZ4_HC_H_19834876238432 */


#ifdef LZ4_HC_STATIC_LINKING_ONLY
#ifndef LZ4_HC_SLO_098092834
#define LZ4_HC_SLO_098092834

#define LZ4_STATIC_LINKING_ONLY   /* LZ4LIB_STATIC_API */
#include "lz4.h"

#if defined (__cplusplus)
extern "C" {
#endif

/* allowed between two blocks of a stream */
LZ4LIB_STATIC_API void LZ4_setCompressionLevel(LZ4_streamHC_t* LZ4_streamHCPtr, int compressionLevel);

/* levels >= LZ4HC_CLEVEL_OPT_MIN only; kept by LZ4_resetStreamHC_fast() and LZ4_loadDictHC(), cleared by LZ4_initStreamHC() */
LZ4LIB_STATIC_API void LZ4_favorDecompressionSpeed(LZ4_streamHC_t* LZ4_streamHCPtr, int favor);

/* only valid on a state which was initialized once, whatever happened to it since */
LZ4LIB_STATIC_API void LZ4_resetStreamHC_fast(LZ4_streamHC_t* LZ4_streamHCPtr, int compressionLevel);

/* A state initialized by LZ4_initStreamHC() on a buffer of this size includes the temporary buffer of
 * levels >= LZ4HC_CLEVEL_OPT_MIN, which is otherwise allocated at each compression (on stack with LZ4HC_HEAPMODE=0).
 * States from LZ4_createStreamHC() include it. LZ4_compress_HC_extStateHC() drops it. */
#define LZ4_STREAMHC_EXTSIZE (sizeof(LZ4_streamHC_t) + 65584)

/* LZ4_compress_HC_extStateHC() on a state which is already initialized */
LZ4LIB_STATIC_API int LZ4_compress_HC_extStateHC_fastReset(void* state, const char* src, char* dst, int srcSize, int dstCapacity, int compressionLevel);

#if defined (__cplusplus)
}
#endif

#endif   /* LZ4_HC_SLO_098092834 */
#endif   /* LZ4_HC_STATIC_LINKING_ONLY */
