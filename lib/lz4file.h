/*
   LZ4 file library
   Header File
   Copyright (c) Yann Collet and LZ4 contributors. All rights reserved.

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
#ifndef LZ4FILE_H
#define LZ4FILE_H

#include <stdio.h>  /* FILE* */
#define LZ4F_STATIC_LINKING_ONLY   /* LZ4F_CustomMem, LZ4FLIB_STATIC_API */
#include "lz4frame.h"

#if defined (__cplusplus)
extern "C" {
#endif

typedef struct LZ4_readFile_s LZ4_readFile_t;
typedef struct LZ4_writeFile_s LZ4_writeFile_t;

/* All functions return 0 (LZ4F_OK_NoError) or a size on success, else an error code (LZ4F_isError()).
 * @fp must be opened in binary mode ; it is never closed here.
 * The open functions set the handle to NULL on failure ; the _advanced ones allocate everything with @customMem. */

LZ4F_NOALLOC_WARNING LZ4FLIB_STATIC_API LZ4F_errorCode_t LZ4F_readOpen(LZ4_readFile_t** lz4fRead, FILE* fp);
LZ4FLIB_STATIC_API LZ4F_errorCode_t LZ4F_readOpen_advanced(LZ4_readFile_t** lz4fRead, FILE* fp, LZ4F_CustomMem customMem);

/* @return : nb of decoded bytes written into buf, 0 at end of file, or an error code.
 * A file ending within a frame is an error (ERROR_io_read).
 * A decoding error is returned again by next invocations, until a backward LZ4F_seek(). */
LZ4FLIB_STATIC_API size_t LZ4F_read(LZ4_readFile_t* lz4fRead, void* buf, size_t size);

/* Moves the reading position within decoded data. @origin : SEEK_SET or SEEK_CUR (SEEK_END is not supported).
 * Forward : data is decoded and discarded ; beyond the end, it stops at the end and returns an error.
 * Backward : needs a seekable @fp ; decoding restarts from the closest position recorded before the target
 * while reading (frame starts, and block starts of frames with independent blocks). */
LZ4FLIB_STATIC_API LZ4F_errorCode_t LZ4F_seek(LZ4_readFile_t* lz4fRead, long long offset, int origin);

/* @return : reading position within decoded data */
LZ4FLIB_STATIC_API unsigned long long LZ4F_tell(const LZ4_readFile_t* lz4fRead);

LZ4FLIB_STATIC_API LZ4F_errorCode_t LZ4F_readClose(LZ4_readFile_t* lz4fRead);

/* writes the frame header */
LZ4F_NOALLOC_WARNING LZ4FLIB_STATIC_API LZ4F_errorCode_t LZ4F_writeOpen(LZ4_writeFile_t** lz4fWrite, FILE* fp, const LZ4F_preferences_t* prefsPtr);
LZ4FLIB_STATIC_API LZ4F_errorCode_t LZ4F_writeOpen_advanced(LZ4_writeFile_t** lz4fWrite, FILE* fp, const LZ4F_preferences_t* prefsPtr,
                                                            LZ4F_CustomMem customMem);

/* @return : size, or an error code */
LZ4FLIB_STATIC_API size_t LZ4F_write(LZ4_writeFile_t* lz4fWrite, const void* buf, size_t size);

/* Ends the frame and releases the handle, in all cases.
 * @return : 0, or an error code, also the one of a previous LZ4F_write() (the frame is then incomplete) */
LZ4FLIB_STATIC_API LZ4F_errorCode_t LZ4F_writeClose(LZ4_writeFile_t* lz4fWrite);

#if defined (__cplusplus)
}
#endif

#endif /* LZ4FILE_H */
