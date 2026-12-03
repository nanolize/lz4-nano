/*
   LZ4F - LZ4-Frame library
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

#ifndef LZ4F_H_09782039843
#define LZ4F_H_09782039843

#include <stddef.h>   /* size_t */

#if defined (__cplusplus)
extern "C" {
#endif

#ifndef LZ4FLIB_VISIBILITY
#  if defined(__GNUC__) && (__GNUC__ >= 4)
#    define LZ4FLIB_VISIBILITY __attribute__ ((visibility ("default")))
#  else
#    define LZ4FLIB_VISIBILITY
#  endif
#endif
#if defined(LZ4_DLL_EXPORT) && (LZ4_DLL_EXPORT==1)
#  define LZ4FLIB_API __declspec(dllexport) LZ4FLIB_VISIBILITY
#elif defined(LZ4_DLL_IMPORT) && (LZ4_DLL_IMPORT==1)
#  define LZ4FLIB_API __declspec(dllimport) LZ4FLIB_VISIBILITY
#else
#  define LZ4FLIB_API LZ4FLIB_VISIBILITY
#endif

/* LZ4F_DEPRECATE(x) : obsolete name x of an enumerator or type, replaced by LZ4F_##x
 * LZ4F_DEPRECATED(message) : goes before the declaration of a deprecated function */
#ifdef LZ4F_DISABLE_DEPRECATE_WARNINGS
#  define LZ4F_DEPRECATE(x) x
#  define LZ4F_DEPRECATED(message)
#else
#  if !defined(_MSC_VER) && (defined(__clang__) || (defined(__GNUC__) && (__GNUC__ >= 6)))
#    define LZ4F_DEPRECATE(x) x __attribute__((deprecated("use LZ4F_" #x " instead")))
#  else
#    define LZ4F_DEPRECATE(x) x
#  endif
#  if defined (__cplusplus) && (__cplusplus >= 201402)
#    define LZ4F_DEPRECATED(message) [[deprecated(message)]]
#  elif defined(_MSC_VER)
#    define LZ4F_DEPRECATED(message) __declspec(deprecated(message))
#  elif defined(__clang__) || (defined(__GNUC__) && (__GNUC__ * 10 + __GNUC_MINOR__ >= 45))
#    define LZ4F_DEPRECATED(message) __attribute__((deprecated(message)))
#  elif defined(__GNUC__) && (__GNUC__ * 10 + __GNUC_MINOR__ >= 31)
#    define LZ4F_DEPRECATED(message) __attribute__((deprecated))
#  else
#    define LZ4F_DEPRECATED(message)
#  endif
#endif

/* functions which allocate by themselves always fail in a build without default allocator */
#if (defined(LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION) || (defined(LZ4_FREESTANDING) && (LZ4_FREESTANDING == 1))) \
    && !defined(LZ4_USER_MEMORY_FUNCTIONS)
#  define LZ4F_NOALLOC_WARNING LZ4F_DEPRECATED("always fails without allocator : use the _advanced() variant, with LZ4F_CustomMem")
#else
#  define LZ4F_NOALLOC_WARNING
#endif


/* ---   Errors   --- */
typedef size_t LZ4F_errorCode_t;

LZ4FLIB_API unsigned    LZ4F_isError(LZ4F_errorCode_t code);
LZ4FLIB_API const char* LZ4F_getErrorName(LZ4F_errorCode_t code);


/* ---   Frame parameters   --- */
#ifdef LZ4F_ENABLE_OBSOLETE_ENUMS
#  define LZ4F_OBSOLETE_ENUM(x) , LZ4F_DEPRECATE(x) = LZ4F_##x
#else
#  define LZ4F_OBSOLETE_ENUM(x)
#endif

typedef enum {
    LZ4F_default=0,
    LZ4F_max64KB=4,
    LZ4F_max256KB=5,
    LZ4F_max1MB=6,
    LZ4F_max4MB=7
    LZ4F_OBSOLETE_ENUM(max64KB)
    LZ4F_OBSOLETE_ENUM(max256KB)
    LZ4F_OBSOLETE_ENUM(max1MB)
    LZ4F_OBSOLETE_ENUM(max4MB)
} LZ4F_blockSizeID_t;

typedef enum {
    LZ4F_blockLinked=0,
    LZ4F_blockIndependent
    LZ4F_OBSOLETE_ENUM(blockLinked)
    LZ4F_OBSOLETE_ENUM(blockIndependent)
} LZ4F_blockMode_t;

typedef enum {
    LZ4F_noContentChecksum=0,
    LZ4F_contentChecksumEnabled
    LZ4F_OBSOLETE_ENUM(noContentChecksum)
    LZ4F_OBSOLETE_ENUM(contentChecksumEnabled)
} LZ4F_contentChecksum_t;

typedef enum {
    LZ4F_noBlockChecksum=0,
    LZ4F_blockChecksumEnabled
} LZ4F_blockChecksum_t;

typedef enum {
    LZ4F_frame=0,
    LZ4F_skippableFrame
    LZ4F_OBSOLETE_ENUM(skippableFrame)
} LZ4F_frameType_t;

#ifdef LZ4F_ENABLE_OBSOLETE_ENUMS
typedef LZ4F_blockSizeID_t LZ4F_DEPRECATE(blockSizeID_t);
typedef LZ4F_blockMode_t LZ4F_DEPRECATE(blockMode_t);
typedef LZ4F_frameType_t LZ4F_DEPRECATE(frameType_t);
typedef LZ4F_contentChecksum_t LZ4F_DEPRECATE(contentChecksum_t);
#endif

/* zero (memset() or LZ4F_INIT_FRAMEINFO) selects every default */
typedef struct {
  LZ4F_blockSizeID_t     blockSizeID;         /* 0 : LZ4F_max64KB */
  LZ4F_blockMode_t       blockMode;           /* 0 : LZ4F_blockLinked */
  LZ4F_contentChecksum_t contentChecksumFlag; /* 1 : the frame ends with a 32-bit checksum of its decoded content */
  LZ4F_frameType_t       frameType;           /* read-only */
  unsigned long long     contentSize;         /* decoded size ; 0 : unknown */
  unsigned               dictID;              /* 0 : none */
  LZ4F_blockChecksum_t   blockChecksumFlag;   /* 1 : each block is followed by a 32-bit checksum of its stored bytes */
} LZ4F_frameInfo_t;

#define LZ4F_INIT_FRAMEINFO   { LZ4F_max64KB, LZ4F_blockLinked, LZ4F_noContentChecksum, LZ4F_frame, 0ULL, 0U, LZ4F_noBlockChecksum }

/* zero (memset() or LZ4F_INIT_PREFERENCES) selects every default ; reserved fields must be zero */
typedef struct {
  LZ4F_frameInfo_t frameInfo;
  int      compressionLevel;    /* 0 : fast mode ; < 0 : faster (acceleration) ; > LZ4HC_CLEVEL_MAX counts as LZ4HC_CLEVEL_MAX */
  unsigned autoFlush;           /* 1 : every LZ4F_compressUpdate() outputs all its input */
  unsigned favorDecSpeed;       /* 1 : parser favors decompression speed (levels >= LZ4HC_CLEVEL_OPT_MIN) */
  unsigned nbWorkers;           /* 0 : single-threaded ; >= 1 : input is cut into jobs of LZ4F_MT_JOBSIZE, compressed by that many
                                 * worker threads (capped at LZ4F_getMaxNbWorkers()) when the library is built with LZ4F_MULTITHREAD.
                                 * Output never depends on the value (>= 1) nor on scheduling ; with independent blocks
                                 * it is the same as with 0 ; without autoFlush, output lags behind input by whole jobs. */
  unsigned reserved1;
  unsigned reserved0;
} LZ4F_preferences_t;

#define LZ4F_INIT_PREFERENCES   { LZ4F_INIT_FRAMEINFO, 0, 0u, 0u, 0u, 0u, 0u }


/* ---   One-shot compression   --- */

/* preferencesPtr can be NULL (defaults). Always succeeds when dstCapacity >= LZ4F_compressFrameBound(srcSize, preferencesPtr).
 * @return : size of the frame written into dstBuffer, or an error code */
LZ4FLIB_API size_t LZ4F_compressFrame(void* dstBuffer, size_t dstCapacity,
                                const void* srcBuffer, size_t srcSize,
                                const LZ4F_preferences_t* preferencesPtr);

LZ4FLIB_API size_t LZ4F_compressFrameBound(size_t srcSize, const LZ4F_preferences_t* preferencesPtr);

LZ4FLIB_API int LZ4F_compressionLevel_max(void);


/* ---   Streaming compression   --- */
typedef struct LZ4F_cctx_s LZ4F_cctx;
typedef LZ4F_cctx* LZ4F_compressionContext_t;   /* older name */

/* what the caller keeps unmodified after LZ4F_compressUpdate() returns */
typedef enum {
    LZ4F_srcUnstable = 0,         /* nothing */
    LZ4F_srcStable = 1,           /* the last 64 KB of input, during next invocations */
    LZ4F_srcStableUntilFlush = 2  /* also all of src, until LZ4F_flush() or LZ4F_compressEnd() returns
                                   * (with autoFlush : until the invocation returns) or the frame is abandoned */
} LZ4F_stableSrc_t;

/* zero selects every default ; reserved fields must be zero */
typedef struct {
  unsigned stableSrc;    /* a LZ4F_stableSrc_t value */
  unsigned uncompressed; /* 1 : LZ4F_compressUpdate() stores src as uncompressed blocks */
  unsigned reserved1;
  unsigned reserved0;
} LZ4F_compressOptions_t;

#define LZ4F_VERSION 100    /* changes with an incompatible API change */
LZ4FLIB_API unsigned LZ4F_getVersion(void);

/* @version must be LZ4F_VERSION, @cctxPtr != NULL. A context serves any number of frames, one after another.
 * LZ4F_freeCompressionContext() accepts NULL and always returns 0. */
LZ4F_NOALLOC_WARNING LZ4FLIB_API LZ4F_errorCode_t LZ4F_createCompressionContext(LZ4F_cctx** cctxPtr, unsigned version);
LZ4FLIB_API LZ4F_errorCode_t LZ4F_freeCompressionContext(LZ4F_cctx* cctx);

#define LZ4F_HEADER_SIZE_MIN  7
#define LZ4F_HEADER_SIZE_MAX 19

/* sizes in bytes ; the highest bit of a block header tells that the block is stored uncompressed */
#define LZ4F_BLOCK_HEADER_SIZE 4
#define LZ4F_BLOCK_CHECKSUM_SIZE 4
#define LZ4F_CONTENT_CHECKSUM_SIZE 4
#define LZ4F_ENDMARK_SIZE 4

/* Starts a frame : writes its header (LZ4F_HEADER_SIZE_MAX bytes always suffice). prefsPtr can be NULL.
 * Rejected arguments leave a frame in progress untouched ; any other failure abandons it.
 * @return : header size, or an error code */
LZ4FLIB_API size_t LZ4F_compressBegin(LZ4F_cctx* cctx,
                                      void* dstBuffer, size_t dstCapacity,
                                      const LZ4F_preferences_t* prefsPtr);

/* dstCapacity which guarantees success of one LZ4F_compressUpdate() of srcSize bytes ;
 * with srcSize == 0, of LZ4F_flush() and LZ4F_compressEnd() (with nbWorkers >= 1 : of one job per invocation).
 * prefsPtr == NULL covers the worst case. Frame header excluded, frame footer included. */
LZ4FLIB_API size_t LZ4F_compressBound(size_t srcSize, const LZ4F_preferences_t* prefsPtr);

/* Consumes all of srcBuffer. cOptPtr can be NULL. After an error, the frame can't be continued :
 * operations fail until the next LZ4F_compressBegin().
 * @return : nb of bytes written into dstBuffer (0 when input was only buffered), or an error code */
LZ4FLIB_API size_t LZ4F_compressUpdate(LZ4F_cctx* cctx,
                                       void* dstBuffer, size_t dstCapacity,
                                 const void* srcBuffer, size_t srcSize,
                                 const LZ4F_compressOptions_t* cOptPtr);

/* Outputs everything buffered. An invocation either fills dstBuffer or completes the flush :
 * while it returns dstCapacity, invoke it again. dstCapacity == 0 is an error when output remains.
 * @return : nb of bytes written into dstBuffer, or an error code */
LZ4FLIB_API size_t LZ4F_flush(LZ4F_cctx* cctx,
                              void* dstBuffer, size_t dstCapacity,
                        const LZ4F_compressOptions_t* cOptPtr);

/* Flushes, then ends the frame (endMark, optional content checksum). An invocation either fills dstBuffer
 * or completes the frame : while it returns dstCapacity, invoke it again. dstCapacity == 0 is an error.
 * @return : nb of bytes written into dstBuffer, or an error code */
LZ4FLIB_API size_t LZ4F_compressEnd(LZ4F_cctx* cctx,
                                    void* dstBuffer, size_t dstCapacity,
                              const LZ4F_compressOptions_t* cOptPtr);


/* ---   Decompression   --- */
typedef struct LZ4F_dctx_s LZ4F_dctx;
typedef LZ4F_dctx* LZ4F_decompressionContext_t;   /* older name */

/* values of LZ4F_decompressOptions_t.skipChecksums */
typedef enum {
    LZ4F_verifyChecksums = 0,
    LZ4F_skipAllChecksums = 1,
    LZ4F_skipContentChecksum = 2,
    LZ4F_skipBlockChecksums = 3
} LZ4F_skipChecksums_t;

typedef struct {
  unsigned stableDst;     /* 1 : the last 64 KB of decoded data stay where they were written, up to the end of the frame */
  unsigned skipChecksums; /* a LZ4F_skipChecksums_t value ; what is skipped stays skipped for the rest of the frame */
  unsigned reserved1;
  unsigned reserved0;
} LZ4F_decompressOptions_t;

/* @version must be LZ4F_VERSION. LZ4F_freeDecompressionContext() returns 0 when the last frame was decoded entirely. */
LZ4F_NOALLOC_WARNING LZ4FLIB_API LZ4F_errorCode_t LZ4F_createDecompressionContext(LZ4F_dctx** dctxPtr, unsigned version);
LZ4FLIB_API LZ4F_errorCode_t LZ4F_freeDecompressionContext(LZ4F_dctx* dctx);

#define LZ4F_MAGICNUMBER 0x184D2204U
#define LZ4F_MAGIC_SKIPPABLE_START 0x184D2A50U
#define LZ4F_MIN_SIZE_TO_KNOW_HEADER_LENGTH 5

/* srcSize >= LZ4F_MIN_SIZE_TO_KNOW_HEADER_LENGTH. @return : size of the frame header starting at src, or an error code */
LZ4FLIB_API size_t LZ4F_headerSize(const void* src, size_t srcSize);

/* Before decoding : reads a whole frame header from srcBuffer, *srcSizePtr becomes its size.
 * Once decoding started : reads nothing (*srcSizePtr = 0), reports the parameters of the current frame ;
 * with *srcSizePtr == 0 after the end of a frame, those of that frame, and returns 0.
 * @return : hint of the input LZ4F_decompress() expects next, or an error code */
LZ4FLIB_API size_t
LZ4F_getFrameInfo(LZ4F_dctx* dctx,
                  LZ4F_frameInfo_t* frameInfoPtr,
            const void* srcBuffer, size_t* srcSizePtr);

/* Decodes as much as possible : *srcSizePtr in : bytes available, out : bytes consumed ;
 * *dstSizePtr in : capacity, out : bytes written. dOptPtr can be NULL.
 * @return : 0 at the end of a frame ; else a hint of the input expected next, which reaches the end of the
 *           next block header (providing exactly that amount stops decoding right after a block header) ;
 *           or an error code : dctx then needs LZ4F_resetDecompressionContext() */
LZ4FLIB_API size_t
LZ4F_decompress(LZ4F_dctx* dctx,
                void* dstBuffer, size_t* dstSizePtr,
          const void* srcBuffer, size_t* srcSizePtr,
          const LZ4F_decompressOptions_t* dOptPtr);

LZ4FLIB_API void LZ4F_resetDecompressionContext(LZ4F_dctx* dctx);


/* ---   Dictionary   --- */

/* dictBuffer must outlive the frame ; only its last 64 KB are used */
LZ4FLIB_API size_t
LZ4F_compressBegin_usingDict(LZ4F_cctx* cctx,
                            void* dstBuffer, size_t dstCapacity,
                      const void* dictBuffer, size_t dictSize,
                      const LZ4F_preferences_t* prefsPtr);

/* dict must stay accessible during the whole frame */
LZ4FLIB_API size_t
LZ4F_decompress_usingDict(LZ4F_dctx* dctxPtr,
                          void* dstBuffer, size_t* dstSizePtr,
                    const void* srcBuffer, size_t* srcSizePtr,
                    const void* dict, size_t dictSize,
                    const LZ4F_decompressOptions_t* decompressOptionsPtr);

/* digested dictionary : holds a copy of dictBuffer, read-only once created, can serve several contexts at a time */
typedef struct LZ4F_CDict_s LZ4F_CDict;

LZ4F_NOALLOC_WARNING LZ4FLIB_API LZ4F_CDict* LZ4F_createCDict(const void* dictBuffer, size_t dictSize);
LZ4FLIB_API void        LZ4F_freeCDict(LZ4F_CDict* CDict);

/* cdict can be NULL ; each independent block uses the dictionary */
LZ4FLIB_API size_t
LZ4F_compressFrame_usingCDict(LZ4F_cctx* cctx,
                              void* dst, size_t dstCapacity,
                        const void* src, size_t srcSize,
                        const LZ4F_CDict* cdict,
                        const LZ4F_preferences_t* preferencesPtr);

/* cdict must outlive the frame */
LZ4FLIB_API size_t
LZ4F_compressBegin_usingCDict(LZ4F_cctx* cctx,
                              void* dstBuffer, size_t dstCapacity,
                        const LZ4F_CDict* cdict,
                        const LZ4F_preferences_t* prefsPtr);


#if defined (__cplusplus)
}
#endif

#endif  /* LZ4F_H_09782039843 */

#if defined(LZ4F_STATIC_LINKING_ONLY) && !defined(LZ4F_H_STATIC_09782039843)
#define LZ4F_H_STATIC_09782039843

/* Unstable declarations : for callers linked statically against the library.
 * LZ4F_PUBLISH_STATIC_FUNCTIONS exports them from the dynamic library too. */

#if defined (__cplusplus)
extern "C" {
#endif

#ifdef LZ4F_PUBLISH_STATIC_FUNCTIONS
# define LZ4FLIB_STATIC_API LZ4FLIB_API
#else
# define LZ4FLIB_STATIC_API
#endif

#define LZ4F_LIST_ERRORS(ITEM) \
        ITEM(OK_NoError) \
        ITEM(ERROR_GENERIC) \
        ITEM(ERROR_maxBlockSize_invalid) \
        ITEM(ERROR_blockMode_invalid) \
        ITEM(ERROR_parameter_invalid) \
        ITEM(ERROR_compressionLevel_invalid) \
        ITEM(ERROR_headerVersion_wrong) \
        ITEM(ERROR_blockChecksum_invalid) \
        ITEM(ERROR_reservedFlag_set) \
        ITEM(ERROR_allocation_failed) \
        ITEM(ERROR_srcSize_tooLarge) \
        ITEM(ERROR_dstCapacity_tooSmall) \
        ITEM(ERROR_frameHeader_incomplete) \
        ITEM(ERROR_frameType_unknown) \
        ITEM(ERROR_frameSize_wrong) \
        ITEM(ERROR_srcPtr_wrong) \
        ITEM(ERROR_decompressionFailed) \
        ITEM(ERROR_headerChecksum_invalid) \
        ITEM(ERROR_contentChecksum_invalid) \
        ITEM(ERROR_frameDecoding_alreadyStarted) \
        ITEM(ERROR_compressionState_uninitialized) \
        ITEM(ERROR_parameter_null) \
        ITEM(ERROR_io_write) \
        ITEM(ERROR_io_read) \
        ITEM(ERROR_maxCode)

#define LZ4F_GENERATE_ENUM(ENUM) LZ4F_##ENUM,

typedef enum { LZ4F_LIST_ERRORS(LZ4F_GENERATE_ENUM)
              _LZ4F_dummy_error_enum_for_c89_never_used } LZ4F_errorCodes;

#define LZ4F_ERROR_dstMaxSize_tooSmall LZ4F_ERROR_dstCapacity_tooSmall   /* former name */

LZ4FLIB_STATIC_API LZ4F_errorCodes LZ4F_getErrorCode(size_t functionResult);

/* @return : block size in bytes, or an error code for an invalid blockSizeID */
LZ4FLIB_STATIC_API size_t LZ4F_getBlockSize(LZ4F_blockSizeID_t blockSizeID);

/* @return : cap applied to LZ4F_preferences_t.nbWorkers ; 0 in a library built without LZ4F_MULTITHREAD */
LZ4FLIB_STATIC_API unsigned LZ4F_getMaxNbWorkers(void);

/* Jobs of multi-threaded compression hold a whole nb of blocks up to this size, or one larger block.
 * Another value changes the output of linked blocks. */
#ifndef LZ4F_MT_JOBSIZE
#  define LZ4F_MT_JOBSIZE (512 << 10)
#endif

LZ4F_DEPRECATED("use LZ4F_compressUpdate() with LZ4F_compressOptions_t.uncompressed instead")
LZ4FLIB_STATIC_API size_t
LZ4F_uncompressedUpdate(LZ4F_cctx* cctx,
                        void* dstBuffer, size_t dstCapacity,
                  const void* srcBuffer, size_t srcSize,
                  const LZ4F_compressOptions_t* cOptPtr);

/* Prepares dctx to decode a frame from one of its block headers, at @decodedPos of the frame's content.
 * @dict : linked blocks : the (up to) 64 KB decoded before the block, after the frame's dictionary when shorter ;
 * independent blocks : the frame's dictionary, or NULL. It must stay accessible until the end of the frame.
 * The content checksum is not verified. @return : 0, or an error code */
LZ4FLIB_STATIC_API size_t
LZ4F_resumeFrame(LZ4F_dctx* dctx, const LZ4F_frameInfo_t* frameInfo,
                 unsigned long long decodedPos,
                 const void* dict, size_t dictSize);

/* @enable != 0 : the first block of each frame is output while it arrives, unless it has a checksum.
 * Applies from the next frame start, and to the following frames. */
LZ4FLIB_STATIC_API void LZ4F_setProgressiveDecoding(LZ4F_dctx* dctx, unsigned enable);

typedef void* (*LZ4F_AllocFunction) (void* opaqueState, size_t size);
typedef void* (*LZ4F_CallocFunction) (void* opaqueState, size_t size);
typedef void  (*LZ4F_FreeFunction) (void* opaqueState, void* address);
typedef struct {
    LZ4F_AllocFunction customAlloc;
    LZ4F_CallocFunction customCalloc; /* optional : customAlloc + memset otherwise */
    LZ4F_FreeFunction customFree;
    void* opaqueState;
} LZ4F_CustomMem;
static
#ifdef __GNUC__
__attribute__((__unused__))
#endif
LZ4F_CustomMem const LZ4F_defaultCMem = { NULL, NULL, NULL, NULL };  /* selects the default allocator */

LZ4FLIB_STATIC_API LZ4F_cctx* LZ4F_createCompressionContext_advanced(LZ4F_CustomMem customMem, unsigned version);
LZ4FLIB_STATIC_API LZ4F_dctx* LZ4F_createDecompressionContext_advanced(LZ4F_CustomMem customMem, unsigned version);
LZ4FLIB_STATIC_API LZ4F_CDict* LZ4F_createCDict_advanced(LZ4F_CustomMem customMem, const void* dictBuffer, size_t dictSize);

/* memory held by the context, in bytes */
LZ4FLIB_STATIC_API size_t LZ4F_cctx_size(const LZ4F_cctx* cctx);
LZ4FLIB_STATIC_API size_t LZ4F_dctx_size(const LZ4F_dctx* dctx);

#if defined (__cplusplus)
}
#endif

#endif  /* defined(LZ4F_STATIC_LINKING_ONLY) && !defined(LZ4F_H_STATIC_09782039843) */
