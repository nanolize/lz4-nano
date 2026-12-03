/*
 * LZ4 file library
 * Copyright (c) Yann Collet and LZ4 contributors. All rights reserved.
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

#include <string.h>
#include "lz4.h"   /* LZ4_FREESTANDING selects LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION there */
#include "lz4file.h"

/* allocator used where LZ4F_CustomMem names none */
#if defined(LZ4_USER_MEMORY_FUNCTIONS)
void* LZ4_malloc(size_t s);
void  LZ4_free(void* p);
#  define LZ4FILE_MALLOC(s)    LZ4_malloc(s)
#  define LZ4FILE_FREE(p)      LZ4_free(p)
#elif defined(LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION)
#  define LZ4FILE_MALLOC(s)    NULL
#  define LZ4FILE_FREE(p)      ((void)(p))
#else
#  include <stdlib.h>
#  define LZ4FILE_MALLOC(s)    malloc(s)
#  define LZ4FILE_FREE(p)      free(p)
#endif

static void* LZ4FILE_alloc(size_t size, LZ4F_CustomMem cmem)
{
    if (cmem.customAlloc) return cmem.customAlloc(cmem.opaqueState, size);
    return LZ4FILE_MALLOC(size);
}

static void LZ4FILE_release(void* p, LZ4F_CustomMem cmem)
{
    if (!p) return;
    if (cmem.customFree) cmem.customFree(cmem.opaqueState, p);
    else LZ4FILE_FREE(p);
}

#define LZ4FILE_ERR(name) ((LZ4F_errorCode_t)-(ptrdiff_t)LZ4F_ERROR_##name)

typedef unsigned long long LZ4FILE_pos;


/* ---   Reading   --- */

/* Positions where decoding can restart, recorded while reading, at least LZ4FILE_RESUME_SPAN decoded bytes apart :
 * starts of frames, and starts of blocks within frames of independent blocks. The start of the file is implied. */
#ifdef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
#  define LZ4FILE_RESUME_SPAN 64
#else
#  define LZ4FILE_RESUME_SPAN (1 << 20)
#endif
#define LZ4FILE_SKIP_BUFFER_SIZE (64 << 10)
#define LZ4FILE_SHORTEST_FRAME 8   /* a skippable frame without content */

typedef struct {
    LZ4FILE_pos cPos;         /* within compressed data : first byte of a frame, or of a block header */
    LZ4FILE_pos dPos;         /* the same place within decoded data */
    LZ4FILE_pos frameDPos;    /* block : where its frame starts within decoded data */
    LZ4F_frameInfo_t frameInfo;   /* block : parameters of its frame */
    int isBlock;
} LZ4FILE_resumePoint;

struct LZ4_readFile_s {
    LZ4F_dctx* dctx;
    FILE* fp;
    unsigned char* src;       /* compressed data read from fp */
    size_t srcNext;           /* first byte of it not decoded yet */
    size_t srcSize;
    size_t srcCapacity;
    LZ4FILE_pos srcPos;       /* position of src within compressed data */
    LZ4FILE_pos decodedPos;   /* reading position within decoded data */
    LZ4FILE_pos frameDPos;    /* where the current frame starts within decoded data */
    size_t hint;              /* input the decoder expects, up to the end of the next block header ; 0 between frames */
    LZ4F_errorCode_t error;   /* decoding error : the decoder is stuck until restartFrom() */
    int seekable;
    LZ4FILE_resumePoint* points;   /* by increasing positions */
    size_t nbPoints;
    size_t pointsCapacity;
    unsigned char* skipBuf;   /* where LZ4F_seek() decodes what it skips */
    LZ4F_CustomMem cmem;
};

LZ4F_errorCode_t LZ4F_readClose(LZ4_readFile_t* lz4fRead)
{
    if (!lz4fRead) return LZ4FILE_ERR(parameter_null);
    LZ4F_freeDecompressionContext(lz4fRead->dctx);
    LZ4FILE_release(lz4fRead->src, lz4fRead->cmem);
    LZ4FILE_release(lz4fRead->points, lz4fRead->cmem);
    LZ4FILE_release(lz4fRead->skipBuf, lz4fRead->cmem);
    LZ4FILE_release(lz4fRead, lz4fRead->cmem);
    return LZ4F_OK_NoError;
}

/* reads the first frame header, and sizes src for the blocks of that frame */
static LZ4F_errorCode_t LZ4FILE_readHeader(LZ4_readFile_t* r)
{
    unsigned char header[LZ4F_HEADER_SIZE_MAX];
    LZ4F_frameInfo_t info;
    size_t const loaded = fread(header, 1, sizeof(header), r->fp);
    size_t consumed = loaded;
    size_t result;

    if (loaded < LZ4FILE_SHORTEST_FRAME) return LZ4FILE_ERR(io_read);
    result = LZ4F_getFrameInfo(r->dctx, &info, header, &consumed);
    if (LZ4F_isError(result)) return result;
    r->hint = result;
    /* a frame which isn't skippable has an endMark at least */
    if ((info.frameType != LZ4F_skippableFrame) && (loaded < LZ4F_HEADER_SIZE_MIN + LZ4F_ENDMARK_SIZE))
        return LZ4FILE_ERR(io_read);

    r->srcCapacity = LZ4F_getBlockSize(info.blockSizeID);
    if (LZ4F_isError(r->srcCapacity)) return LZ4FILE_ERR(maxBlockSize_invalid);
    r->src = (unsigned char*)LZ4FILE_alloc(r->srcCapacity, r->cmem);
    if (!r->src) return LZ4FILE_ERR(allocation_failed);
    r->srcPos = consumed;
    r->srcSize = loaded - consumed;
    memcpy(r->src, header + consumed, r->srcSize);
    return LZ4F_OK_NoError;
}

LZ4F_errorCode_t LZ4F_readOpen_advanced(LZ4_readFile_t** lz4fRead, FILE* fp, LZ4F_CustomMem customMem)
{
    LZ4_readFile_t* r;
    LZ4F_errorCode_t result;
    if (!lz4fRead) return LZ4FILE_ERR(parameter_null);
    *lz4fRead = NULL;
    if (!fp) return LZ4FILE_ERR(parameter_null);

    r = (LZ4_readFile_t*)LZ4FILE_alloc(sizeof(*r), customMem);
    if (!r) return LZ4FILE_ERR(allocation_failed);
    memset(r, 0, sizeof(*r));
    r->cmem = customMem;
    r->fp = fp;
    r->seekable = (ftell(fp) != -1L);   /* a pipe has no position */
    r->dctx = LZ4F_createDecompressionContext_advanced(customMem, LZ4F_VERSION);
    result = r->dctx ? LZ4FILE_readHeader(r) : LZ4FILE_ERR(allocation_failed);
    if (LZ4F_isError(result)) {
        LZ4F_readClose(r);
        return result;
    }
    *lz4fRead = r;
    return LZ4F_OK_NoError;
}

LZ4F_errorCode_t LZ4F_readOpen(LZ4_readFile_t** lz4fRead, FILE* fp)
{
    return LZ4F_readOpen_advanced(lz4fRead, fp, LZ4F_defaultCMem);
}

/* Records the current decoded position as a resume point, when far enough after the last one : a part decoded
 * again records nothing. A failed allocation only loses the point. @info : NULL at a frame start. */
static void LZ4FILE_addResumePoint(LZ4_readFile_t* r, LZ4FILE_pos cPos, const LZ4F_frameInfo_t* info)
{
    LZ4FILE_pos const lastDPos = r->nbPoints ? r->points[r->nbPoints - 1].dPos : 0;
    LZ4FILE_resumePoint* p;
    if (r->decodedPos < lastDPos + LZ4FILE_RESUME_SPAN) return;
    if (r->nbPoints == r->pointsCapacity) {
        size_t const capacity = r->pointsCapacity ? 2 * r->pointsCapacity : 64;
        p = (LZ4FILE_resumePoint*)LZ4FILE_alloc(capacity * sizeof(*p), r->cmem);
        if (!p) return;
        if (r->nbPoints) memcpy(p, r->points, r->nbPoints * sizeof(*p));
        LZ4FILE_release(r->points, r->cmem);
        r->points = p;
        r->pointsCapacity = capacity;
    }
    p = r->points + r->nbPoints++;
    memset(p, 0, sizeof(*p));
    p->cPos = cPos;
    p->dPos = r->decodedPos;
    p->frameDPos = r->frameDPos;
    if (info) {
        p->isBlock = 1;
        p->frameInfo = *info;
    }
}

/* what the decoder gets at once : up to the end of the next block header, or the shortest header of a next frame */
static size_t LZ4FILE_inputLimit(const LZ4_readFile_t* r)
{
    return r->hint ? r->hint : LZ4F_HEADER_SIZE_MIN;
}

size_t LZ4F_read(LZ4_readFile_t* lz4fRead, void* buf, size_t size)
{
    LZ4_readFile_t* const r = lz4fRead;
    size_t total = 0;
    if (!r || !buf) return LZ4FILE_ERR(parameter_null);
    if (LZ4F_isError(r->error)) return r->error;

    while (total < size) {
        size_t provided, consumed, produced = size - total;
        size_t status;
        LZ4FILE_pos cPos;

        if (r->srcNext == r->srcSize) {
            r->srcPos += r->srcSize;
            r->srcNext = 0;
            r->srcSize = fread(r->src, 1, r->srcCapacity, r->fp);
            if (!r->srcSize) {
                /* a read error, or a file which ends within a frame */
                if (ferror(r->fp) || r->hint) return LZ4FILE_ERR(io_read);
                break;
            }
        }
        provided = r->srcSize - r->srcNext;
        if (provided > LZ4FILE_inputLimit(r)) provided = LZ4FILE_inputLimit(r);
        consumed = provided;
        status = LZ4F_decompress(r->dctx, (char*)buf + total, &produced, r->src + r->srcNext, &consumed, NULL);
        if (LZ4F_isError(status)) {
            r->error = status;
            return status;
        }
        r->srcNext += consumed;
        r->decodedPos += produced;
        total += produced;
        cPos = r->srcPos + r->srcNext;

        if (!status) {   /* a frame ended : the next one starts here */
            r->frameDPos = r->decodedPos;
            LZ4FILE_addResumePoint(r, cPos, NULL);
        } else if ((consumed == provided) && (provided == LZ4FILE_inputLimit(r)) && (status > LZ4F_BLOCK_HEADER_SIZE)) {
            /* all of the hinted input is consumed, and a block is expected : it stopped right after a block header.
             * (after a frame header there is no block header yet, and LZ4F_getFrameInfo() fails) */
            LZ4F_frameInfo_t info;
            size_t noInput = 0;
            if ( !LZ4F_isError(LZ4F_getFrameInfo(r->dctx, &info, NULL, &noInput))
              && (info.frameType == LZ4F_frame) && (info.blockMode == LZ4F_blockIndependent) )
                LZ4FILE_addResumePoint(r, cPos - LZ4F_BLOCK_HEADER_SIZE, &info);
        }
        r->hint = status;
    }
    return total;
}

/* decoding restarts from @p ; NULL : from the start of the file */
static LZ4F_errorCode_t LZ4FILE_restartFrom(LZ4_readFile_t* r, const LZ4FILE_resumePoint* p)
{
    LZ4FILE_pos const cPos = p ? p->cPos : 0;
    long long delta = (long long)cPos - (long long)(r->srcPos + r->srcSize);   /* from where fp is */
    if (!r->seekable) return LZ4FILE_ERR(io_read);
    while (delta) {   /* by steps which fit a 32-bit long */
        long const stepMax = 1L << 30;
        long const step = (delta > stepMax) ? stepMax : (delta < -stepMax) ? -stepMax : (long)delta;
        if (fseek(r->fp, step, SEEK_CUR)) return LZ4FILE_ERR(io_read);
        delta -= step;
    }
    r->srcPos = cPos;
    r->srcSize = 0;
    r->srcNext = 0;
    r->decodedPos = p ? p->dPos : 0;
    r->frameDPos = r->decodedPos;
    r->hint = 0;
    if (p && p->isBlock) {
        size_t const result = LZ4F_resumeFrame(r->dctx, &p->frameInfo, p->dPos - p->frameDPos, NULL, 0);
        if (LZ4F_isError(result)) return result;
        r->hint = LZ4F_BLOCK_HEADER_SIZE;
        r->frameDPos = p->frameDPos;
    } else {
        LZ4F_resetDecompressionContext(r->dctx);
    }
    r->error = LZ4F_OK_NoError;
    return LZ4F_OK_NoError;
}

LZ4F_errorCode_t LZ4F_seek(LZ4_readFile_t* lz4fRead, long long offset, int origin)
{
    LZ4_readFile_t* const r = lz4fRead;
    LZ4FILE_pos target;
    if (!r) return LZ4FILE_ERR(parameter_null);

    if (origin == SEEK_SET) {
        if (offset < 0) return LZ4FILE_ERR(parameter_invalid);
        target = (LZ4FILE_pos)offset;
    } else if (origin == SEEK_CUR) {
        if ((offset < 0) && ((LZ4FILE_pos)-(offset + 1) >= r->decodedPos))
            return LZ4FILE_ERR(parameter_invalid);   /* before the start */
        target = r->decodedPos + (LZ4FILE_pos)offset;
    } else {
        return LZ4FILE_ERR(parameter_invalid);
    }

    /* last resume point at or before the target : needed backward, and saves decoding forward */
    {   size_t lo = 0, hi = r->nbPoints;
        const LZ4FILE_resumePoint* p;
        while (lo < hi) {
            size_t const mid = lo + (hi - lo) / 2;
            if (r->points[mid].dPos <= target) lo = mid + 1; else hi = mid;
        }
        p = lo ? r->points + lo - 1 : NULL;
        if ((target < r->decodedPos) || (p && (p->dPos > r->decodedPos) && r->seekable)) {
            LZ4F_errorCode_t const result = LZ4FILE_restartFrom(r, p);
            if (LZ4F_isError(result)) return result;
        }
    }

    if ((r->decodedPos < target) && !r->skipBuf) {
        r->skipBuf = (unsigned char*)LZ4FILE_alloc(LZ4FILE_SKIP_BUFFER_SIZE, r->cmem);
        if (!r->skipBuf) return LZ4FILE_ERR(allocation_failed);
    }
    while (r->decodedPos < target) {
        LZ4FILE_pos const remaining = target - r->decodedPos;
        size_t const result = LZ4F_read(r, r->skipBuf,
                (remaining < LZ4FILE_SKIP_BUFFER_SIZE) ? (size_t)remaining : LZ4FILE_SKIP_BUFFER_SIZE);
        if (LZ4F_isError(result)) return result;
        if (!result) return LZ4FILE_ERR(parameter_invalid);   /* beyond the end */
    }
    return LZ4F_OK_NoError;
}

unsigned long long LZ4F_tell(const LZ4_readFile_t* lz4fRead)
{
    return lz4fRead ? lz4fRead->decodedPos : 0;
}


/* ---   Writing   --- */

struct LZ4_writeFile_s {
    LZ4F_cctx* cctx;
    FILE* fp;
    unsigned char* dst;
    size_t dstCapacity;       /* LZ4F_compressBound() of a chunk */
    size_t chunkSize;         /* most input given to one LZ4F_compressUpdate() : a block */
    LZ4F_errorCode_t error;   /* of a failed LZ4F_write() */
    LZ4F_CustomMem cmem;
};

static void LZ4FILE_freeWriter(LZ4_writeFile_t* w)
{
    LZ4F_freeCompressionContext(w->cctx);
    LZ4FILE_release(w->dst, w->cmem);
    LZ4FILE_release(w, w->cmem);
}

LZ4F_errorCode_t LZ4F_writeOpen_advanced(LZ4_writeFile_t** lz4fWrite, FILE* fp, const LZ4F_preferences_t* prefsPtr,
                                         LZ4F_CustomMem customMem)
{
    LZ4_writeFile_t* w;
    size_t const blockSize = LZ4F_getBlockSize(prefsPtr ? prefsPtr->frameInfo.blockSizeID : LZ4F_default);
    LZ4F_errorCode_t result = LZ4FILE_ERR(allocation_failed);
    if (!lz4fWrite) return LZ4FILE_ERR(parameter_null);
    *lz4fWrite = NULL;
    if (!fp) return LZ4FILE_ERR(parameter_null);
    if (LZ4F_isError(blockSize)) return LZ4FILE_ERR(maxBlockSize_invalid);

    w = (LZ4_writeFile_t*)LZ4FILE_alloc(sizeof(*w), customMem);
    if (!w) return result;
    memset(w, 0, sizeof(*w));
    w->cmem = customMem;
    w->fp = fp;
    w->chunkSize = blockSize;
    w->dstCapacity = LZ4F_compressBound(blockSize, prefsPtr);
    w->dst = (unsigned char*)LZ4FILE_alloc(w->dstCapacity, customMem);
    if (w->dst) w->cctx = LZ4F_createCompressionContext_advanced(customMem, LZ4F_VERSION);
    if (w->cctx) {
        unsigned char header[LZ4F_HEADER_SIZE_MAX];
        result = LZ4F_compressBegin(w->cctx, header, sizeof(header), prefsPtr);
        if (!LZ4F_isError(result))
            result = (fwrite(header, 1, result, fp) == result) ? (size_t)LZ4F_OK_NoError : LZ4FILE_ERR(io_write);
    }
    if (LZ4F_isError(result)) {
        LZ4FILE_freeWriter(w);
        return result;
    }
    *lz4fWrite = w;
    return LZ4F_OK_NoError;
}

LZ4F_errorCode_t LZ4F_writeOpen(LZ4_writeFile_t** lz4fWrite, FILE* fp, const LZ4F_preferences_t* prefsPtr)
{
    return LZ4F_writeOpen_advanced(lz4fWrite, fp, prefsPtr, LZ4F_defaultCMem);
}

size_t LZ4F_write(LZ4_writeFile_t* lz4fWrite, const void* buf, size_t size)
{
    LZ4_writeFile_t* const w = lz4fWrite;
    size_t done = 0;
    if (!w || !buf) return LZ4FILE_ERR(parameter_null);

    while (done < size) {
        size_t const chunk = (size - done > w->chunkSize) ? w->chunkSize : size - done;
        size_t const cSize = LZ4F_compressUpdate(w->cctx, w->dst, w->dstCapacity, (const char*)buf + done, chunk, NULL);
        if (LZ4F_isError(cSize)) {
            w->error = cSize;
            return cSize;
        }
        if (cSize && (fwrite(w->dst, 1, cSize, w->fp) != cSize)) {
            w->error = LZ4FILE_ERR(io_write);
            return w->error;
        }
        done += chunk;
    }
    return size;
}

LZ4F_errorCode_t LZ4F_writeClose(LZ4_writeFile_t* lz4fWrite)
{
    LZ4_writeFile_t* const w = lz4fWrite;
    LZ4F_errorCode_t result;
    if (!w) return LZ4FILE_ERR(parameter_null);

    result = w->error;
    while (!LZ4F_isError(result)) {
        /* an invocation which fills dst may leave output for the next one */
        size_t const cSize = LZ4F_compressEnd(w->cctx, w->dst, w->dstCapacity, NULL);
        if (LZ4F_isError(cSize)) result = cSize;
        else if (fwrite(w->dst, 1, cSize, w->fp) != cSize) result = LZ4FILE_ERR(io_write);
        else if (cSize < w->dstCapacity) break;
    }
    LZ4FILE_freeWriter(w);
    return result;
}
