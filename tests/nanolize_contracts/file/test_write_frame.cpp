// Write side of the file API (lib/lz4file.h): LZ4F_writeOpen, LZ4F_write, LZ4F_writeClose.
// Every case writes its files into the directory that NANOLIZE_TMP names.
#include "nanolize.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "lz4file.h"

typedef std::vector<unsigned char> Bytes;

static std::string tmpPath(const char* name)
{
    const char* dir = std::getenv("NANOLIZE_TMP");
    if (dir == nullptr) throw std::runtime_error("NANOLIZE_TMP is not set");
    return std::string(dir) + "/" + name;
}

static FILE* openFile(const std::string& path, const char* mode)
{
    FILE* f = std::fopen(path.c_str(), mode);
    if (f == nullptr) throw std::runtime_error("cannot open " + path);
    return f;
}

static Bytes readAll(const std::string& path)
{
    FILE* f = openFile(path, "rb");
    Bytes out;
    unsigned char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.insert(out.end(), buf, buf + n);
    std::fclose(f);
    return out;
}

// compressible and not periodic : words of a small dictionary in a pseudo-random order
static Bytes textData(size_t size, unsigned seed)
{
    Bytes v;
    unsigned s = seed;
    v.reserve(size + 16);
    while (v.size() < size) {
        s = s * 1103515245u + 12345u;
        unsigned const w = (s >> 16) % 64;
        unsigned const len = 3 + (w % 6);
        for (unsigned k = 0; k < len; k++) v.push_back((unsigned char)(w * 7 + k * 3 + 1));
    }
    v.resize(size);
    return v;
}

static Bytes noiseData(size_t size, unsigned seed)
{
    Bytes v(size);
    unsigned s = seed;
    for (size_t i = 0; i < size; i++) {
        s = s * 1103515245u + 12345u;
        v[i] = (unsigned char)(s >> 24);
    }
    return v;
}

struct Decoded {
    Bytes content;
    size_t consumed;      // bytes of the input that the frame decoder took
    size_t lastStatus;    // last return value of LZ4F_decompress() : 0 when a frame is complete
    LZ4F_frameInfo_t info;
};

// decodes one frame with the frame decoder of lz4frame.h
static Decoded decodeOneFrame(const Bytes& frame)
{
    Decoded d;
    LZ4F_dctx* dctx = nullptr;
    d.consumed = 0;
    d.lastStatus = 1;
    std::memset(&d.info, 0, sizeof(d.info));
    if (LZ4F_isError(LZ4F_createDecompressionContext(&dctx, LZ4F_VERSION))) throw std::runtime_error("no dctx");
    {   size_t srcSize = frame.size();
        size_t const r = LZ4F_getFrameInfo(dctx, &d.info, frame.data(), &srcSize);
        if (LZ4F_isError(r)) { LZ4F_freeDecompressionContext(dctx); throw std::runtime_error("no frame header"); }
        d.consumed = srcSize;
    }
    Bytes out(1 << 16);
    while (d.consumed < frame.size()) {
        size_t dstSize = out.size();
        size_t srcSize = frame.size() - d.consumed;
        size_t const r = LZ4F_decompress(dctx, out.data(), &dstSize, frame.data() + d.consumed, &srcSize, nullptr);
        if (LZ4F_isError(r)) { LZ4F_freeDecompressionContext(dctx); throw std::runtime_error(LZ4F_getErrorName(r)); }
        d.content.insert(d.content.end(), out.begin(), out.begin() + (long)dstSize);
        d.consumed += srcSize;
        d.lastStatus = r;
        if (r == 0) break;
        if (srcSize == 0 && dstSize == 0) break;
    }
    LZ4F_freeDecompressionContext(dctx);
    return d;
}

static long flushedSize(FILE* f)
{
    if (std::fflush(f) != 0) throw std::runtime_error("fflush failed");
    return std::ftell(f);
}

// LZ4F_writeOpen() writes the frame header, LZ4F_writeClose() the end of the frame :
// with default parameters an empty frame is a 7-byte header and a 4-byte end mark.
NANOLIZE_TEST(open_writes_header_close_writes_end_mark)
{
    std::string const path = tmpPath("empty.lz4");
    FILE* const f = openFile(path, "wb");
    LZ4_writeFile_t* w = nullptr;
    NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, nullptr) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(w != nullptr);
    NANOLIZE_CHECK(flushedSize(f) == 7);
    {   Bytes const header = readAll(path);
        static const unsigned char expected[7] = { 0x04, 0x22, 0x4D, 0x18, 0x40, 0x40, 0xC0 };
        NANOLIZE_CHECK(header.size() == 7);
        NANOLIZE_CHECK(std::memcmp(header.data(), expected, 7) == 0);
    }
    NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(flushedSize(f) == 11);
    NANOLIZE_CHECK(std::fclose(f) == 0);   /* the FILE* is still the caller's */
    {   Bytes const frame = readAll(path);
        static const unsigned char expected[11] = { 0x04, 0x22, 0x4D, 0x18, 0x40, 0x40, 0xC0, 0, 0, 0, 0 };
        NANOLIZE_CHECK(frame.size() == 11);
        NANOLIZE_CHECK(std::memcmp(frame.data(), expected, 11) == 0);
        Decoded const d = decodeOneFrame(frame);
        NANOLIZE_CHECK(d.lastStatus == 0);
        NANOLIZE_CHECK(d.consumed == 11);
        NANOLIZE_CHECK(d.content.empty());
    }
}

// several LZ4F_write() calls make one frame, which the frame decoder decodes back to the bytes written
NANOLIZE_TEST(small_writes_decode_with_frame_decoder)
{
    std::string const path = tmpPath("small.lz4");
    FILE* const f = openFile(path, "wb");
    LZ4_writeFile_t* w = nullptr;
    static const char part1[] = "hello, ";
    static const char part2[] = "lz4 file api";
    static const char part3[] = "!";
    NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, nullptr) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_write(w, part1, 7) == 7);
    NANOLIZE_CHECK(LZ4F_write(w, part2, 12) == 12);
    NANOLIZE_CHECK(LZ4F_write(w, part3, 1) == 1);
    NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(std::fclose(f) == 0);

    Bytes const frame = readAll(path);
    Decoded const d = decodeOneFrame(frame);
    std::string const text(d.content.begin(), d.content.end());
    NANOLIZE_CHECK(d.lastStatus == 0);
    NANOLIZE_CHECK(d.consumed == frame.size());   /* one frame, and nothing after it */
    NANOLIZE_CHECK(text == "hello, lz4 file api!");
    NANOLIZE_CHECK(d.info.frameType == LZ4F_frame);
    NANOLIZE_CHECK(d.info.blockSizeID == LZ4F_max64KB);
    NANOLIZE_CHECK(d.info.blockMode == LZ4F_blockLinked);
    NANOLIZE_CHECK(d.info.contentChecksumFlag == LZ4F_noContentChecksum);
    NANOLIZE_CHECK(d.info.blockChecksumFlag == LZ4F_noBlockChecksum);
    NANOLIZE_CHECK(d.info.contentSize == 0);
}

// a write of zero bytes returns 0 and adds nothing : the closed file is an empty frame
NANOLIZE_TEST(write_of_zero_bytes)
{
    std::string const path = tmpPath("zero.lz4");
    FILE* const f = openFile(path, "wb");
    LZ4_writeFile_t* w = nullptr;
    char byte = 'x';
    NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, nullptr) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_write(w, &byte, 0) == 0);
    NANOLIZE_CHECK(LZ4F_write(w, &byte, 0) == 0);
    NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(std::fclose(f) == 0);
    Bytes const frame = readAll(path);
    NANOLIZE_CHECK(frame.size() == 11);
    Decoded const d = decodeOneFrame(frame);
    NANOLIZE_CHECK(d.lastStatus == 0);
    NANOLIZE_CHECK(d.content.empty());
}

// a single byte : the smallest content
NANOLIZE_TEST(write_of_one_byte)
{
    std::string const path = tmpPath("one.lz4");
    FILE* const f = openFile(path, "wb");
    LZ4_writeFile_t* w = nullptr;
    char byte = 'x';
    NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, nullptr) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_write(w, &byte, 1) == 1);
    NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(std::fclose(f) == 0);
    Bytes const frame = readAll(path);
    /* header, block header, 1 byte stored, end mark */
    static const unsigned char expected[16] = { 0x04, 0x22, 0x4D, 0x18, 0x40, 0x40, 0xC0,
                                                0x01, 0x00, 0x00, 0x80, 'x', 0, 0, 0, 0 };
    NANOLIZE_CHECK(frame.size() == 16);
    NANOLIZE_CHECK(std::memcmp(frame.data(), expected, 16) == 0);
}

// a write larger than a block is cut into blocks : everything decodes back, whatever the sizes of the writes
NANOLIZE_TEST(large_writes_span_blocks)
{
    size_t const total = 300 * 1024 + 123;
    Bytes const src = textData(total, 7);
    static const size_t firstWrites[] = { 1, 65535, 65536, 65537, 300 * 1024 + 123 };
    for (size_t n = 0; n < sizeof(firstWrites) / sizeof(firstWrites[0]); n++) {
        std::string const path = tmpPath("large.lz4");
        FILE* const f = openFile(path, "wb");
        LZ4_writeFile_t* w = nullptr;
        size_t const first = firstWrites[n];
        NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, nullptr) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(LZ4F_write(w, src.data(), first) == first);
        if (first < total) {
            NANOLIZE_CHECK(LZ4F_write(w, src.data() + first, total - first) == total - first);
        }
        NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(std::fclose(f) == 0);

        Bytes const frame = readAll(path);
        NANOLIZE_CHECK(frame.size() < total);   /* the data is compressible */
        Decoded const d = decodeOneFrame(frame);
        NANOLIZE_CHECK(d.lastStatus == 0);
        NANOLIZE_CHECK(d.consumed == frame.size());
        NANOLIZE_CHECK(d.content == src);
    }
}

// incompressible data is stored : 7 bytes of header, 4 per block header, 4 of end mark
NANOLIZE_TEST(incompressible_data_is_stored)
{
    std::string const path = tmpPath("noise.lz4");
    FILE* const f = openFile(path, "wb");
    LZ4_writeFile_t* w = nullptr;
    Bytes const src = noiseData(1000, 99);
    NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, nullptr) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_write(w, src.data(), src.size()) == src.size());
    NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(std::fclose(f) == 0);
    Bytes const frame = readAll(path);
    NANOLIZE_CHECK(frame.size() == 7 + 4 + 1000 + 4);
    NANOLIZE_CHECK(std::memcmp(frame.data() + 11, src.data(), 1000) == 0);
    Decoded const d = decodeOneFrame(frame);
    NANOLIZE_CHECK(d.lastStatus == 0);
    NANOLIZE_CHECK(d.content == src);
}

// the preferences given to LZ4F_writeOpen() are the parameters of the frame
NANOLIZE_TEST(preferences_shape_the_frame)
{
    std::string const path = tmpPath("prefs.lz4");
    FILE* const f = openFile(path, "wb");
    LZ4_writeFile_t* w = nullptr;
    LZ4F_preferences_t prefs;
    Bytes const src = textData(600 * 1024, 3);
    std::memset(&prefs, 0, sizeof(prefs));
    prefs.frameInfo.blockSizeID = LZ4F_max256KB;
    prefs.frameInfo.blockMode = LZ4F_blockIndependent;
    prefs.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
    prefs.frameInfo.blockChecksumFlag = LZ4F_blockChecksumEnabled;
    prefs.compressionLevel = 9;
    NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, &prefs) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(flushedSize(f) == 7);
    NANOLIZE_CHECK(LZ4F_write(w, src.data(), src.size()) == src.size());
    NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(std::fclose(f) == 0);

    Bytes const frame = readAll(path);
    Decoded const d = decodeOneFrame(frame);
    NANOLIZE_CHECK(d.lastStatus == 0);
    NANOLIZE_CHECK(d.consumed == frame.size());
    NANOLIZE_CHECK(d.content == src);
    NANOLIZE_CHECK(d.info.blockSizeID == LZ4F_max256KB);
    NANOLIZE_CHECK(d.info.blockMode == LZ4F_blockIndependent);
    NANOLIZE_CHECK(d.info.contentChecksumFlag == LZ4F_contentChecksumEnabled);
    NANOLIZE_CHECK(d.info.blockChecksumFlag == LZ4F_blockChecksumEnabled);
}

// each of the four block sizes is accepted ; a value that is none of them is refused
// before anything is written, and the handle is set to NULL
NANOLIZE_TEST(block_size_ids)
{
    static const int valid[] = { LZ4F_default, LZ4F_max64KB, LZ4F_max256KB, LZ4F_max1MB, LZ4F_max4MB };
    static const int reported[] = { LZ4F_max64KB, LZ4F_max64KB, LZ4F_max256KB, LZ4F_max1MB, LZ4F_max4MB };
    static const int invalid[] = { 1, 3, 8, 100 };
    for (size_t n = 0; n < 5; n++) {
        std::string const path = tmpPath("bsid.lz4");
        FILE* const f = openFile(path, "wb");
        LZ4_writeFile_t* w = nullptr;
        LZ4F_preferences_t prefs;
        std::memset(&prefs, 0, sizeof(prefs));
        prefs.frameInfo.blockSizeID = (LZ4F_blockSizeID_t)valid[n];
        NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, &prefs) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(w != nullptr);
        NANOLIZE_CHECK(LZ4F_write(w, "abc", 3) == 3);
        NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(std::fclose(f) == 0);
        Decoded const d = decodeOneFrame(readAll(path));
        NANOLIZE_CHECK(d.info.blockSizeID == (LZ4F_blockSizeID_t)reported[n]);
        NANOLIZE_CHECK(d.content.size() == 3 && std::memcmp(d.content.data(), "abc", 3) == 0);
    }
    for (size_t n = 0; n < 4; n++) {
        std::string const path = tmpPath("badbsid.lz4");
        FILE* const f = openFile(path, "wb");
        int placeholder = 0;
        LZ4_writeFile_t* w = (LZ4_writeFile_t*)(void*)&placeholder;   /* initial value : overwritten */
        LZ4F_preferences_t prefs;
        std::memset(&prefs, 0, sizeof(prefs));
        prefs.frameInfo.blockSizeID = (LZ4F_blockSizeID_t)invalid[n];
        LZ4F_errorCode_t const r = LZ4F_writeOpen(&w, f, &prefs);
        NANOLIZE_CHECK(LZ4F_isError(r));
        NANOLIZE_CHECK(LZ4F_getErrorCode(r) == LZ4F_ERROR_maxBlockSize_invalid);
        NANOLIZE_CHECK(w == nullptr);
        NANOLIZE_CHECK(flushedSize(f) == 0);
        NANOLIZE_CHECK(std::fclose(f) == 0);
    }
}

// what LZ4F_write() wrote, LZ4F_read() decodes back
NANOLIZE_TEST(written_file_reads_back_with_file_reader)
{
    std::string const path = tmpPath("roundtrip.lz4");
    Bytes const src = textData(200 * 1000, 11);
    {   FILE* const f = openFile(path, "wb");
        LZ4_writeFile_t* w = nullptr;
        NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, nullptr) == LZ4F_OK_NoError);
        for (size_t pos = 0; pos < src.size(); pos += 1000)
            NANOLIZE_CHECK(LZ4F_write(w, src.data() + pos, 1000) == 1000);
        NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(std::fclose(f) == 0);
    }
    {   FILE* const f = openFile(path, "rb");
        LZ4_readFile_t* r = nullptr;
        Bytes decoded(src.size() + 10);
        NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(LZ4F_read(r, decoded.data(), decoded.size()) == src.size());
        NANOLIZE_CHECK(std::memcmp(decoded.data(), src.data(), src.size()) == 0);
        NANOLIZE_CHECK(LZ4F_read(r, decoded.data(), decoded.size()) == 0);
        NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(std::fclose(f) == 0);
    }
}

// LZ4F_writeClose() frees the handle and leaves the FILE* open : a second frame, and bytes of the
// caller's own, can follow in the same FILE*
NANOLIZE_TEST(file_stays_open_after_close)
{
    std::string const path = tmpPath("two.lz4");
    FILE* const f = openFile(path, "wb");
    LZ4_writeFile_t* w = nullptr;
    NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, nullptr) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_write(w, "first", 5) == 5);
    NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
    long const firstSize = flushedSize(f);
    NANOLIZE_CHECK(firstSize == 7 + 4 + 5 + 4);

    w = nullptr;
    NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, nullptr) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_write(w, "second", 6) == 6);
    NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(flushedSize(f) == firstSize + 7 + 4 + 6 + 4);
    NANOLIZE_CHECK(std::fwrite("tail", 1, 4, f) == 4);
    NANOLIZE_CHECK(std::fclose(f) == 0);

    Bytes const all = readAll(path);
    NANOLIZE_CHECK(all.size() == (size_t)firstSize + 21 + 4);
    NANOLIZE_CHECK(std::memcmp(all.data() + all.size() - 4, "tail", 4) == 0);
    Decoded const d1 = decodeOneFrame(Bytes(all.begin(), all.begin() + firstSize));
    Decoded const d2 = decodeOneFrame(Bytes(all.begin() + firstSize, all.end() - 4));
    NANOLIZE_CHECK(d1.lastStatus == 0 && d2.lastStatus == 0);
    NANOLIZE_CHECK(std::string(d1.content.begin(), d1.content.end()) == "first");
    NANOLIZE_CHECK(std::string(d2.content.begin(), d2.content.end()) == "second");
}
