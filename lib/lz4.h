/*
 *  LZ4 - Fast LZ compression algorithm
 *  Header File
 *  Copyright (c) Yann Collet. All rights reserved.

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
/* Three independently guarded sections : the stable API, the LZ4_STATIC_LINKING_ONLY API
 * (which a later inclusion can still request), and the private definitions for static allocation. */
#include <stddef.h>
#if defined(__cplusplus) || (defined (__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L))
#  include <stdint.h>
#endif

#if defined (__cplusplus)
extern "C" {
#endif

#ifndef LZ4_H_2983827168210
#define LZ4_H_2983827168210

#ifndef LZ4LIB_VISIBILITY
#  if defined(__GNUC__) && (__GNUC__ >= 4)
#    define LZ4LIB_VISIBILITY __attribute__ ((visibility ("default")))
#  else
#    define LZ4LIB_VISIBILITY
#  endif
#endif
#if defined(LZ4_DLL_EXPORT) && (LZ4_DLL_EXPORT==1)
#  define LZ4LIB_API __declspec(dllexport) LZ4LIB_VISIBILITY
#elif defined(LZ4_DLL_IMPORT) && (LZ4_DLL_IMPORT==1)
#  define LZ4LIB_API __declspec(dllimport) LZ4LIB_VISIBILITY
#else
#  define LZ4LIB_API LZ4LIB_VISIBILITY
#endif

/* LZ4_FREESTANDING==1 : no standard C library. The user provides LZ4_memcpy, LZ4_memmove and LZ4_memset,
 * and there is no default allocator. */
#if defined(LZ4_FREESTANDING) && (LZ4_FREESTANDING == 1)
#  define LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION 1
#  if !defined(LZ4_memcpy)
#    error "LZ4_FREESTANDING requires macro 'LZ4_memcpy'."
#  endif
#  if !defined(LZ4_memset)
#    error "LZ4_FREESTANDING requires macro 'LZ4_memset'."
#  endif
#  if !defined(LZ4_memmove)
#    error "LZ4_FREESTANDING requires macro 'LZ4_memmove'."
#  endif
#elif ! defined(LZ4_FREESTANDING)
#  define LZ4_FREESTANDING 0
#endif

/* define LZ4_DISABLE_DEPRECATE_WARNINGS before inclusion to silence deprecation warnings */
#ifdef LZ4_DISABLE_DEPRECATE_WARNINGS
#  define LZ4_DEPRECATED(message)
#else
#  if defined (__cplusplus) && (__cplusplus >= 201402)
#    define LZ4_DEPRECATED(message) [[deprecated(message)]]
#  elif defined(_MSC_VER)
#    define LZ4_DEPRECATED(message) __declspec(deprecated(message))
#  elif defined(__clang__) || (defined(__GNUC__) && (__GNUC__ * 10 + __GNUC_MINOR__ >= 45))
#    define LZ4_DEPRECATED(message) __attribute__((deprecated(message)))
#  elif defined(__GNUC__) && (__GNUC__ * 10 + __GNUC_MINOR__ >= 31)
#    define LZ4_DEPRECATED(message) __attribute__((deprecated))
#  else
#    pragma message("WARNING: LZ4_DEPRECATED needs custom implementation for this compiler")
#    define LZ4_DEPRECATED(message)
#  endif
#endif

/* marks the functions which allocate : without any allocator, they always fail */
#if defined(LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION) && !defined(LZ4_USER_MEMORY_FUNCTIONS)
#  define LZ4_NOALLOC_WARNING LZ4_DEPRECATED("always fails : LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION without LZ4_USER_MEMORY_FUNCTIONS")
#else
#  define LZ4_NOALLOC_WARNING
#endif


#define LZ4_VERSION_MAJOR    1
#define LZ4_VERSION_MINOR   12
#define LZ4_VERSION_RELEASE  0

#define LZ4_VERSION_NUMBER (LZ4_VERSION_MAJOR *100*100 + LZ4_VERSION_MINOR *100 + LZ4_VERSION_RELEASE)

#define LZ4_LIB_VERSION LZ4_VERSION_MAJOR.LZ4_VERSION_MINOR.LZ4_VERSION_RELEASE
#define LZ4_QUOTE(str) #str
#define LZ4_EXPAND_AND_QUOTE(str) LZ4_QUOTE(str)
#define LZ4_VERSION_STRING LZ4_EXPAND_AND_QUOTE(LZ4_LIB_VERSION)

LZ4LIB_API int LZ4_versionNumber (void);
LZ4LIB_API const char* LZ4_versionString (void);


/* LZ4_MEMORY_USAGE : the compression state uses 2^N bytes (10 -> 1KB, 14 -> 16KB, 20 -> 1MB) */
#ifndef LZ4_MEMORY_USAGE
# define LZ4_MEMORY_USAGE LZ4_MEMORY_USAGE_DEFAULT
#endif

#define LZ4_MEMORY_USAGE_MIN 10
#define LZ4_MEMORY_USAGE_DEFAULT 14
#define LZ4_MEMORY_USAGE_MAX 20

#if (LZ4_MEMORY_USAGE < LZ4_MEMORY_USAGE_MIN)
#  error "LZ4_MEMORY_USAGE is too small !"
#endif

#if (LZ4_MEMORY_USAGE > LZ4_MEMORY_USAGE_MAX)
#  error "LZ4_MEMORY_USAGE is too large !"
#endif


/* @return : compressed size (<= dstCapacity), or 0 when it doesn't fit (success guaranteed from LZ4_compressBound(srcSize)) */
LZ4LIB_API int LZ4_compress_default(const char* src, char* dst, int srcSize, int dstCapacity);

/* @return : decompressed size (<= dstCapacity), or a negative error code :
 *  -1 : malformed or truncated input, or invalid parameters
 *  -2 : decoded data doesn't fit into dstCapacity
 *  -3 : data references bytes before the start of output (missing or wrong dictionary)
 * Never reads outside of src nor writes outside of dst. */
LZ4LIB_API int LZ4_decompress_safe (const char* src, char* dst, int compressedSize, int dstCapacity);


#define LZ4_MAX_INPUT_SIZE        0x7E000000
#define LZ4_COMPRESSBOUND(isize)  ((unsigned)(isize) > (unsigned)LZ4_MAX_INPUT_SIZE ? 0 : (isize) + ((isize)/255) + 16)

/* worst case compressed size, or 0 when inputSize is negative or > LZ4_MAX_INPUT_SIZE */
LZ4LIB_API int LZ4_compressBound(int inputSize);

/* acceleration : higher is faster and compresses less. Values <= 0 select LZ4_ACCELERATION_DEFAULT,
 * values > LZ4_ACCELERATION_MAX select LZ4_ACCELERATION_MAX. */
LZ4LIB_API int LZ4_compress_fast (const char* src, char* dst, int srcSize, int dstCapacity, int acceleration);

/* state : LZ4_sizeofState() bytes, aligned on 8 bytes */
LZ4LIB_API int LZ4_sizeofState(void);
LZ4LIB_API int LZ4_compress_fast_extState (void* state, const char* src, char* dst, int srcSize, int dstCapacity, int acceleration);

/* Compresses as much of src as fits into targetDstSize bytes (>= 1).
 * *srcSizePtr : size of src on entry, number of bytes consumed on return.
 * @return : compressed size, or 0 on error */
LZ4LIB_API int LZ4_compress_destSize(const char* src, char* dst, int* srcSizePtr, int targetDstSize);

/* Decodes up to targetOutputSize (<= dstCapacity) bytes, and stops there.
 * @return : decoded size, possibly < targetOutputSize when the block is shorter, or a negative error code, never -2.
 * srcSize larger than the block requires targetOutputSize <= the block's decompressed size. */
LZ4LIB_API int LZ4_decompress_safe_partial (const char* src, char* dst, int srcSize, int targetOutputSize, int dstCapacity);


/* Streaming compression : each call produces one block, which can reference up to 64 KB of previous blocks */
typedef union LZ4_stream_u LZ4_stream_t;

/* RC_INVOKED : rc.exe truncates long identifiers with a warning */
#if !defined(RC_INVOKED)
LZ4_NOALLOC_WARNING LZ4LIB_API LZ4_stream_t* LZ4_createStream(void);
LZ4LIB_API int           LZ4_freeStream (LZ4_stream_t* streamPtr);
#endif

/* Starts a new chain of blocks on a state already initialized (LZ4_createStream(), LZ4_initStream()) :
 * much faster than LZ4_initStream(), but invalid on garbage memory. */
LZ4LIB_API void LZ4_resetStream_fast (LZ4_stream_t* streamPtr);

/* Resets streamPtr, then references the last 64 KB of the dictionary, which must remain available.
 * @return : loaded size */
LZ4LIB_API int LZ4_loadDict (LZ4_stream_t* streamPtr, const char* dictionary, int dictSize);

/* same as LZ4_loadDict(), referencing the dictionary more thoroughly : slower to load, compresses better */
LZ4LIB_API int LZ4_loadDictSlow(LZ4_stream_t* streamPtr, const char* dictionary, int dictSize);

/* workingStream references in place, without copy, a dictionaryStream prepared by LZ4_loadDict() or LZ4_loadDictSlow()
 * (NULL : detach). It replaces the stream history and stays attached for the next compression call only.
 * dictionaryStream and its buffer must remain unchanged meanwhile. */
LZ4LIB_API void
LZ4_attach_dictionary(LZ4_stream_t* workingStream,
                const LZ4_stream_t* dictionaryStream);

/* The previous 64 KB of src data must remain present and unmodified at the same address.
 * @return : size of the compressed block, or 0 on error, after which the stream can only be reset or freed. */
LZ4LIB_API int LZ4_compress_fast_continue (LZ4_stream_t* streamPtr, const char* src, char* dst, int srcSize, int dstCapacity, int acceleration);

/* Moves the last (up to 64 KB) history into safeBuffer, where the stream keeps using it.
 * @return : saved size (<= maxDictSize) */
LZ4LIB_API int LZ4_saveDict (LZ4_stream_t* streamPtr, char* safeBuffer, int maxDictSize);


/* Streaming decompression : tracks where previously decoded data stands */
typedef union LZ4_streamDecode_u LZ4_streamDecode_t;

#if !defined(RC_INVOKED)
LZ4_NOALLOC_WARNING LZ4LIB_API LZ4_streamDecode_t* LZ4_createStreamDecode(void);
LZ4LIB_API int                 LZ4_freeStreamDecode (LZ4_streamDecode_t* LZ4_stream);
#endif

/* Starts a new stream of blocks, with an optional dictionary (NULL or 0 : none), which must remain available.
 * @return : 1 if OK, 0 if error */
LZ4LIB_API int LZ4_setStreamDecode (LZ4_streamDecode_t* LZ4_streamDecode, const char* dictionary, int dictSize);

/* minimum size of a decoding ring buffer for blocks of up to maxBlockSize, or 0 when maxBlockSize is invalid */
LZ4LIB_API int LZ4_decoderRingBufferSize(int maxBlockSize);
#define LZ4_DECODER_RING_BUFFER_SIZE(maxBlockSize) (65536 + 64 + (maxBlockSize))

/* Decodes one whole block, which can reference previously decoded blocks : their last 64 KB must remain
 * available where they were decoded (else save them and call LZ4_setStreamDecode()).
 * A ring buffer must be at least LZ4_decoderRingBufferSize(maxBlockSize) large,
 * or follow the compression buffer exactly, or be larger than it by maxBlockSize + 64 bytes. */
LZ4LIB_API int
LZ4_decompress_safe_continue (LZ4_streamDecode_t* LZ4_streamDecode,
                        const char* src, char* dst,
                        int srcSize, int dstCapacity);

/* stateless : the dictionary is given at each call. Faster when dst == dictStart + dictSize. */
LZ4LIB_API int
LZ4_decompress_safe_usingDict(const char* src, char* dst,
                              int srcSize, int dstCapacity,
                              const char* dictStart, int dictSize);

LZ4LIB_API int
LZ4_decompress_safe_partial_usingDict(const char* src, char* dst,
                                      int compressedSize,
                                      int targetOutputSize, int maxOutputSize,
                                      const char* dictStart, int dictSize);

#endif /* LZ4_H_2983827168210 */


/* Unstable declarations, for programs statically linked with the library :
 * define LZ4_STATIC_LINKING_ONLY before inclusion to get them,
 * and LZ4_PUBLISH_STATIC_FUNCTIONS when building a dynamic library to export them. */
#ifdef LZ4_STATIC_LINKING_ONLY

#ifndef LZ4_STATIC_3504398509
#define LZ4_STATIC_3504398509

#ifdef LZ4_PUBLISH_STATIC_FUNCTIONS
# define LZ4LIB_STATIC_API LZ4LIB_API
#else
# define LZ4LIB_STATIC_API
#endif

#define LZ4_ACCELERATION_DEFAULT 1
#define LZ4_ACCELERATION_MAX 65537

/* same as LZ4_compress_fast_extState(), on a state already initialized : skips the initialization */
LZ4LIB_STATIC_API int LZ4_compress_fast_extState_fastReset (void* state, const char* src, char* dst, int srcSize, int dstCapacity, int acceleration);

LZ4LIB_STATIC_API int LZ4_compress_destSize_extState(void* state, const char* src, char* dst, int* srcSizePtr, int targetDstSize, int acceleration);

/* Decodes the beginning of a block whose end is not available yet : stops before the first sequence
 * which is not entirely within *srcSizePtr input bytes, doesn't fit into dstCapacity, or is invalid.
 * The last literals of a block are never decoded : a regular decoder completes it,
 * with the decoded bytes as history (dictStart, dictSize : previous history, can be NULL, 0).
 * @return : decoded size (0 : more input needed), *srcSizePtr receiving the input size consumed ;
 *           or -1 on invalid parameters. Bytes of dst beyond the decoded size can be modified. */
LZ4LIB_STATIC_API int LZ4_decompress_incomplete(const char* src, char* dst, int* srcSizePtr, int dstCapacity,
                                                const char* dictStart, int dictSize);

/* In-place operation : input at the end of the buffer, output from its beginning.
 * The decoder writes up to 63 bytes beyond a copy, and incompressible data expands by up to (size >> 8) + 2. */
#define LZ4_DECOMPRESS_INPLACE_MARGIN(compressedSize)          (((compressedSize) >> 8) + 65)
#define LZ4_DECOMPRESS_INPLACE_BUFFER_SIZE(decompressedSize)   ((decompressedSize) + LZ4_DECOMPRESS_INPLACE_MARGIN(decompressedSize))

#ifndef LZ4_DISTANCE_MAX   /* history window size, <= 65535 */
#  define LZ4_DISTANCE_MAX 65535
#endif

#define LZ4_COMPRESS_INPLACE_MARGIN                           (LZ4_DISTANCE_MAX + 32)
#define LZ4_COMPRESS_INPLACE_BUFFER_SIZE(maxCompressedSize)   ((maxCompressedSize) + LZ4_COMPRESS_INPLACE_MARGIN)

#endif   /* LZ4_STATIC_3504398509 */
#endif   /* LZ4_STATIC_LINKING_ONLY */


#ifndef LZ4_H_98237428734687
#define LZ4_H_98237428734687

/* Private definitions : only there to size LZ4_stream_t and LZ4_streamDecode_t, members are not API */
#define LZ4_HASHLOG   (LZ4_MEMORY_USAGE-2)
#define LZ4_HASHTABLESIZE (1 << LZ4_MEMORY_USAGE)
#define LZ4_HASH_SIZE_U32 (1 << LZ4_HASHLOG)

#if defined(__cplusplus) || (defined (__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L))
  typedef int8_t         LZ4_i8;
  typedef unsigned char  LZ4_byte;
  typedef uint16_t       LZ4_u16;
  typedef uint32_t       LZ4_u32;
#else
  typedef   signed char  LZ4_i8;
  typedef unsigned char  LZ4_byte;
  typedef unsigned short LZ4_u16;
  typedef unsigned int   LZ4_u32;
#endif

typedef struct LZ4_stream_t_internal LZ4_stream_t_internal;
struct LZ4_stream_t_internal {
    LZ4_u32 hashTable[LZ4_HASH_SIZE_U32];
    const LZ4_byte* dictionary;
    const LZ4_stream_t_internal* dictCtx;
    LZ4_u32 currentOffset;
    LZ4_u32 tableType;
    LZ4_u32 dictSize;
};

#define LZ4_STREAM_MINSIZE  ((1UL << (LZ4_MEMORY_USAGE)) + 32)
union LZ4_stream_u {
    char minStateSize[LZ4_STREAM_MINSIZE];
    LZ4_stream_t_internal internal_donotuse;
};

/* Initializes any buffer as an LZ4_stream_t, garbage included.
 * @return : the stream, or NULL when the buffer is too small or misaligned */
LZ4LIB_API LZ4_stream_t* LZ4_initStream (void* stateBuffer, size_t size);

typedef struct {
    const LZ4_byte* externalDict;
    const LZ4_byte* prefixEnd;
    size_t extDictSize;
    size_t prefixSize;
} LZ4_streamDecode_t_internal;

#define LZ4_STREAMDECODE_MINSIZE 32
union LZ4_streamDecode_u {
    char minStateSize[LZ4_STREAMDECODE_MINSIZE];
    LZ4_streamDecode_t_internal internal_donotuse;
} ;


/* Obsolete functions.
 * LZ4_decompress_fast*() don't know the input size, and trust the input : they can read out of bounds on invalid data.
 * originalSize : decompressed size, exactly. @return : number of input bytes read, or a negative value on detected error. */
LZ4_DEPRECATED("This function is deprecated and unsafe. Consider using LZ4_decompress_safe_partial() instead")
LZ4LIB_API int LZ4_decompress_fast (const char* src, char* dst, int originalSize);
LZ4_DEPRECATED("This function is deprecated and unsafe. Consider migrating towards LZ4_decompress_safe_continue() instead. "
               "Note that the contract will change (requires block's compressed size, instead of decompressed size)")
LZ4LIB_API int LZ4_decompress_fast_continue (LZ4_streamDecode_t* LZ4_streamDecode, const char* src, char* dst, int originalSize);
LZ4_DEPRECATED("This function is deprecated and unsafe. Consider using LZ4_decompress_safe_partial_usingDict() instead")
LZ4LIB_API int LZ4_decompress_fast_usingDict (const char* src, char* dst, int originalSize, const char* dictStart, int dictSize);

LZ4_DEPRECATED("use LZ4_initStream(s, sizeof(*s)) instead") LZ4LIB_API void LZ4_resetStream (LZ4_stream_t* streamPtr);


#endif /* LZ4_H_98237428734687 */


#if defined (__cplusplus)
}
#endif
