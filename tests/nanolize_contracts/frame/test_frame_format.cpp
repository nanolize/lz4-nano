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

NANOLIZE_TEST(header_macros_and_version) {
    NANOLIZE_CHECK(LZ4F_VERSION == 100);
    NANOLIZE_CHECK(LZ4F_getVersion() == 100u);
    NANOLIZE_CHECK(LZ4F_compressionLevel_max() == 12);
    NANOLIZE_CHECK(LZ4F_HEADER_SIZE_MIN == 7);
    NANOLIZE_CHECK(LZ4F_HEADER_SIZE_MAX == 19);
    NANOLIZE_CHECK(LZ4F_BLOCK_HEADER_SIZE == 4);
    NANOLIZE_CHECK(LZ4F_MAGICNUMBER == 0x184D2204U);
    NANOLIZE_CHECK(LZ4F_MAGIC_SKIPPABLE_START == 0x184D2A50U);
    NANOLIZE_CHECK(LZ4F_MIN_SIZE_TO_KNOW_HEADER_LENGTH == 5);
    NANOLIZE_CHECK(LZ4F_max64KB == 4 && LZ4F_max256KB == 5 && LZ4F_max1MB == 6 && LZ4F_max4MB == 7);
}

NANOLIZE_TEST(empty_input_frame_bytes) {
    Bytes f = frameOf(Bytes(), nullptr);
    /* magic, FLG 0x60 (version 01, independent), BD 0x40 (64 KB), header checksum, end mark */
    NANOLIZE_CHECK(f == fromHex("04224d1860408200000000"));
    Bytes out;
    NANOLIZE_CHECK(decodeFresh(f, 64, 64, out) == 0);
    NANOLIZE_CHECK(out.empty());
}

NANOLIZE_TEST(short_input_is_stored_block) {
    Bytes src = {'h', 'e', 'l', 'l', 'o'};
    Bytes f = frameOf(src, nullptr);
    /* block size 5 with the highest bit set (stored), the 5 bytes, end mark */
    NANOLIZE_CHECK(f == fromHex("04224d186040820500008068656c6c6f00000000"));
    Bytes out;
    NANOLIZE_CHECK(decodeFresh(f, 64, 64, out) == 0);
    NANOLIZE_CHECK(out == src);
}

NANOLIZE_TEST(compressible_input_block_bytes) {
    Bytes src(64, (unsigned char)'a');
    Bytes f = frameOf(src, nullptr);
    NANOLIZE_CHECK(f == fromHex("04224d186040820b0000001f6101002750616161616100000000"));
    Bytes out;
    NANOLIZE_CHECK(decodeFresh(f, 64, 64, out) == 0);
    NANOLIZE_CHECK(out == src);
}

NANOLIZE_TEST(null_zeroed_and_init_preferences_agree) {
    Bytes src = textData(3000);
    LZ4F_preferences_t zeroed;
    memset(&zeroed, 0, sizeof(zeroed));
    LZ4F_preferences_t init = LZ4F_INIT_PREFERENCES;
    Bytes a = frameOf(src, nullptr);
    Bytes b = frameOf(src, &zeroed);
    Bytes c = frameOf(src, &init);
    NANOLIZE_CHECK(a == b);
    NANOLIZE_CHECK(a == c);
    NANOLIZE_CHECK(a.size() < src.size());
    /* no content size, no dictionary id, no checksums: 7-byte header, 64 KB blocks */
    NANOLIZE_CHECK(a[4] == 0x60 && a[5] == 0x40 && a[6] == 0x82);
    NANOLIZE_CHECK(LZ4F_headerSize(a.data(), a.size()) == 7);
}

NANOLIZE_TEST(all_descriptor_fields_frame_bytes) {
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    p.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
    p.frameInfo.blockChecksumFlag = LZ4F_blockChecksumEnabled;
    p.frameInfo.contentSize = 1;   /* corrected to the real size by LZ4F_compressFrame */
    p.frameInfo.dictID = 0x11223344;
    p.frameInfo.blockMode = LZ4F_blockIndependent;
    Bytes src = {'h', 'e', 'l', 'l', 'o'};
    Bytes f = frameOf(src, &p);
    /* FLG 0x7d: version, independent, block checksum, content size, content checksum, dict id */
    NANOLIZE_CHECK(f == fromHex("04224d187d40050000000000000044332211f1"
                                "0500008068656c6c6ff97700fb" "00000000f97700fb"));
    NANOLIZE_CHECK(LZ4F_headerSize(f.data(), f.size()) == 19);
    Bytes out;
    NANOLIZE_CHECK(decodeFresh(f, 3, 2, out) == 0);
    NANOLIZE_CHECK(out == src);

    Bytes rep(64, (unsigned char)'a');
    Bytes g = frameOf(rep, &p);
    NANOLIZE_CHECK(g == fromHex("04224d187d40400000000000000044332211820b0000001f61010027506161616161"
                                "42dc5b24" "000000000703d3fd"));
}

NANOLIZE_TEST(content_checksum_only_frame_bytes) {
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    p.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
    Bytes src = {'h', 'e', 'l', 'l', 'o'};
    NANOLIZE_CHECK(frameOf(src, &p) == fromHex("04224d186440a70500008068656c6c6f00000000f97700fb"));
    /* XXH32 of empty content is 0x02CC5D05 */
    NANOLIZE_CHECK(frameOf(Bytes(), &p) == fromHex("04224d186440a700000000055dcc02"));
}

NANOLIZE_TEST(block_size_id_in_descriptor) {
    LZ4F_cctx* cctx = nullptr;
    NANOLIZE_CHECK(!LZ4F_isError(LZ4F_createCompressionContext(&cctx, LZ4F_VERSION)));
    NANOLIZE_CHECK(cctx != nullptr);
    const int ids[5] = {0, 4, 5, 6, 7};
    const unsigned char bd[5] = {0x40, 0x40, 0x50, 0x60, 0x70};
    for (int i = 0; i < 5; i++) {
        LZ4F_preferences_t p;
        memset(&p, 0, sizeof(p));
        p.frameInfo.blockSizeID = (LZ4F_blockSizeID_t)ids[i];
        unsigned char hdr[LZ4F_HEADER_SIZE_MAX];
        size_t n = LZ4F_compressBegin(cctx, hdr, sizeof(hdr), &p);
        NANOLIZE_CHECK(n == 7);
        NANOLIZE_CHECK(hdr[0] == 0x04 && hdr[1] == 0x22 && hdr[2] == 0x4d && hdr[3] == 0x18);
        NANOLIZE_CHECK(hdr[4] == 0x40);   /* linked blocks: independence bit clear */
        NANOLIZE_CHECK(hdr[5] == bd[i]);
    }
    {   LZ4F_preferences_t p;
        memset(&p, 0, sizeof(p));
        p.frameInfo.blockMode = LZ4F_blockIndependent;
        p.frameInfo.contentSize = 0x0102030405ULL;
        unsigned char hdr[LZ4F_HEADER_SIZE_MAX];
        size_t n = LZ4F_compressBegin(cctx, hdr, sizeof(hdr), &p);
        NANOLIZE_CHECK(n == 15);
        NANOLIZE_CHECK(hdr[4] == 0x68);
        NANOLIZE_CHECK(Bytes(hdr + 6, hdr + 14) == fromHex("0504030201000000"));
        NANOLIZE_CHECK(LZ4F_headerSize(hdr, n) == 15);
    }
    {   LZ4F_preferences_t p;
        memset(&p, 0, sizeof(p));
        p.frameInfo.dictID = 0xA1B2C3D4u;
        unsigned char hdr[LZ4F_HEADER_SIZE_MAX];
        size_t n = LZ4F_compressBegin(cctx, hdr, sizeof(hdr), &p);
        NANOLIZE_CHECK(n == 11);
        NANOLIZE_CHECK(hdr[4] == 0x41);
        NANOLIZE_CHECK(Bytes(hdr + 6, hdr + 10) == fromHex("d4c3b2a1"));
        NANOLIZE_CHECK(LZ4F_headerSize(hdr, n) == 11);
    }
    NANOLIZE_CHECK(LZ4F_freeCompressionContext(cctx) == 0);
}

NANOLIZE_TEST(incompressible_block_is_stored) {
    Bytes src = noiseData(100, 1);
    Bytes f = frameOf(src, nullptr);
    NANOLIZE_CHECK(f.size() == 7 + 4 + 100 + 4);
    NANOLIZE_CHECK(Bytes(f.begin() + 7, f.begin() + 11) == fromHex("64000080"));
    NANOLIZE_CHECK(Bytes(f.begin() + 11, f.begin() + 111) == src);
    NANOLIZE_CHECK(Bytes(f.end() - 4, f.end()) == fromHex("00000000"));
}

NANOLIZE_TEST(levels_fast_hc_and_clamped) {
    Bytes src = textData(1000);
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    Bytes l0 = frameOf(src, &p);
    p.compressionLevel = -5;
    Bytes fast = frameOf(src, &p);
    p.compressionLevel = 12;
    Bytes l12 = frameOf(src, &p);
    p.compressionLevel = 100;
    Bytes l100 = frameOf(src, &p);
    p.compressionLevel = 9;
    Bytes l9 = frameOf(src, &p);
    NANOLIZE_CHECK(l0.size() == 334);
    NANOLIZE_CHECK(fast.size() == 403);
    NANOLIZE_CHECK(l9.size() == 259);
    NANOLIZE_CHECK(l12.size() == 259);
    NANOLIZE_CHECK(l100 == l12);   /* above the maximum counts as the maximum */
    const Bytes* all[5] = {&l0, &fast, &l9, &l12, &l100};
    for (int i = 0; i < 5; i++) {
        Bytes out;
        NANOLIZE_CHECK(decodeFresh(*all[i], 4096, 4096, out) == 0);
        NANOLIZE_CHECK(out == src);
    }
}

NANOLIZE_TEST(frame_bound_values_and_guarantee) {
    NANOLIZE_CHECK(LZ4F_compressFrameBound(0, nullptr) == 23);
    NANOLIZE_CHECK(LZ4F_compressFrameBound(1, nullptr) == 28);
    NANOLIZE_CHECK(LZ4F_compressFrameBound(65536, nullptr) == 65563);
    NANOLIZE_CHECK(LZ4F_compressFrameBound(65537, nullptr) == 65568);
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    p.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
    p.frameInfo.blockChecksumFlag = LZ4F_blockChecksumEnabled;
    NANOLIZE_CHECK(LZ4F_compressFrameBound(0, &p) == 27);
    NANOLIZE_CHECK(LZ4F_compressFrameBound(1, &p) == 36);
    /* a destination of exactly the bound always holds the frame, also for incompressible input */
    Bytes src = noiseData(70000, 7);
    size_t bound = LZ4F_compressFrameBound(src.size(), &p);
    Bytes dst(bound);
    size_t n = LZ4F_compressFrame(dst.data(), dst.size(), src.data(), src.size(), &p);
    NANOLIZE_CHECK(!LZ4F_isError(n));
    NANOLIZE_CHECK(n <= bound);
    NANOLIZE_CHECK(n > src.size());
    dst.resize(n);
    Bytes out;
    NANOLIZE_CHECK(decodeFresh(dst, 1000, 1000, out) == 0);
    NANOLIZE_CHECK(out == src);
    /* one byte less than the content cannot hold it */
    Bytes small(src.size() - 1);
    size_t e = LZ4F_compressFrame(small.data(), small.size(), src.data(), src.size(), &p);
    NANOLIZE_CHECK(LZ4F_isError(e));
    NANOLIZE_CHECK(nameOf(e) == "ERROR_dstCapacity_tooSmall");
}
