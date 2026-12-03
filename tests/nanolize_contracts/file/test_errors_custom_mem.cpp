// Errors of the file API (lib/lz4file.h) and the _advanced open functions with an LZ4F_CustomMem.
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

static void writeBytes(const std::string& path, const Bytes& content)
{
    FILE* f = openFile(path, "wb");
    if (!content.empty() && std::fwrite(content.data(), 1, content.size(), f) != content.size())
        throw std::runtime_error("cannot write " + path);
    if (std::fclose(f) != 0) throw std::runtime_error("cannot close " + path);
}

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

static Bytes frameOf(const Bytes& src)
{
    Bytes out(LZ4F_compressFrameBound(src.size(), nullptr));
    static const unsigned char none = 0;
    size_t const r = LZ4F_compressFrame(out.data(), out.size(), src.empty() ? &none : src.data(), src.size(), nullptr);
    if (LZ4F_isError(r)) throw std::runtime_error(LZ4F_getErrorName(r));
    out.resize(r);
    return out;
}

static bool isCode(size_t result, LZ4F_errorCodes code)
{
    return LZ4F_isError(result) && LZ4F_getErrorCode(result) == code;
}

/* ===== an allocator that counts, and fails from a chosen call on ===== */
struct Counter {
    long allocs;        /* successful allocations */
    long frees;
    long live;          /* allocated and not freed */
    long failFrom;      /* the call, counted from 1, from which allocations fail : 0 for never */
    long calls;
};

static void* countingAlloc(void* opaque, size_t size)
{
    Counter* const c = (Counter*)opaque;
    c->calls++;
    if (c->failFrom != 0 && c->calls >= c->failFrom) return nullptr;
    void* const p = std::malloc(size ? size : 1);
    if (p != nullptr) { c->allocs++; c->live++; }
    return p;
}

static void countingFree(void* opaque, void* address)
{
    Counter* const c = (Counter*)opaque;
    if (address == nullptr) return;
    c->frees++;
    c->live--;
    std::free(address);
}

static LZ4F_CustomMem customMem(Counter* counter)
{
    LZ4F_CustomMem cmem;
    cmem.customAlloc = countingAlloc;
    cmem.customCalloc = nullptr;
    cmem.customFree = countingFree;
    cmem.opaqueState = counter;
    return cmem;
}

// a NULL handle, FILE* or buffer : ERROR_parameter_null, and the calls around it still work
NANOLIZE_TEST(null_arguments_of_the_write_functions)
{
    std::string const path = tmpPath("null.lz4");
    FILE* const f = openFile(path, "wb");
    char buf[4] = { 'a', 'b', 'c', 'd' };
    int placeholder = 0;
    LZ4_writeFile_t* w = (LZ4_writeFile_t*)(void*)&placeholder;
    NANOLIZE_CHECK(isCode(LZ4F_writeOpen(nullptr, f, nullptr), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(isCode(LZ4F_writeOpen(&w, nullptr, nullptr), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(w == nullptr);   /* set to NULL on failure */
    NANOLIZE_CHECK(isCode(LZ4F_writeOpen_advanced(&w, nullptr, nullptr, LZ4F_defaultCMem), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, nullptr) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(isCode(LZ4F_write(nullptr, buf, sizeof(buf)), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(isCode(LZ4F_write(w, nullptr, sizeof(buf)), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(LZ4F_write(w, buf, sizeof(buf)) == sizeof(buf));
    NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);   /* a NULL argument is no write failure */
    NANOLIZE_CHECK(isCode(LZ4F_writeClose(nullptr), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(std::fclose(f) == 0);
}

NANOLIZE_TEST(null_arguments_of_the_read_functions)
{
    std::string const path = tmpPath("null.lz4");
    Bytes const src = textData(100, 1);
    writeBytes(path, frameOf(src));
    FILE* const f = openFile(path, "rb");
    unsigned char buf[200];
    int placeholder = 0;
    LZ4_readFile_t* r = (LZ4_readFile_t*)(void*)&placeholder;
    NANOLIZE_CHECK(isCode(LZ4F_readOpen(nullptr, f), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(isCode(LZ4F_readOpen(&r, nullptr), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(r == nullptr);   /* set to NULL on failure */
    NANOLIZE_CHECK(isCode(LZ4F_readOpen_advanced(&r, nullptr, LZ4F_defaultCMem), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(isCode(LZ4F_read(nullptr, buf, sizeof(buf)), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(isCode(LZ4F_read(r, nullptr, sizeof(buf)), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(isCode(LZ4F_seek(nullptr, 0, SEEK_SET), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(LZ4F_tell(nullptr) == 0);
    NANOLIZE_CHECK(LZ4F_tell(r) == 0);
    NANOLIZE_CHECK(LZ4F_read(r, buf, sizeof(buf)) == 100);   /* a NULL argument is no decoding error */
    NANOLIZE_CHECK(std::memcmp(buf, src.data(), 100) == 0);
    NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
    NANOLIZE_CHECK(isCode(LZ4F_readClose(nullptr), LZ4F_ERROR_parameter_null));
    NANOLIZE_CHECK(std::fclose(f) == 0);
}

// a FILE* that cannot be written (opened for reading) : the header's fwrite fails, ERROR_io_write
NANOLIZE_TEST(write_open_on_unwritable_file)
{
    std::string const path = tmpPath("ro.lz4");
    writeBytes(path, Bytes());
    FILE* const f = openFile(path, "rb");
    int placeholder = 0;
    LZ4_writeFile_t* w = (LZ4_writeFile_t*)(void*)&placeholder;
    NANOLIZE_CHECK(isCode(LZ4F_writeOpen(&w, f, nullptr), LZ4F_ERROR_io_write));
    NANOLIZE_CHECK(w == nullptr);
    std::fclose(f);
}

// the FILE* stops being writable after the opening : LZ4F_write() reports ERROR_io_write when a
// block's fwrite fails, and LZ4F_writeClose() reports that failure again
NANOLIZE_TEST(write_failure_is_reported_by_write_and_by_close)
{
    std::string const path = tmpPath("w.lz4");
    FILE* f = openFile(path, "wb");
    LZ4_writeFile_t* w = nullptr;
    Bytes const src = noiseData(200 * 1024, 5);   /* more than a block : output for sure */
    NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, nullptr) == LZ4F_OK_NoError);
    f = std::freopen(path.c_str(), "rb", f);      /* the same FILE*, now for reading only */
    NANOLIZE_CHECK(f != nullptr);
    NANOLIZE_CHECK(isCode(LZ4F_write(w, src.data(), src.size()), LZ4F_ERROR_io_write));
    NANOLIZE_CHECK(isCode(LZ4F_writeClose(w), LZ4F_ERROR_io_write));
    std::fclose(f);
}

// a small write stays within the compressor : it succeeds, and the failure shows at LZ4F_writeClose(),
// which writes the last block and the end of the frame
NANOLIZE_TEST(write_failure_at_close)
{
    std::string const path = tmpPath("w.lz4");
    FILE* f = openFile(path, "wb");
    LZ4_writeFile_t* w = nullptr;
    NANOLIZE_CHECK(LZ4F_writeOpen(&w, f, nullptr) == LZ4F_OK_NoError);
    f = std::freopen(path.c_str(), "rb", f);
    NANOLIZE_CHECK(f != nullptr);
    NANOLIZE_CHECK(LZ4F_write(w, "abc", 3) == 3);
    NANOLIZE_CHECK(isCode(LZ4F_writeClose(w), LZ4F_ERROR_io_write));
    std::fclose(f);
}

// a FILE* that cannot be read (opened for writing) : ERROR_io_read at the opening
NANOLIZE_TEST(read_open_on_unreadable_file)
{
    std::string const path = tmpPath("wo.lz4");
    writeBytes(path, frameOf(textData(100, 2)));
    FILE* const f = openFile(path, "ab");
    int placeholder = 0;
    LZ4_readFile_t* r = (LZ4_readFile_t*)(void*)&placeholder;
    NANOLIZE_CHECK(isCode(LZ4F_readOpen(&r, f), LZ4F_ERROR_io_read));
    NANOLIZE_CHECK(r == nullptr);
    std::fclose(f);
}

// a failed fread is ERROR_io_read, where the end of the file is 0 : the same complete frame is read
// from a FILE* that stays readable, and from one that stops being readable after the opening
NANOLIZE_TEST(read_failure_is_not_end_of_data)
{
    std::string const path = tmpPath("r.lz4");
    Bytes const src = textData(100000, 3);
    writeBytes(path, frameOf(src));
    Bytes buf(src.size() + 100);
    {   FILE* const f = openFile(path, "rb");
        LZ4_readFile_t* r = nullptr;
        NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(LZ4F_read(r, buf.data(), buf.size()) == src.size());
        NANOLIZE_CHECK(LZ4F_read(r, buf.data(), buf.size()) == 0);
        NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(std::fclose(f) == 0);
    }
    {   FILE* f = openFile(path, "rb");
        LZ4_readFile_t* r = nullptr;
        NANOLIZE_CHECK(LZ4F_readOpen(&r, f) == LZ4F_OK_NoError);
        f = std::freopen(path.c_str(), "ab", f);   /* the same FILE*, now for writing only */
        NANOLIZE_CHECK(f != nullptr);
        NANOLIZE_CHECK(isCode(LZ4F_read(r, buf.data(), buf.size()), LZ4F_ERROR_io_read));
        NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
        std::fclose(f);
    }
}

// LZ4F_writeOpen_advanced() and LZ4F_readOpen_advanced() : the handle and its buffers come from the
// custom allocator, with its opaque state, and are all given back at the closing
NANOLIZE_TEST(custom_allocator_serves_write_and_read)
{
    std::string const path = tmpPath("cmem.lz4");
    Bytes const src = textData(300000, 4);
    Counter counter = { 0, 0, 0, 0, 0 };
    {   FILE* const f = openFile(path, "wb");
        LZ4_writeFile_t* w = nullptr;
        NANOLIZE_CHECK(LZ4F_writeOpen_advanced(&w, f, nullptr, customMem(&counter)) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(w != nullptr);
        NANOLIZE_CHECK(counter.allocs >= 2);   /* the handle and its buffer at least */
        NANOLIZE_CHECK(counter.live >= 2);
        NANOLIZE_CHECK(LZ4F_write(w, src.data(), src.size()) == src.size());
        NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(counter.live == 0);     /* everything released */
        NANOLIZE_CHECK(counter.frees == counter.allocs);
        NANOLIZE_CHECK(std::fclose(f) == 0);
    }
    {   FILE* const f = openFile(path, "rb");
        LZ4_readFile_t* r = nullptr;
        Bytes buf(src.size());
        long const before = counter.allocs;
        NANOLIZE_CHECK(LZ4F_readOpen_advanced(&r, f, customMem(&counter)) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(r != nullptr);
        NANOLIZE_CHECK(counter.allocs >= before + 2);   /* the handle and its buffer at least */
        NANOLIZE_CHECK(counter.live >= 2);
        NANOLIZE_CHECK(LZ4F_read(r, buf.data(), buf.size()) == src.size());
        NANOLIZE_CHECK(buf == src);
        NANOLIZE_CHECK(LZ4F_seek(r, 1000, SEEK_SET) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(LZ4F_read(r, buf.data(), 500) == 500);
        NANOLIZE_CHECK(std::memcmp(buf.data(), src.data() + 1000, 500) == 0);
        NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
        NANOLIZE_CHECK(counter.live == 0);
        NANOLIZE_CHECK(counter.frees == counter.allocs);
        NANOLIZE_CHECK(std::fclose(f) == 0);
    }
}

// an allocator that gives nothing, or that fails from its 2nd, 3rd, ... call on : as long as the
// opening fails, it fails with ERROR_allocation_failed, a NULL handle and nothing left allocated.
// The number of the call is raised until the opening first succeeds, however many calls it makes.
NANOLIZE_TEST(allocation_failure_at_open)
{
    std::string const path = tmpPath("fail.lz4");
    writeBytes(path, frameOf(textData(100, 6)));
    long const limit = 100000;   /* ends the loops ; no opening makes that many allocations */
    {   long failures = 0;
        for (long failFrom = 1; failFrom <= limit; failFrom++) {
            Counter counter = { 0, 0, 0, failFrom, 0 };
            FILE* const f = openFile(tmpPath("out.lz4"), "wb");
            int placeholder = 0;
            LZ4_writeFile_t* w = (LZ4_writeFile_t*)(void*)&placeholder;
            size_t const result = LZ4F_writeOpen_advanced(&w, f, nullptr, customMem(&counter));
            if (result == LZ4F_OK_NoError) {   /* enough allocations were served : close the handle */
                NANOLIZE_CHECK(w != nullptr);
                NANOLIZE_CHECK(LZ4F_writeClose(w) == LZ4F_OK_NoError);
                NANOLIZE_CHECK(counter.live == 0);
                NANOLIZE_CHECK(std::fclose(f) == 0);
                break;
            }
            NANOLIZE_CHECK(isCode(result, LZ4F_ERROR_allocation_failed));
            NANOLIZE_CHECK(w == nullptr);
            NANOLIZE_CHECK(counter.live == 0);   /* what was allocated before the failure is released */
            NANOLIZE_CHECK(std::fclose(f) == 0);
            failures++;
        }
        NANOLIZE_CHECK(failures >= 1);   /* failFrom = 1 : the handle itself cannot be allocated */
    }
    {   long failures = 0;
        for (long failFrom = 1; failFrom <= limit; failFrom++) {
            Counter counter = { 0, 0, 0, failFrom, 0 };
            FILE* const f = openFile(path, "rb");
            int placeholder = 0;
            LZ4_readFile_t* r = (LZ4_readFile_t*)(void*)&placeholder;
            size_t const result = LZ4F_readOpen_advanced(&r, f, customMem(&counter));
            if (result == LZ4F_OK_NoError) {
                NANOLIZE_CHECK(r != nullptr);
                NANOLIZE_CHECK(LZ4F_readClose(r) == LZ4F_OK_NoError);
                NANOLIZE_CHECK(counter.live == 0);
                NANOLIZE_CHECK(std::fclose(f) == 0);
                break;
            }
            NANOLIZE_CHECK(isCode(result, LZ4F_ERROR_allocation_failed));
            NANOLIZE_CHECK(r == nullptr);
            NANOLIZE_CHECK(counter.live == 0);
            NANOLIZE_CHECK(std::fclose(f) == 0);
            failures++;
        }
        NANOLIZE_CHECK(failures >= 1);
    }
}
