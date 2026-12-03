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

struct Stream {
    LZ4F_cctx* cctx;
    Bytes out;
    Stream() : cctx(nullptr) {
        if (LZ4F_isError(LZ4F_createCompressionContext(&cctx, LZ4F_VERSION))) throw std::string("no cctx");
    }
    ~Stream() { LZ4F_freeCompressionContext(cctx); }
    void take(size_t n, const Bytes& buf, size_t bound) {
        if (LZ4F_isError(n)) throw std::string(LZ4F_getErrorName(n));
        if (n > bound) throw std::string("more than the bound");
        out.insert(out.end(), buf.begin(), buf.begin() + (std::ptrdiff_t)n);
    }
    void begin(const LZ4F_preferences_t* p) {
        Bytes buf(LZ4F_HEADER_SIZE_MAX);
        take(LZ4F_compressBegin(cctx, buf.data(), buf.size(), p), buf, LZ4F_HEADER_SIZE_MAX);
    }
    size_t update(const unsigned char* src, size_t n, const LZ4F_preferences_t* p, const LZ4F_compressOptions_t* o = nullptr) {
        size_t bound = LZ4F_compressBound(n, p);
        Bytes buf(bound);
        size_t r = LZ4F_compressUpdate(cctx, buf.data(), buf.size(), src, n, o);
        take(r, buf, bound);
        return r;
    }
    size_t flush(const LZ4F_preferences_t* p) {
        size_t bound = LZ4F_compressBound(0, p);
        Bytes buf(bound);
        size_t r = LZ4F_flush(cctx, buf.data(), buf.size(), nullptr);
        take(r, buf, bound);
        return r;
    }
    size_t end(const LZ4F_preferences_t* p) {
        size_t bound = LZ4F_compressBound(0, p);
        Bytes buf(bound);
        size_t r = LZ4F_compressEnd(cctx, buf.data(), buf.size(), nullptr);
        take(r, buf, bound);
        return r;
    }
};

NANOLIZE_TEST(streaming_compression_buffers_until_flush) {
    Stream s;
    s.begin(nullptr);
    NANOLIZE_CHECK(s.out == fromHex("04224d184040c0"));     /* linked blocks, 64 KB */
    Bytes src = {'h', 'e', 'l', 'l', 'o'};
    NANOLIZE_CHECK(s.update(src.data(), src.size(), nullptr) == 0);   /* autoFlush off: kept in the context */
    NANOLIZE_CHECK(s.flush(nullptr) == 9);
    NANOLIZE_CHECK(s.flush(nullptr) == 0);                  /* nothing left to flush */
    NANOLIZE_CHECK(s.end(nullptr) == 4);
    NANOLIZE_CHECK(s.out == fromHex("04224d184040c00500008068656c6c6f00000000"));
    /* the context is reusable for a second frame, which comes out the same */
    Bytes first = s.out;
    s.out.clear();
    s.begin(nullptr);
    NANOLIZE_CHECK(s.update(src.data(), src.size(), nullptr) == 0);
    NANOLIZE_CHECK(s.end(nullptr) == 13);
    NANOLIZE_CHECK(s.out == first);
}

NANOLIZE_TEST(auto_flush_emits_each_update) {
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    p.autoFlush = 1;
    NANOLIZE_CHECK(LZ4F_compressBound(0, &p) == 5);
    NANOLIZE_CHECK(LZ4F_compressBound(1, &p) == 9);
    NANOLIZE_CHECK(LZ4F_compressBound(65536, &p) == 65544);
    Stream s;
    s.begin(&p);
    Bytes src = {'h', 'e', 'l', 'l', 'o'};
    NANOLIZE_CHECK(s.update(src.data(), src.size(), &p) == 9);
    NANOLIZE_CHECK(s.update(src.data(), 0, &p) == 0);
    NANOLIZE_CHECK(s.update(src.data(), 1, &p) == 5);
    NANOLIZE_CHECK(s.end(&p) == 4);
    Bytes out;
    NANOLIZE_CHECK(decodeFresh(s.out, 1, 1, out) == 0);
    NANOLIZE_CHECK(out == Bytes({'h', 'e', 'l', 'l', 'o', 'h'}));
}

NANOLIZE_TEST(linked_blocks_refer_to_previous_block) {
    const Bytes chunk = noiseData(1000, 3);
    size_t sizes[2] = {0, 0};
    for (int mode = 0; mode < 2; mode++) {
        LZ4F_preferences_t p;
        memset(&p, 0, sizeof(p));
        p.autoFlush = 1;
        p.frameInfo.blockMode = mode ? LZ4F_blockIndependent : LZ4F_blockLinked;
        Stream s;
        s.begin(&p);
        NANOLIZE_CHECK(s.out[4] == (mode ? 0x60 : 0x40));
        Bytes a = chunk;
        NANOLIZE_CHECK(s.update(a.data(), a.size(), &p) == 1004);   /* noise: stored block */
        memset(a.data(), 0, a.size());   /* the caller's buffer is not stable: the context kept its own copy */
        Bytes b = chunk;
        sizes[mode] = s.update(b.data(), b.size(), &p);
        s.end(&p);
        Bytes out;
        NANOLIZE_CHECK(decodeFresh(s.out, 300, 300, out) == 0);
        Bytes twice = chunk;
        twice.insert(twice.end(), chunk.begin(), chunk.end());
        NANOLIZE_CHECK(out == twice);
    }
    NANOLIZE_CHECK(sizes[0] < 40);       /* linked: one match into the block before */
    NANOLIZE_CHECK(sizes[1] == 1004);    /* independent: the block before is out of reach */
}

NANOLIZE_TEST(stable_src_option_gives_a_decodable_frame) {
    const Bytes chunk = noiseData(1000, 5);
    Bytes twice = chunk;
    twice.insert(twice.end(), chunk.begin(), chunk.end());
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    p.autoFlush = 1;
    LZ4F_compressOptions_t o;
    memset(&o, 0, sizeof(o));
    o.stableSrc = 1;
    Stream s;
    s.begin(&p);
    NANOLIZE_CHECK(s.update(twice.data(), 1000, &p, &o) == 1004);
    NANOLIZE_CHECK(s.update(twice.data() + 1000, 1000, &p, &o) < 40);
    s.end(&p);
    Bytes out;
    NANOLIZE_CHECK(decodeFresh(s.out, 7, 5, out) == 0);
    NANOLIZE_CHECK(out == twice);
}

NANOLIZE_TEST(decoding_cut_at_any_byte) {
    Bytes src = textData(200000);
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    p.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
    p.frameInfo.blockChecksumFlag = LZ4F_blockChecksumEnabled;
    p.frameInfo.contentSize = 1;
    Bytes f = frameOf(src, &p);
    NANOLIZE_CHECK(f.size() < 4000);
    const size_t ins[4] = {1, 3, 1000, 1 << 20};
    const size_t outs[4] = {1 << 20, 7, 1, 65536};
    for (int i = 0; i < 4; i++) {
        Bytes out;
        NANOLIZE_CHECK(decodeFresh(f, ins[i], outs[i], out) == 0);
        NANOLIZE_CHECK(out == src);
    }
    /* a frame cut one byte short never reports its end */
    Bytes cut(f.begin(), f.end() - 1);
    Bytes out;
    size_t r = decodeFresh(cut, 1000, 65536, out);
    NANOLIZE_CHECK(!LZ4F_isError(r));
    NANOLIZE_CHECK(r > 0);
    NANOLIZE_CHECK(out == src);
}

NANOLIZE_TEST(decompress_reports_consumed_and_produced) {
    const Bytes f = fromHex("04224d186040820500008068656c6c6f00000000");
    LZ4F_dctx* dctx = nullptr;
    NANOLIZE_CHECK(LZ4F_createDecompressionContext(&dctx, LZ4F_VERSION) == 0);
    unsigned char out[16];
    size_t outSize = sizeof(out);
    size_t inSize = 7;                       /* the header alone */
    size_t r = LZ4F_decompress(dctx, out, &outSize, f.data(), &inSize, nullptr);
    NANOLIZE_CHECK(!LZ4F_isError(r) && r > 0);
    NANOLIZE_CHECK(inSize == 7 && outSize == 0);
    /* once decoding has begun the frame's parameters can be asked for, and no input is consumed */
    LZ4F_frameInfo_t info;
    memset(&info, 0xff, sizeof(info));
    size_t none = 0;
    NANOLIZE_CHECK(!LZ4F_isError(LZ4F_getFrameInfo(dctx, &info, f.data() + 7, &none)));
    NANOLIZE_CHECK(none == 0);
    NANOLIZE_CHECK(info.blockSizeID == LZ4F_max64KB && info.blockMode == LZ4F_blockIndependent);
    NANOLIZE_CHECK(info.contentChecksumFlag == LZ4F_noContentChecksum && info.blockChecksumFlag == LZ4F_noBlockChecksum);
    NANOLIZE_CHECK(info.frameType == LZ4F_frame && info.contentSize == 0 && info.dictID == 0);
    /* the rest, with room for 2 bytes only */
    outSize = 2;
    inSize = f.size() - 7;
    r = LZ4F_decompress(dctx, out, &outSize, f.data() + 7, &inSize, nullptr);
    NANOLIZE_CHECK(!LZ4F_isError(r) && r > 0);
    NANOLIZE_CHECK(outSize == 2 && out[0] == 'h' && out[1] == 'e');
    NANOLIZE_CHECK(inSize <= f.size() - 7);
    size_t pos = 7 + inSize;
    Bytes rest;
    Bytes tail(f.begin() + (std::ptrdiff_t)pos, f.end());
    NANOLIZE_CHECK(decodeWith(dctx, tail, 64, 64, rest) == 0);
    NANOLIZE_CHECK(rest == Bytes({'l', 'l', 'o'}));
    NANOLIZE_CHECK(LZ4F_freeDecompressionContext(dctx) == 0);
}

NANOLIZE_TEST(frame_info_reads_and_consumes_the_header) {
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    p.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
    p.frameInfo.blockChecksumFlag = LZ4F_blockChecksumEnabled;
    p.frameInfo.contentSize = 1;
    p.frameInfo.dictID = 0x11223344;
    p.frameInfo.blockSizeID = LZ4F_max256KB;
    Bytes src = textData(70000);
    Bytes f = frameOf(src, &p);
    LZ4F_dctx* dctx = nullptr;
    NANOLIZE_CHECK(LZ4F_createDecompressionContext(&dctx, LZ4F_VERSION) == 0);
    LZ4F_frameInfo_t info;
    memset(&info, 0, sizeof(info));
    size_t n = f.size();
    size_t r = LZ4F_getFrameInfo(dctx, &info, f.data(), &n);
    NANOLIZE_CHECK(!LZ4F_isError(r) && r > 0);
    NANOLIZE_CHECK(n == 19);
    NANOLIZE_CHECK(n == LZ4F_headerSize(f.data(), LZ4F_MIN_SIZE_TO_KNOW_HEADER_LENGTH));
    NANOLIZE_CHECK(info.blockSizeID == LZ4F_max256KB);
    NANOLIZE_CHECK(info.blockMode == LZ4F_blockIndependent);
    NANOLIZE_CHECK(info.contentChecksumFlag == LZ4F_contentChecksumEnabled);
    NANOLIZE_CHECK(info.blockChecksumFlag == LZ4F_blockChecksumEnabled);
    NANOLIZE_CHECK(info.frameType == LZ4F_frame);
    NANOLIZE_CHECK(info.contentSize == 70000);
    NANOLIZE_CHECK(info.dictID == 0x11223344u);
    /* decoding goes on behind the header */
    Bytes body(f.begin() + 19, f.end());
    Bytes out;
    NANOLIZE_CHECK(decodeWith(dctx, body, 500, 3000, out) == 0);
    NANOLIZE_CHECK(out == src);
    LZ4F_freeDecompressionContext(dctx);
}

NANOLIZE_TEST(skippable_and_successive_frames) {
    const Bytes hello = fromHex("04224d186040820500008068656c6c6f00000000");
    Bytes all = fromHex("502a4d1803000000aabbcc");           /* skippable, 3 bytes */
    all.insert(all.end(), hello.begin(), hello.end());
    Bytes skipF = fromHex("5f2a4d1800000000");                /* last skippable magic, empty */
    all.insert(all.end(), skipF.begin(), skipF.end());
    all.insert(all.end(), hello.begin(), hello.end());
    const size_t ins[3] = {1, 5, 4096};
    for (int i = 0; i < 3; i++) {
        Bytes out;
        NANOLIZE_CHECK(decodeFresh(all, ins[i], 64, out) == 0);
        NANOLIZE_CHECK(out == Bytes({'h', 'e', 'l', 'l', 'o', 'h', 'e', 'l', 'l', 'o'}));
    }
    /* a skippable frame alone: all of it consumed, nothing produced, end of frame */
    LZ4F_dctx* dctx = nullptr;
    NANOLIZE_CHECK(LZ4F_createDecompressionContext(&dctx, LZ4F_VERSION) == 0);
    unsigned char out[8];
    size_t outSize = sizeof(out);
    size_t inSize = 11 + hello.size();
    size_t r = LZ4F_decompress(dctx, out, &outSize, all.data(), &inSize, nullptr);
    NANOLIZE_CHECK(r == 0);
    NANOLIZE_CHECK(inSize == 11 && outSize == 0);
    LZ4F_freeDecompressionContext(dctx);
    /* 0x184D2A60 is past the skippable range */
    Bytes out2;
    NANOLIZE_CHECK(nameOf(decodeFresh(fromHex("602a4d1803000000aabbcc"), 64, 64, out2)) == "ERROR_frameType_unknown");
}

NANOLIZE_TEST(dictionary_compression_and_decoding) {
    const Bytes dict = noiseData(1000, 9);
    const Bytes src = dict;   /* compresses only with the dictionary */
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    p.frameInfo.dictID = 77;
    Bytes plain = frameOf(src, &p);
    NANOLIZE_CHECK(plain.size() == 11 + 4 + 1000 + 4);

    LZ4F_CDict* cdict = LZ4F_createCDict(dict.data(), dict.size());
    NANOLIZE_CHECK(cdict != nullptr);
    LZ4F_cctx* cctx = nullptr;
    NANOLIZE_CHECK(LZ4F_createCompressionContext(&cctx, LZ4F_VERSION) == 0);
    Bytes withDict(LZ4F_compressFrameBound(src.size(), &p));
    size_t n = LZ4F_compressFrame_usingCDict(cctx, withDict.data(), withDict.size(), src.data(), src.size(), cdict, &p);
    NANOLIZE_CHECK(!LZ4F_isError(n));
    NANOLIZE_CHECK(n < 60);
    withDict.resize(n);
    NANOLIZE_CHECK(Bytes(withDict.begin() + 6, withDict.begin() + 10) == fromHex("4d000000"));   /* dictionary id 77 */
    Bytes out;
    NANOLIZE_CHECK(decodeFresh(withDict, 9, 100, out, &dict) == 0);
    NANOLIZE_CHECK(out == src);
    /* without the dictionary the content cannot be had */
    Bytes none;
    size_t r = decodeFresh(withDict, 9, 100, none);
    NANOLIZE_CHECK(LZ4F_isError(r) || none != src);
    /* a NULL dictionary compresses as without one */
    Bytes noDict(LZ4F_compressFrameBound(src.size(), &p));
    n = LZ4F_compressFrame_usingCDict(cctx, noDict.data(), noDict.size(), src.data(), src.size(), nullptr, &p);
    NANOLIZE_CHECK(!LZ4F_isError(n));
    noDict.resize(n);
    NANOLIZE_CHECK(noDict == plain);

    /* streaming, with the digested dictionary and with the raw one */
    for (int raw = 0; raw < 2; raw++) {
        Bytes dst(LZ4F_HEADER_SIZE_MAX + LZ4F_compressBound(src.size(), &p));
        size_t pos = raw ? LZ4F_compressBegin_usingDict(cctx, dst.data(), dst.size(), dict.data(), dict.size(), &p)
                         : LZ4F_compressBegin_usingCDict(cctx, dst.data(), dst.size(), cdict, &p);
        NANOLIZE_CHECK(pos == 11);
        n = LZ4F_compressUpdate(cctx, dst.data() + pos, dst.size() - pos, src.data(), src.size(), nullptr);
        NANOLIZE_CHECK(!LZ4F_isError(n));
        pos += n;
        n = LZ4F_compressEnd(cctx, dst.data() + pos, dst.size() - pos, nullptr);
        NANOLIZE_CHECK(!LZ4F_isError(n));
        pos += n;
        NANOLIZE_CHECK(pos < 60);
        dst.resize(pos);
        Bytes back;
        NANOLIZE_CHECK(decodeFresh(dst, 4, 33, back, &dict) == 0);
        NANOLIZE_CHECK(back == src);
    }
    NANOLIZE_CHECK(LZ4F_freeCompressionContext(cctx) == 0);
    LZ4F_freeCDict(cdict);
}

NANOLIZE_TEST(workers_field_and_uncompressed_update) {
    Bytes src = textData(5000);
    LZ4F_preferences_t p;
    memset(&p, 0, sizeof(p));
    Bytes single = frameOf(src, &p);
    p.nbWorkers = 4;
    Bytes multi = frameOf(src, &p);
    NANOLIZE_CHECK(multi == single);
    NANOLIZE_CHECK(LZ4F_getMaxNbWorkers() == 0);   /* this build has no LZ4F_MULTITHREAD */

    LZ4F_cctx* cctx = nullptr;
    NANOLIZE_CHECK(LZ4F_createCompressionContext(&cctx, LZ4F_VERSION) == 0);
    NANOLIZE_CHECK(LZ4F_cctx_size(cctx) > 0);
    Bytes dst(LZ4F_HEADER_SIZE_MAX + 2 * LZ4F_compressBound(64, nullptr));
    size_t pos = LZ4F_compressBegin(cctx, dst.data(), dst.size(), nullptr);
    NANOLIZE_CHECK(pos == 7);
    Bytes rep(64, (unsigned char)'a');
    size_t n = LZ4F_uncompressedUpdate(cctx, dst.data() + pos, dst.size() - pos, rep.data(), rep.size(), nullptr);
    NANOLIZE_CHECK(!LZ4F_isError(n));
    pos += n;
    n = LZ4F_compressEnd(cctx, dst.data() + pos, dst.size() - pos, nullptr);
    NANOLIZE_CHECK(!LZ4F_isError(n));
    dst.resize(pos + n);
    /* the 64 bytes are stored as they are: block size with its highest bit set, then the bytes */
    NANOLIZE_CHECK(dst.size() == 7 + 4 + 64 + 4);
    NANOLIZE_CHECK(Bytes(dst.begin() + 7, dst.begin() + 11) == fromHex("40000080"));
    NANOLIZE_CHECK(Bytes(dst.begin() + 11, dst.begin() + 75) == rep);
    Bytes out;
    NANOLIZE_CHECK(decodeFresh(dst, 10, 10, out) == 0);
    NANOLIZE_CHECK(out == rep);
    NANOLIZE_CHECK(LZ4F_freeCompressionContext(cctx) == 0);
}
