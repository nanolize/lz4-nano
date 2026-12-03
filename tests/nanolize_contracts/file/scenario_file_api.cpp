// Scenarios of the file API (lib/lz4file.h) : what is written for an input, and how errors read.
// Every case writes its files into the directory that NANOLIZE_TMP names.
#include "nanolize.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "lz4file.h"

static std::string tmpPath(const char* name)
{
    const char* dir = std::getenv("NANOLIZE_TMP");
    if (dir == nullptr) throw std::runtime_error("NANOLIZE_TMP is not set");
    return std::string(dir) + "/" + name;
}

static std::string hexOfFile(const std::string& path)
{
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) throw std::runtime_error("cannot open " + path);
    std::string out;
    int c;
    static const char digits[] = "0123456789abcdef";
    while ((c = std::fgetc(f)) != EOF) { out += digits[(c >> 4) & 15]; out += digits[c & 15]; }
    std::fclose(f);
    return out;
}

// the result of a call : a number, or the name of the error
static std::string show(size_t result)
{
    if (LZ4F_isError(result)) return std::string("error:") + LZ4F_getErrorName(result);
    return std::to_string((unsigned long long)result);
}

// writes @text with @prefs, in one LZ4F_write(), and shows the results and the bytes of the file
static std::string written(const std::string& text, const LZ4F_preferences_t* prefs)
{
    std::string const path = tmpPath("out.lz4");
    FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) throw std::runtime_error("cannot create " + path);
    LZ4_writeFile_t* w = nullptr;
    std::string out = "open=" + show(LZ4F_writeOpen(&w, f, prefs));
    if (w != nullptr) {
        out += " write=" + show(LZ4F_write(w, text.data(), text.size()));
        out += " close=" + show(LZ4F_writeClose(w));
    }
    std::fclose(f);
    return out + " file=" + hexOfFile(path);
}

static LZ4F_preferences_t noPrefs()
{
    LZ4F_preferences_t prefs;
    std::memset(&prefs, 0, sizeof(prefs));
    return prefs;
}

NANOLIZE_SCENARIO(write_short_text_default_preferences)
{
    return written("hello hello hello hello hello hello hello hello", nullptr);
}

NANOLIZE_SCENARIO(write_with_content_checksum)
{
    LZ4F_preferences_t prefs = noPrefs();
    prefs.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
    return written("abcabcabcabcabcabcabcabcabcabcabcabc", &prefs);
}

NANOLIZE_SCENARIO(write_with_block_checksum_independent_256kb)
{
    LZ4F_preferences_t prefs = noPrefs();
    prefs.frameInfo.blockChecksumFlag = LZ4F_blockChecksumEnabled;
    prefs.frameInfo.blockMode = LZ4F_blockIndependent;
    prefs.frameInfo.blockSizeID = LZ4F_max256KB;
    return written("abcabcabcabcabcabcabcabcabcabcabcabc", &prefs);
}

NANOLIZE_SCENARIO(write_with_content_size_that_is_not_met)
{
    LZ4F_preferences_t prefs = noPrefs();
    prefs.frameInfo.contentSize = 100;
    return written("only ten b", &prefs);
}

NANOLIZE_SCENARIO(write_with_invalid_block_size_id)
{
    LZ4F_preferences_t prefs = noPrefs();
    prefs.frameInfo.blockSizeID = (LZ4F_blockSizeID_t)2;
    return written("abc", &prefs);
}

NANOLIZE_SCENARIO(write_null_buffer_of_size_zero)
{
    std::string const path = tmpPath("out.lz4");
    FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) throw std::runtime_error("cannot create " + path);
    LZ4_writeFile_t* w = nullptr;
    std::string out = "open=" + show(LZ4F_writeOpen(&w, f, nullptr));
    out += " write=" + show(LZ4F_write(w, nullptr, 0));
    out += " close=" + show(LZ4F_writeClose(w));
    std::fclose(f);
    return out + " file=" + hexOfFile(path);
}

// reads a file holding @bytes by calls of @chunk bytes, at most @calls of them, then seeks and reads again
static std::string readBack(const std::vector<unsigned char>& bytes, size_t chunk, int calls)
{
    std::string const path = tmpPath("in.lz4");
    FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) throw std::runtime_error("cannot create " + path);
    if (!bytes.empty()) std::fwrite(bytes.data(), 1, bytes.size(), f);
    std::fclose(f);
    f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) throw std::runtime_error("cannot open " + path);
    LZ4_readFile_t* r = nullptr;
    std::string out = "open=" + show(LZ4F_readOpen(&r, f));
    if (r != nullptr) {
        std::vector<char> buf(chunk + 1);
        for (int n = 0; n < calls; n++) {
            size_t const got = LZ4F_read(r, buf.data(), chunk);
            out += " read=" + show(got);
            if (!LZ4F_isError(got)) out += "[" + std::string(buf.data(), got) + "]";
            out += " tell=" + std::to_string(LZ4F_tell(r));
        }
        out += " seek(2,SET)=" + show(LZ4F_seek(r, 2, SEEK_SET));
        out += " tell=" + std::to_string(LZ4F_tell(r));
        {   size_t const got = LZ4F_read(r, buf.data(), chunk);
            out += " read=" + show(got);
            if (!LZ4F_isError(got)) out += "[" + std::string(buf.data(), got) + "]";
        }
        out += " seek(1000,CUR)=" + show(LZ4F_seek(r, 1000, SEEK_CUR));
        out += " tell=" + std::to_string(LZ4F_tell(r));
        out += " seek(0,END)=" + show(LZ4F_seek(r, 0, SEEK_END));
        out += " close=" + show(LZ4F_readClose(r));
    }
    std::fclose(f);
    return out;
}

static std::vector<unsigned char> frameOfText(const std::string& text, const LZ4F_preferences_t* prefs)
{
    std::vector<unsigned char> out(LZ4F_compressFrameBound(text.size(), prefs));
    size_t const r = LZ4F_compressFrame(out.data(), out.size(), text.data(), text.size(), prefs);
    if (LZ4F_isError(r)) throw std::runtime_error(LZ4F_getErrorName(r));
    out.resize(r);
    return out;
}

NANOLIZE_SCENARIO(read_complete_frame_by_five_bytes)
{
    return readBack(frameOfText("0123456789abc", nullptr), 5, 4);
}

NANOLIZE_SCENARIO(read_frame_without_its_end_mark)
{
    std::vector<unsigned char> frame = frameOfText("0123456789abc", nullptr);
    frame.resize(frame.size() - 4);
    return readBack(frame, 5, 4);
}

NANOLIZE_SCENARIO(read_frame_with_wrong_content_checksum)
{
    LZ4F_preferences_t prefs = noPrefs();
    prefs.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
    std::vector<unsigned char> frame = frameOfText("0123456789abc", &prefs);
    frame[frame.size() - 1] ^= 0x55;
    return readBack(frame, 5, 4);
}

NANOLIZE_SCENARIO(read_two_frames_then_garbage)
{
    std::vector<unsigned char> file = frameOfText("first", nullptr);
    std::vector<unsigned char> const second = frameOfText("second", nullptr);
    file.insert(file.end(), second.begin(), second.end());
    static const unsigned char garbage[12] = { 'g', 'a', 'r', 'b', 'a', 'g', 'e', '!', '!', '!', '!', '!' };
    file.insert(file.end(), garbage, garbage + 12);
    return readBack(file, 4, 5);
}

NANOLIZE_SCENARIO(open_file_of_seven_bytes)
{
    std::vector<unsigned char> frame = frameOfText("", nullptr);
    frame.resize(7);
    return readBack(frame, 5, 1);
}

NANOLIZE_SCENARIO(open_file_with_unknown_magic_number)
{
    return readBack(std::vector<unsigned char>(20, 'z'), 5, 1);
}
