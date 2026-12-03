#include "nanolize.h"
#define LZ4F_STATIC_LINKING_ONLY
#define LZ4F_DISABLE_DEPRECATE_WARNINGS
#include "lz4frame.h"
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

typedef std::vector<unsigned char> Bytes;

static Bytes fromHex(const char* h) {
    Bytes v;
    size_t n = strlen(h);
    for (size_t i = 0; i + 1 < n; i += 2) {
        unsigned hi = (unsigned)(h[i] <= '9' ? h[i] - '0' : h[i] - 'a' + 10);
        unsigned lo = (unsigned)(h[i + 1] <= '9' ? h[i + 1] - '0' : h[i + 1] - 'a' + 10);
        v.push_back((unsigned char)(hi * 16 + lo));
    }
    return v;
}

static Bytes textData(size_t n) {
    Bytes v(n);
    const char* w = "the quick brown fox jumps over the lazy dog. ";
    size_t L = strlen(w);
    for (size_t i = 0; i < n; i++) v[i] = (unsigned char)w[(i * 7 + i / 13) % L];
    return v;
}

static Bytes noiseData(size_t n, unsigned seed) {
    Bytes v(n);
    unsigned s = seed;
    for (size_t i = 0; i < n; i++) { s = s * 1103515245u + 12345u; v[i] = (unsigned char)(s >> 16); }
    return v;
}

static Bytes frameOf(const Bytes& src, const LZ4F_preferences_t* prefs) {
    Bytes out(LZ4F_compressFrameBound(src.size(), prefs));
    size_t r = LZ4F_compressFrame(out.data(), out.size(), src.data(), src.size(), prefs);
    if (LZ4F_isError(r)) throw std::string("compressFrame failed");
    out.resize(r);
    return out;
}

/* Decodes src with input cut in pieces of inChunk bytes and output in pieces of outChunk bytes.
 * Returns the last value LZ4F_decompress gave: 0 at the end of a frame, an error code, or a hint. */
static size_t decodeWith(LZ4F_dctx* dctx, const Bytes& src, size_t inChunk, size_t outChunk,
                         Bytes& out, const Bytes* dict = nullptr) {
    Bytes buf(outChunk);
    size_t pos = 0;
    size_t ret = 1;
    for (int guard = 0; guard < 4000000; guard++) {
        size_t inSize = src.size() - pos < inChunk ? src.size() - pos : inChunk;
        size_t outSize = outChunk;
        const unsigned char* in = src.data() + pos;
        if (dict)
            ret = LZ4F_decompress_usingDict(dctx, buf.data(), &outSize, in, &inSize, dict->data(), dict->size(), nullptr);
        else
            ret = LZ4F_decompress(dctx, buf.data(), &outSize, in, &inSize, nullptr);
        if (LZ4F_isError(ret)) return ret;
        out.insert(out.end(), buf.begin(), buf.begin() + (std::ptrdiff_t)outSize);
        pos += inSize;
        if (ret == 0 && pos == src.size()) return 0;
        if (inSize == 0 && outSize == 0 && pos == src.size()) return ret;
    }
    throw std::string("decoder made no progress");
}

static size_t decodeFresh(const Bytes& src, size_t inChunk, size_t outChunk, Bytes& out, const Bytes* dict = nullptr) {
    LZ4F_dctx* dctx = nullptr;
    if (LZ4F_isError(LZ4F_createDecompressionContext(&dctx, LZ4F_VERSION))) throw std::string("no dctx");
    size_t ret = decodeWith(dctx, src, inChunk, outChunk, out, dict);
    LZ4F_freeDecompressionContext(dctx);
    return ret;
}

static std::string nameOf(size_t code) { return std::string(LZ4F_getErrorName(code)); }

static size_t codeOf(LZ4F_errorCodes c) { return (size_t)(-(std::ptrdiff_t)c); }

/* Feeds the whole input to a fresh decoder and gives back what it ended with. */
static size_t endOf(const Bytes& frame) {
    Bytes out;
    return decodeFresh(frame, frame.size(), 65536, out);
}

NANOLIZE_TEST(error_names_follow_the_list) {
    const char* names[24] = {
        "OK_NoError", "ERROR_GENERIC", "ERROR_maxBlockSize_invalid", "ERROR_blockMode_invalid",
        "ERROR_parameter_invalid", "ERROR_compressionLevel_invalid", "ERROR_headerVersion_wrong",
        "ERROR_blockChecksum_invalid", "ERROR_reservedFlag_set", "ERROR_allocation_failed",
        "ERROR_srcSize_tooLarge", "ERROR_dstCapacity_tooSmall", "ERROR_frameHeader_incomplete",
        "ERROR_frameType_unknown", "ERROR_frameSize_wrong", "ERROR_srcPtr_wrong",
        "ERROR_decompressionFailed", "ERROR_headerChecksum_invalid", "ERROR_contentChecksum_invalid",
        "ERROR_frameDecoding_alreadyStarted", "ERROR_compressionState_uninitialized",
        "ERROR_parameter_null", "ERROR_io_write", "ERROR_io_read"};
    NANOLIZE_CHECK((int)LZ4F_ERROR_maxCode == 24);
    for (int i = 1; i < 24; i++) {
        size_t code = codeOf((LZ4F_errorCodes)i);
        NANOLIZE_CHECK(LZ4F_isError(code) != 0);
        NANOLIZE_CHECK(nameOf(code) == names[i]);
        NANOLIZE_CHECK((int)LZ4F_getErrorCode(code) == i);
    }
    NANOLIZE_CHECK((int)LZ4F_ERROR_frameType_unknown == 13);
    NANOLIZE_CHECK((int)LZ4F_ERROR_dstCapacity_tooSmall == 11);
    NANOLIZE_CHECK((int)LZ4F_ERROR_dstMaxSize_tooSmall == 11);
}

NANOLIZE_TEST(values_that_are_no_error) {
    NANOLIZE_CHECK(LZ4F_isError(0) == 0);
    NANOLIZE_CHECK(LZ4F_isError(12345) == 0);
    NANOLIZE_CHECK(LZ4F_isError(codeOf(LZ4F_ERROR_maxCode)) == 0);
    NANOLIZE_CHECK(nameOf(0) == "Unspecified error code");
    NANOLIZE_CHECK(nameOf(12345) == "Unspecified error code");
    NANOLIZE_CHECK(nameOf(codeOf(LZ4F_ERROR_maxCode)) == "Unspecified error code");
    NANOLIZE_CHECK(LZ4F_getErrorCode(0) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_getErrorCode(12345) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_getErrorCode(codeOf(LZ4F_ERROR_maxCode)) == LZ4F_OK_NoError);
}

NANOLIZE_TEST(decoder_rejects_bad_headers) {
    const Bytes good = fromHex("04224d186040820500008068656c6c6f00000000");
    NANOLIZE_CHECK(endOf(good) == 0);
    Bytes f = good;
    f[0] = 0x05;                       /* unknown magic number */
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_frameType_unknown");
    f = good; f[4] = 0xA0;             /* version 10 */
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_headerVersion_wrong");
    f = good; f[4] = 0x20;             /* version 00 */
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_headerVersion_wrong");
    f = good; f[4] = 0x62;             /* reserved bit of the flag byte */
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_reservedFlag_set");
    f = good; f[5] = 0xC0;             /* reserved high bit of the block descriptor */
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_reservedFlag_set");
    f = good; f[5] = 0x41;             /* reserved low bits of the block descriptor */
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_reservedFlag_set");
    f = good; f[5] = 0x30;             /* block size id 3 */
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_maxBlockSize_invalid");
    f = good; f[6] = 0x83;             /* header checksum */
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_headerChecksum_invalid");
}

NANOLIZE_TEST(header_checksum_accepts_one_value_only) {
    const Bytes good = fromHex("04224d186040820500008068656c6c6f00000000");
    int accepted = 0;
    for (int hc = 0; hc < 256; hc++) {
        Bytes f = good;
        f[6] = (unsigned char)hc;
        size_t r = endOf(f);
        if (hc == 0x82) {
            NANOLIZE_CHECK(r == 0);
            accepted++;
        } else {
            NANOLIZE_CHECK(nameOf(r) == "ERROR_headerChecksum_invalid");
        }
    }
    NANOLIZE_CHECK(accepted == 1);
}

NANOLIZE_TEST(decoder_rejects_bad_checksums) {
    const Bytes good = fromHex("04224d187d40050000000000000044332211f1"
                               "0500008068656c6c6ff97700fb" "00000000f97700fb");
    NANOLIZE_CHECK(endOf(good) == 0);
    Bytes f = good;
    f[28] ^= 0x01;                     /* block checksum */
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_blockChecksum_invalid");
    f = good; f[25] ^= 0x01;           /* stored block byte: block checksum no longer matches */
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_blockChecksum_invalid");
    f = good; f[f.size() - 1] ^= 0x80; /* content checksum */
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_contentChecksum_invalid");

    /* content checksum alone: a changed content byte is found at the end of the frame */
    const Bytes cc = fromHex("04224d186440a70500008068656c6c6f00000000f97700fb");
    NANOLIZE_CHECK(endOf(cc) == 0);
    f = cc; f[11] = 'H';
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_contentChecksum_invalid");
}

NANOLIZE_TEST(decoder_rejects_oversized_and_malformed_blocks) {
    /* a 64 KB frame announcing a block of 65537 bytes */
    Bytes f = fromHex("04224d1860408201000100");
    f.resize(f.size() + 64, 0);
    NANOLIZE_CHECK(nameOf(endOf(f)) == "ERROR_maxBlockSize_invalid");
    /* the largest block that is allowed is not refused for its size: the decoder waits for its data */
    Bytes g = fromHex("04224d1860408200000100");
    size_t r = endOf(g);
    NANOLIZE_CHECK(!LZ4F_isError(r));
    NANOLIZE_CHECK(r > 0);

    /* a compressed block whose match refers to data before the start of the content */
    const Bytes good = fromHex("04224d186040820b0000001f6101002750616161616100000000");
    NANOLIZE_CHECK(endOf(good) == 0);
    Bytes bad = good;
    bad[13] = 0xff; bad[14] = 0xff;
    NANOLIZE_CHECK(nameOf(endOf(bad)) == "ERROR_decompressionFailed");
}

NANOLIZE_TEST(decoder_rejects_content_size_mismatch) {
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    p.frameInfo.contentSize = 5;
    Bytes src = {'h', 'e', 'l', 'l', 'o'};
    Bytes good = frameOf(src, &p);
    NANOLIZE_CHECK(good.size() == 28);
    NANOLIZE_CHECK(good[6] == 5);
    NANOLIZE_CHECK(endOf(good) == 0);
    /* announce 4 or 6 bytes instead of 5, with the header checksum that the decoder accepts */
    const unsigned char wrong[2] = {4, 6};
    for (int w = 0; w < 2; w++) {
        int accepted = 0;
        for (int hc = 0; hc < 256; hc++) {
            Bytes f = good;
            f[6] = wrong[w];
            f[14] = (unsigned char)hc;
            size_t r = endOf(f);
            NANOLIZE_CHECK(LZ4F_isError(r) != 0);
            if (nameOf(r) != "ERROR_headerChecksum_invalid") {
                accepted++;
                NANOLIZE_CHECK(nameOf(r) == "ERROR_frameSize_wrong");
            }
        }
        NANOLIZE_CHECK(accepted == 1);
    }
}

NANOLIZE_TEST(context_is_reusable_after_error_and_reset) {
    const Bytes good = fromHex("04224d186040820500008068656c6c6f00000000");
    Bytes bad = good;
    bad[6] = 0x00;
    LZ4F_dctx* dctx = nullptr;
    NANOLIZE_CHECK(LZ4F_createDecompressionContext(&dctx, LZ4F_VERSION) == 0);
    NANOLIZE_CHECK(dctx != nullptr);
    for (int round = 0; round < 3; round++) {
        Bytes out;
        size_t r = decodeWith(dctx, bad, bad.size(), 64, out);
        NANOLIZE_CHECK(nameOf(r) == "ERROR_headerChecksum_invalid");
        LZ4F_resetDecompressionContext(dctx);
        out.clear();
        NANOLIZE_CHECK(decodeWith(dctx, good, 1, 1, out) == 0);
        NANOLIZE_CHECK(out == Bytes({'h', 'e', 'l', 'l', 'o'}));
    }
    /* a reset in the middle of a frame drops it: the next frame decodes from its start */
    {   Bytes out(16);
        size_t outSize = out.size();
        size_t inSize = 9;
        size_t r = LZ4F_decompress(dctx, out.data(), &outSize, good.data(), &inSize, nullptr);
        NANOLIZE_CHECK(!LZ4F_isError(r));
        NANOLIZE_CHECK(r > 0);
        NANOLIZE_CHECK(inSize == 9);
        LZ4F_resetDecompressionContext(dctx);
        Bytes again;
        NANOLIZE_CHECK(decodeWith(dctx, good, 4, 4, again) == 0);
        NANOLIZE_CHECK(again == Bytes({'h', 'e', 'l', 'l', 'o'}));
    }
    NANOLIZE_CHECK(LZ4F_freeDecompressionContext(dctx) == 0);
}

NANOLIZE_TEST(header_size_and_frame_info_errors) {
    const Bytes good = fromHex("04224d186040820500008068656c6c6f00000000");
    NANOLIZE_CHECK(LZ4F_headerSize(good.data(), 5) == 7);
    NANOLIZE_CHECK(nameOf(LZ4F_headerSize(good.data(), 4)) == "ERROR_frameHeader_incomplete");
    NANOLIZE_CHECK(nameOf(LZ4F_headerSize(nullptr, 0)) == "ERROR_srcPtr_wrong");
    Bytes f = good;
    f[0] = 0x05;
    NANOLIZE_CHECK(nameOf(LZ4F_headerSize(f.data(), f.size())) == "ERROR_frameType_unknown");
    const Bytes skip = fromHex("502a4d1803000000aabbcc");
    NANOLIZE_CHECK(LZ4F_headerSize(skip.data(), skip.size()) == 8);

    LZ4F_dctx* dctx = nullptr;
    NANOLIZE_CHECK(LZ4F_createDecompressionContext(&dctx, LZ4F_VERSION) == 0);
    LZ4F_frameInfo_t info;
    memset(&info, 0, sizeof(info));
    size_t n = 6;                      /* one byte short of the header */
    size_t r = LZ4F_getFrameInfo(dctx, &info, good.data(), &n);
    NANOLIZE_CHECK(nameOf(r) == "ERROR_frameHeader_incomplete");
    NANOLIZE_CHECK(n == 0);
    n = good.size();
    NANOLIZE_CHECK(nameOf(LZ4F_getFrameInfo(dctx, nullptr, good.data(), &n)) == "ERROR_parameter_null");
    NANOLIZE_CHECK(nameOf(LZ4F_getFrameInfo(dctx, &info, good.data(), nullptr)) == "ERROR_parameter_null");
    /* the context was not changed by the failures: the header is read now */
    n = good.size();
    r = LZ4F_getFrameInfo(dctx, &info, good.data(), &n);
    NANOLIZE_CHECK(!LZ4F_isError(r));
    NANOLIZE_CHECK(n == 7);
    NANOLIZE_CHECK(info.blockSizeID == LZ4F_max64KB);
    NANOLIZE_CHECK(info.blockMode == LZ4F_blockIndependent);
    LZ4F_freeDecompressionContext(dctx);
}

NANOLIZE_TEST(compressor_errors) {
    Bytes src = textData(500);
    unsigned char dst[1024];
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    p.frameInfo.blockSizeID = (LZ4F_blockSizeID_t)3;
    NANOLIZE_CHECK(nameOf(LZ4F_compressFrame(dst, sizeof(dst), src.data(), src.size(), &p)) == "ERROR_maxBlockSize_invalid");
    NANOLIZE_CHECK(nameOf(LZ4F_getBlockSize((LZ4F_blockSizeID_t)3)) == "ERROR_maxBlockSize_invalid");
    NANOLIZE_CHECK(nameOf(LZ4F_getBlockSize((LZ4F_blockSizeID_t)8)) == "ERROR_maxBlockSize_invalid");
    NANOLIZE_CHECK(LZ4F_getBlockSize(LZ4F_default) == 65536);
    NANOLIZE_CHECK(LZ4F_getBlockSize(LZ4F_max64KB) == 65536);
    NANOLIZE_CHECK(LZ4F_getBlockSize(LZ4F_max256KB) == 262144);
    NANOLIZE_CHECK(LZ4F_getBlockSize(LZ4F_max1MB) == 1048576);
    NANOLIZE_CHECK(LZ4F_getBlockSize(LZ4F_max4MB) == 4194304);
    NANOLIZE_CHECK(nameOf(LZ4F_compressFrame(dst, 6, src.data(), src.size(), nullptr)) == "ERROR_dstCapacity_tooSmall");
    NANOLIZE_CHECK(nameOf(LZ4F_compressFrame(dst, 0, src.data(), src.size(), nullptr)) == "ERROR_dstCapacity_tooSmall");

    LZ4F_cctx* cctx = nullptr;
    NANOLIZE_CHECK(LZ4F_createCompressionContext(&cctx, LZ4F_VERSION) == 0);
    NANOLIZE_CHECK(nameOf(LZ4F_createCompressionContext(nullptr, LZ4F_VERSION)) == "ERROR_parameter_null");
    /* no frame begun yet */
    NANOLIZE_CHECK(nameOf(LZ4F_compressUpdate(cctx, dst, sizeof(dst), src.data(), src.size(), nullptr)) == "ERROR_compressionState_uninitialized");
    NANOLIZE_CHECK(nameOf(LZ4F_flush(cctx, dst, sizeof(dst), nullptr)) == "ERROR_compressionState_uninitialized");
    NANOLIZE_CHECK(nameOf(LZ4F_compressEnd(cctx, dst, sizeof(dst), nullptr)) == "ERROR_compressionState_uninitialized");
    NANOLIZE_CHECK(nameOf(LZ4F_compressBegin(cctx, dst, 3, nullptr)) == "ERROR_dstCapacity_tooSmall");
    /* after the errors a new LZ4F_compressBegin makes the context usable */
    size_t pos = LZ4F_compressBegin(cctx, dst, sizeof(dst), nullptr);
    NANOLIZE_CHECK(pos == 7);
    size_t n = LZ4F_compressUpdate(cctx, dst + pos, sizeof(dst) - pos, src.data(), src.size(), nullptr);
    NANOLIZE_CHECK(!LZ4F_isError(n));
    pos += n;
    n = LZ4F_compressEnd(cctx, dst + pos, sizeof(dst) - pos, nullptr);
    NANOLIZE_CHECK(!LZ4F_isError(n));
    pos += n;
    Bytes out;
    NANOLIZE_CHECK(decodeFresh(Bytes(dst, dst + pos), 100, 100, out) == 0);
    NANOLIZE_CHECK(out == src);
    /* the frame has ended: an update without a new begin is refused again */
    NANOLIZE_CHECK(nameOf(LZ4F_compressUpdate(cctx, dst, sizeof(dst), src.data(), src.size(), nullptr)) == "ERROR_compressionState_uninitialized");
    NANOLIZE_CHECK(LZ4F_freeCompressionContext(cctx) == 0);
}

NANOLIZE_TEST(compress_end_reports_content_size_mismatch) {
    LZ4F_cctx* cctx = nullptr;
    NANOLIZE_CHECK(LZ4F_createCompressionContext(&cctx, LZ4F_VERSION) == 0);
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    p.frameInfo.contentSize = 10;
    Bytes dst(LZ4F_compressBound(5, &p) + LZ4F_HEADER_SIZE_MAX);
    size_t pos = LZ4F_compressBegin(cctx, dst.data(), dst.size(), &p);
    NANOLIZE_CHECK(pos == 15);
    size_t n = LZ4F_compressUpdate(cctx, dst.data() + pos, dst.size() - pos, "hello", 5, nullptr);
    NANOLIZE_CHECK(!LZ4F_isError(n));
    pos += n;
    n = LZ4F_compressEnd(cctx, dst.data() + pos, dst.size() - pos, nullptr);
    NANOLIZE_CHECK(nameOf(n) == "ERROR_frameSize_wrong");
    LZ4F_freeCompressionContext(cctx);
}
