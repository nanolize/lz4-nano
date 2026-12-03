// Read side of the file API (lib/lz4file.h): LZ4F_readOpen, LZ4F_read, LZ4F_seek, LZ4F_tell, LZ4F_readClose.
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

// a file of the case's own holding @content, opened for reading at its start
static FILE* fileWith(const char* name, const Bytes& content)
{
    std::string const path = tmpPath(name);
    FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) throw std::runtime_error("cannot create " + path);
    if (!content.empty() && std::fwrite(content.data(), 1, content.size(), f) != content.size())
        throw std::runtime_error("cannot write " + path);
    if (std::fclose(f) != 0) throw std::runtime_error("cannot close " + path);
    f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) throw std::runtime_error("cannot open " + path);
    return f;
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

static LZ4F_preferences_t makePrefs(LZ4F_blockMode_t mode, int blockChecksum)
{
    LZ4F_preferences_t prefs;
    std::memset(&prefs, 0, sizeof(prefs));
    prefs.frameInfo.blockMode = mode;
    prefs.frameInfo.blockChecksumFlag = blockChecksum ? LZ4F_blockChecksumEnabled : LZ4F_noBlockChecksum;
    return prefs;
}

// one frame made by the frame encoder of lz4frame.h
static Bytes frameOf(const Bytes& src, const LZ4F_preferences_t* prefs)
{
    Bytes out(LZ4F_compressFrameBound(src.size(), prefs));
    static const unsigned char none = 0;
    size_t const r = LZ4F_compressFrame(out.data(), out.size(), src.empty() ? &none : src.data(), src.size(), prefs);
    if (LZ4F_isError(r)) throw std::runtime_error(LZ4F_getErrorName(r));
    out.resize(r);
    return out;
}

static Bytes concat(const Bytes& a, const Bytes& b)
{
    Bytes out(a);
    out.insert(out.end(), b.begin(), b.end());
    return out;
}

static bool sameBytes(const unsigned char* a, const unsigned char* b, size_t size)
{
    return std::memcmp(a, b, size) == 0;
}

// LZ4F_read() returns the number of bytes delivered, then 0 at the end of the data, again and again
NANOLIZE_TEST(read_delivers_content_then_zero)
{
    Bytes const src = textData(1000, 1);
    FILE* const f = fileWith("a.lz4", frameOf(src, nullptr));
    LZ4_readFile_t* r = nullptr;
    Bytes buf(4096, 0xEE);
    NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(r != nullptr);
    NANOLIZE_CHECK(LZ4F_tell(r) == 0);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 400) == 400);
    NANOLIZE_CHECK(sameBytes(buf.data(), src.data(), 400));
    NANOLIZE_CHECK(buf[400] == 0xEE);                       /* no more than asked */
    NANOLIZE_CHECK(LZ4F_tell(r) == 400);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 0) == 0);        /* nothing asked */
    NANOLIZE_CHECK(LZ4F_tell(r) == 400);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 4096) == 600);   /* less than asked : the end */
    NANOLIZE_CHECK(sameBytes(buf.data(), src.data() + 400, 600));
    NANOLIZE_CHECK(LZ4F_tell(r) == 1000);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 4096) == 0);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 1) == 0);
    NANOLIZE_CHECK(LZ4F_tell(r) == 1000);
    NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(std::fclose(f) == 0);   /* the FILE* is still the caller's */
}

// byte by byte, by the exact size, and by more than the content
NANOLIZE_TEST(read_by_chunks_of_any_size)
{
    Bytes const src = textData(70000, 2);   /* more than one 64 KB block */
    Bytes const frame = frameOf(src, nullptr);
    static const size_t chunks[] = { 1, 7, 65536, 70000, 70001 };
    for (size_t n = 0; n < sizeof(chunks) / sizeof(chunks[0]); n++) {
        FILE* const f = fileWith("chunks.lz4", frame);
        LZ4_readFile_t* r = nullptr;
        Bytes decoded;
        Bytes buf(chunks[n]);
        size_t got = 0;
        size_t calls = 0;
        NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
        do {
            got = LZ4F_read(r, buf.data(), buf.size());
            NANOLIZE_CHECK(!LZ4F_isError(got));
            NANOLIZE_CHECK(got <= buf.size());
            decoded.insert(decoded.end(), buf.begin(), buf.begin() + (long)got);
            calls++;
        } while (got != 0 && calls < 80000);
        NANOLIZE_CHECK(got == 0);
        NANOLIZE_CHECK(decoded == src);
        NANOLIZE_CHECK(LZ4F_tell(r) == 70000);
        NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(std::fclose(f) == 0);
    }
}

// an empty frame : 0 at once
NANOLIZE_TEST(read_empty_frame)
{
    Bytes const frame = frameOf(Bytes(), nullptr);
    NANOLIZE_CHECK(frame.size() == 11);
    FILE* const f = fileWith("empty.lz4", frame);
    LZ4_readFile_t* r = nullptr;
    unsigned char buf[8];
    NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_read(r, buf, sizeof(buf)) == 0);
    NANOLIZE_CHECK(LZ4F_tell(r) == 0);
    NANOLIZE_CHECK(LZ4F_seek(r, 0, SEEK_SET) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_read(r, buf, sizeof(buf)) == 0);
    NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(std::fclose(f) == 0);
}

// frames that follow each other, with a skippable frame between them, read as one stream of data
NANOLIZE_TEST(read_concatenated_frames)
{
    Bytes const a = textData(300, 3);
    Bytes const b = textData(500, 4);
    static const unsigned char skippable[] = { 0x53, 0x2A, 0x4D, 0x18, 3, 0, 0, 0, 'x', 'y', 'z' };
    Bytes file = frameOf(a, nullptr);
    file.insert(file.end(), skippable, skippable + sizeof(skippable));
    file = concat(file, frameOf(b, nullptr));
    FILE* const f = fileWith("multi.lz4", file);
    LZ4_readFile_t* r = nullptr;
    Bytes buf(2000);
    Bytes const expected = concat(a, b);
    NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), buf.size()) == 800);
    NANOLIZE_CHECK(sameBytes(buf.data(), expected.data(), 800));
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), buf.size()) == 0);
    NANOLIZE_CHECK(LZ4F_tell(r) == 800);
    /* back into the first frame, then across the border */
    NANOLIZE_CHECK(LZ4F_seek(r, 290, SEEK_SET) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 20) == 20);
    NANOLIZE_CHECK(sameBytes(buf.data(), expected.data() + 290, 20));
    NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(std::fclose(f) == 0);
}

// a file shorter than the smallest frame (7 bytes of header and 4 of end mark) cannot be opened
NANOLIZE_TEST(open_short_files)
{
    Bytes const frame = frameOf(Bytes(), nullptr);
    NANOLIZE_CHECK(frame.size() == 11);
    for (size_t n = 0; n <= 11; n++) {
        FILE* const f = fileWith("short.lz4", Bytes(frame.begin(), frame.begin() + (long)n));
        int placeholder = 0;
        LZ4_readFile_t* r = (LZ4_readFile_t*)(void*)&placeholder;   /* initial value : overwritten */
        LZ4F_errorCode_t const result = LZ4F_readOpen(&r, f);
        if (n < 11) {
            NANOLIZE_CHECK(LZ4F_isError(result));
            NANOLIZE_CHECK(LZ4F_getErrorCode(result) == LZ4F_ERROR_io_read);
            NANOLIZE_CHECK(r == nullptr);
        } else {
            unsigned char byte;
            NANOLIZE_CHECK(result == LZ4F_OK_NoError);
            NANOLIZE_CHECK(r != nullptr);
            NANOLIZE_CHECK(LZ4F_read(r, &byte, 1) == 0);
            NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
        }
        NANOLIZE_CHECK(std::fclose(f) == 0);
    }
}

// a skippable frame alone is a complete file of 8 bytes and more, without content
NANOLIZE_TEST(open_skippable_frame_only)
{
    for (unsigned payload = 0; payload < 4; payload++) {
        unsigned char frame[11] = { 0x50, 0x2A, 0x4D, 0x18, 0, 0, 0, 0, 1, 2, 3 };
        frame[4] = (unsigned char)payload;
        FILE* const f = fileWith("skip.lz4", Bytes(frame, frame + 8 + payload));
        LZ4_readFile_t* r = nullptr;
        unsigned char byte;
        NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(LZ4F_read(r, &byte, 1) == 0);
        NANOLIZE_CHECK(LZ4F_tell(r) == 0);
        NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(std::fclose(f) == 0);
    }
}

// what is no LZ4 frame is refused at the opening, with the frame decoder's error, and the handle is NULL
NANOLIZE_TEST(open_rejects_what_is_no_frame)
{
    {   Bytes const junk(32, 'j');
        FILE* const f = fileWith("junk.lz4", junk);
        int placeholder = 0;
        LZ4_readFile_t* r = (LZ4_readFile_t*)(void*)&placeholder;
        LZ4F_errorCode_t const result = LZ4F_readOpen(&r, f);
        NANOLIZE_CHECK(LZ4F_isError(result));
        NANOLIZE_CHECK(LZ4F_getErrorCode(result) == LZ4F_ERROR_frameType_unknown);
        NANOLIZE_CHECK(r == nullptr);
        NANOLIZE_CHECK(std::fclose(f) == 0);
    }
    {   Bytes frame = frameOf(textData(100, 5), nullptr);
        frame[6] ^= 0xFF;   /* the header's checksum */
        FILE* const f = fileWith("badheader.lz4", frame);
        LZ4_readFile_t* r = nullptr;
        LZ4F_errorCode_t const result = LZ4F_readOpen(&r, f);
        NANOLIZE_CHECK(LZ4F_isError(result));
        NANOLIZE_CHECK(LZ4F_getErrorCode(result) == LZ4F_ERROR_headerChecksum_invalid);
        NANOLIZE_CHECK(r == nullptr);
        NANOLIZE_CHECK(std::fclose(f) == 0);
    }
}

// a file that ends within a frame : ERROR_io_read, where a complete one gives its content and then 0
NANOLIZE_TEST(read_truncated_file)
{
    Bytes const src = textData(256, 6);
    Bytes const frame = frameOf(src, nullptr);
    static const size_t cuts[] = { 0, 1, 4, 8 };
    for (size_t n = 0; n < 4; n++) {
        FILE* const f = fileWith("cut.lz4", Bytes(frame.begin(), frame.end() - (long)cuts[n]));
        LZ4_readFile_t* r = nullptr;
        Bytes buf(300);
        NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
        size_t const got = LZ4F_read(r, buf.data(), buf.size());
        if (cuts[n] == 0) {
            NANOLIZE_CHECK(got == 256);
            NANOLIZE_CHECK(sameBytes(buf.data(), src.data(), 256));
            NANOLIZE_CHECK(LZ4F_read(r, buf.data(), buf.size()) == 0);
        } else {
            NANOLIZE_CHECK(LZ4F_isError(got));
            NANOLIZE_CHECK(LZ4F_getErrorCode(got) == LZ4F_ERROR_io_read);
        }
        NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(std::fclose(f) == 0);
    }
}

// LZ4F_seek() from the beginning and from the current position ; LZ4F_tell() follows
NANOLIZE_TEST(seek_set_and_cur)
{
    Bytes const src = textData(200000, 7);
    FILE* const f = fileWith("seek.lz4", frameOf(src, nullptr));
    LZ4_readFile_t* r = nullptr;
    Bytes buf(1000);
    NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);

    NANOLIZE_CHECK(LZ4F_seek(r, 150000, SEEK_SET) == LZ4F_OK_NoError);   /* forward */
    NANOLIZE_CHECK(LZ4F_tell(r) == 150000);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 1000) == 1000);
    NANOLIZE_CHECK(sameBytes(buf.data(), src.data() + 150000, 1000));
    NANOLIZE_CHECK(LZ4F_tell(r) == 151000);

    NANOLIZE_CHECK(LZ4F_seek(r, -141000, SEEK_CUR) == LZ4F_OK_NoError);   /* backward */
    NANOLIZE_CHECK(LZ4F_tell(r) == 10000);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 1000) == 1000);
    NANOLIZE_CHECK(sameBytes(buf.data(), src.data() + 10000, 1000));

    NANOLIZE_CHECK(LZ4F_seek(r, 0, SEEK_CUR) == LZ4F_OK_NoError);         /* stays */
    NANOLIZE_CHECK(LZ4F_tell(r) == 11000);
    NANOLIZE_CHECK(LZ4F_seek(r, 70000, SEEK_CUR) == LZ4F_OK_NoError);     /* forward, into another block */
    NANOLIZE_CHECK(LZ4F_tell(r) == 81000);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 1000) == 1000);
    NANOLIZE_CHECK(sameBytes(buf.data(), src.data() + 81000, 1000));

    NANOLIZE_CHECK(LZ4F_seek(r, -82000, SEEK_CUR) == LZ4F_OK_NoError);    /* exactly to the beginning */
    NANOLIZE_CHECK(LZ4F_tell(r) == 0);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 1000) == 1000);
    NANOLIZE_CHECK(sameBytes(buf.data(), src.data(), 1000));

    NANOLIZE_CHECK(LZ4F_seek(r, 200000, SEEK_SET) == LZ4F_OK_NoError);    /* exactly to the end */
    NANOLIZE_CHECK(LZ4F_tell(r) == 200000);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 1000) == 0);
    NANOLIZE_CHECK(LZ4F_seek(r, 199999, SEEK_SET) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 1000) == 1);
    NANOLIZE_CHECK(buf[0] == src[199999]);
    NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(std::fclose(f) == 0);
}

// what LZ4F_seek() does not support is an error and leaves the position where it was ;
// beyond the end it stops at the end and returns an error
NANOLIZE_TEST(seek_unsupported_and_out_of_range)
{
    Bytes const src = textData(5000, 8);
    FILE* const f = fileWith("range.lz4", frameOf(src, nullptr));
    LZ4_readFile_t* r = nullptr;
    Bytes buf(100);
    NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 100) == 100);

    LZ4F_errorCode_t e = LZ4F_seek(r, 0, SEEK_END);
    NANOLIZE_CHECK(LZ4F_isError(e));
    NANOLIZE_CHECK(LZ4F_getErrorCode(e) == LZ4F_ERROR_parameter_invalid);
    e = LZ4F_seek(r, -1, SEEK_SET);
    NANOLIZE_CHECK(LZ4F_isError(e));
    NANOLIZE_CHECK(LZ4F_getErrorCode(e) == LZ4F_ERROR_parameter_invalid);
    e = LZ4F_seek(r, -101, SEEK_CUR);   /* one before the beginning */
    NANOLIZE_CHECK(LZ4F_isError(e));
    NANOLIZE_CHECK(LZ4F_getErrorCode(e) == LZ4F_ERROR_parameter_invalid);
    NANOLIZE_CHECK(LZ4F_tell(r) == 100);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 100) == 100);
    NANOLIZE_CHECK(sameBytes(buf.data(), src.data() + 100, 100));

    e = LZ4F_seek(r, 5001, SEEK_SET);   /* one beyond the end */
    NANOLIZE_CHECK(LZ4F_isError(e));
    NANOLIZE_CHECK(LZ4F_getErrorCode(e) == LZ4F_ERROR_parameter_invalid);
    NANOLIZE_CHECK(LZ4F_tell(r) == 5000);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 100) == 0);
    NANOLIZE_CHECK(LZ4F_seek(r, -5000, SEEK_CUR) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 100) == 100);
    NANOLIZE_CHECK(sameBytes(buf.data(), src.data(), 100));
    NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(std::fclose(f) == 0);
}

// seeks over megabytes, in frames with independent blocks and with linked blocks, land on the right bytes
NANOLIZE_TEST(seek_in_large_file)
{
    Bytes const src = textData(3 * 1024 * 1024 + 777, 9);
    size_t const half = 1500000;
    LZ4F_preferences_t const independent = makePrefs(LZ4F_blockIndependent, 0);
    LZ4F_preferences_t const linked = makePrefs(LZ4F_blockLinked, 0);
    Bytes const file = concat(frameOf(Bytes(src.begin(), src.begin() + (long)half), &independent),
                              frameOf(Bytes(src.begin() + (long)half, src.end()), &linked));
    FILE* const f = fileWith("big.lz4", file);
    LZ4_readFile_t* r = nullptr;
    Bytes buf(3000);
    static const size_t positions[] = { 3000000, 100, 1499000, 2900000, 1048576, 2097152, 0, 3143000, 70000, 1500000 };
    NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
    for (size_t n = 0; n < sizeof(positions) / sizeof(positions[0]); n++) {
        size_t const pos = positions[n];
        NANOLIZE_CHECK(LZ4F_seek(r, (long long)pos, SEEK_SET) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(LZ4F_tell(r) == pos);
        NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 3000) == 3000);
        NANOLIZE_CHECK(sameBytes(buf.data(), src.data() + pos, 3000));
        NANOLIZE_CHECK(LZ4F_tell(r) == pos + 3000);
    }
    NANOLIZE_CHECK(LZ4F_seek(r, (long long)src.size(), SEEK_SET) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 1) == 0);
    NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(std::fclose(f) == 0);
}

// after a decoding error LZ4F_read() keeps returning that error, until a backward LZ4F_seek()
NANOLIZE_TEST(read_error_is_kept_until_backward_seek)
{
    static const unsigned char src[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    static const unsigned char corrupted[] = { 1, 0, 0, 0,               /* compressed block of 1 byte */
                                               0x00,                     /* token */
                                               0xAA, 0xAA, 0xAA, 0xAA,   /* wrong block checksum */
                                               0, 0, 0, 0 };             /* end mark */
    LZ4F_preferences_t const prefs = makePrefs(LZ4F_blockLinked, 1);
    Bytes frame = frameOf(Bytes(src, src + 8), &prefs);
    NANOLIZE_CHECK(frame.size() == 7 + 4 + 8 + 4 + 4);   /* header, block header, block, its checksum, end mark */
    frame.resize(frame.size() - 4);                      /* the valid block stays */
    frame.insert(frame.end(), corrupted, corrupted + sizeof(corrupted));

    FILE* const f = fileWith("corrupt.lz4", frame);
    LZ4_readFile_t* r = nullptr;
    unsigned char buf[64];
    NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
    size_t const first = LZ4F_read(r, buf, sizeof(buf));
    NANOLIZE_CHECK(LZ4F_isError(first));
    NANOLIZE_CHECK(LZ4F_getErrorCode(first) == LZ4F_ERROR_blockChecksum_invalid);
    NANOLIZE_CHECK(LZ4F_read(r, buf, sizeof(buf)) == first);   /* the same error */
    NANOLIZE_CHECK(LZ4F_read(r, buf, 1) == first);

    NANOLIZE_CHECK(LZ4F_seek(r, 0, SEEK_SET) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(LZ4F_tell(r) == 0);
    NANOLIZE_CHECK(LZ4F_read(r, buf, 8) == 8);                  /* the valid block decodes again */
    NANOLIZE_CHECK(sameBytes(buf, src, 8));
    NANOLIZE_CHECK(LZ4F_read(r, buf, 1) == first);              /* and the corrupted one fails again */
    NANOLIZE_CHECK(LZ4F_read(r, buf, 1) == first);
    NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(std::fclose(f) == 0);
}

// the FILE* need not start at the beginning of the file : positions count from where the frame begins,
// and after LZ4F_readClose() the FILE* is the caller's to use again
NANOLIZE_TEST(frame_behind_a_prefix_and_reopen)
{
    Bytes const src = textData(3000, 10);
    Bytes const frame = frameOf(src, nullptr);
    Bytes const file = concat(Bytes(5, '#'), frame);
    FILE* const f = fileWith("prefix.lz4", file);
    Bytes buf(4000);
    for (int pass = 0; pass < 2; pass++) {
        LZ4_readFile_t* r = nullptr;
        NANOLIZE_CHECK(std::fseek(f, 5, SEEK_SET) == 0);
        NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(LZ4F_read(r, buf.data(), buf.size()) == 3000);
        NANOLIZE_CHECK(sameBytes(buf.data(), src.data(), 3000));
        NANOLIZE_CHECK(LZ4F_seek(r, 10, SEEK_SET) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 50) == 50);
        NANOLIZE_CHECK(sameBytes(buf.data(), src.data() + 10, 50));
        NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
    }
    NANOLIZE_CHECK(std::fclose(f) == 0);
}
