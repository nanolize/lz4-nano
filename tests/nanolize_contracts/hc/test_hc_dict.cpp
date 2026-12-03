// Dictionaries of an HC stream: LZ4_loadDictHC, LZ4_saveDictHC, LZ4_attach_HC_dictionary.
#define LZ4_HC_STATIC_LINKING_ONLY
#include "nanolize.h"
#include "lz4.h"
#include "lz4hc.h"

#include <cstddef>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

// Deterministic "typical" data: words drawn from a small vocabulary.
std::string make_text(std::size_t n, unsigned seed) {
    static const char* const words[16] = {"alpha", "beta", "gamma", "delta", "epsilon", "zeta", "eta", "theta",
                                          "iota", "kappa", "lambda", "mu", "nu", "xi", "omicron", "pi"};
    std::string s;
    unsigned x = seed;
    while (s.size() < n) {
        x = x * 1103515245u + 12345u;
        s += words[(x >> 16) & 15u];
        s += ' ';
    }
    s.resize(n);
    return s;
}

// Deterministic bytes without repetitions worth a match.
std::string make_noise(std::size_t n, unsigned seed) {
    std::string s(n, '\0');
    unsigned x = seed;
    for (std::size_t i = 0; i < n; i++) {
        x = x * 1103515245u + 12345u;
        s[i] = (char)((x >> 16) & 0xFFu);
    }
    return s;
}

std::string hc(const std::string& src, int level) {
    std::vector<char> dst((std::size_t)LZ4_compressBound((int)src.size()) + 1);
    int const n = LZ4_compress_HC(src.data(), dst.data(), (int)src.size(), (int)dst.size(), level);
    if (n <= 0) throw std::string("LZ4_compress_HC gave no block");
    return std::string(dst.data(), (std::size_t)n);
}

// Decodes a block with `dict` (dictSize bytes) as the history before it; "<ERR>" where the block is not valid.
std::string decode(const std::string& block, std::size_t maxSize, const char* dict, std::size_t dictSize) {
    std::vector<char> out(maxSize + 16, '#');
    int const n = LZ4_decompress_safe_usingDict(block.data(), out.data(), (int)block.size(), (int)maxSize, dict,
                                                (int)dictSize);
    if (n < 0) return std::string("<ERR>");
    return std::string(out.data(), (std::size_t)n);
}

struct Stream {
    LZ4_streamHC_t* s;
    Stream() : s(LZ4_createStreamHC()) {
        if (s == nullptr) throw std::string("LZ4_createStreamHC gave no stream");
    }
    ~Stream() { LZ4_freeStreamHC(s); }
};

std::string next_block(LZ4_streamHC_t* s, const std::string& src) {
    std::vector<char> dst((std::size_t)LZ4_compressBound((int)src.size()) + 1);
    int const n = LZ4_compress_HC_continue(s, src.data(), dst.data(), (int)src.size(), (int)dst.size());
    if (n <= 0) throw std::string("LZ4_compress_HC_continue gave no block");
    return std::string(dst.data(), (std::size_t)n);
}

}  // namespace

NANOLIZE_TEST(load_dict_returns_the_bytes_loaded) {
    const std::string big = make_noise(70000, 5);
    Stream st;
    NANOLIZE_CHECK(LZ4_loadDictHC(st.s, big.data(), 70000) == 65536);
    NANOLIZE_CHECK(LZ4_loadDictHC(st.s, big.data(), 65537) == 65536);
    NANOLIZE_CHECK(LZ4_loadDictHC(st.s, big.data(), 65536) == 65536);
    NANOLIZE_CHECK(LZ4_loadDictHC(st.s, big.data(), 65535) == 65535);
    NANOLIZE_CHECK(LZ4_loadDictHC(st.s, big.data(), 1000) == 1000);
    NANOLIZE_CHECK(LZ4_loadDictHC(st.s, big.data(), 3) == 3);
    NANOLIZE_CHECK(LZ4_loadDictHC(st.s, big.data(), 0) == 0);
    NANOLIZE_CHECK(LZ4_loadDictHC(st.s, big.data(), -5) == 0);
}

NANOLIZE_TEST(loaded_dictionary_is_the_history_of_the_first_block) {
    const std::string dict = make_text(5000, 42);
    const std::string src = dict.substr(1000, 2000);
    const int levels[5] = {2, 5, 9, 10, 12};
    Stream st;
    for (int li = 0; li < 5; li++) {
        LZ4_resetStreamHC_fast(st.s, levels[li]);
        NANOLIZE_CHECK(LZ4_loadDictHC(st.s, dict.data(), 5000) == 5000);
        const std::string block = next_block(st.s, src);
        const std::string alone = hc(src, levels[li]);
        NANOLIZE_CHECK(block.size() * 4u < alone.size());
        NANOLIZE_CHECK(decode(block, 2000, dict.data(), 5000) == src);
        NANOLIZE_CHECK(decode(block, 2000, nullptr, 0) != src);
        // loading again starts over: the same block once more
        NANOLIZE_CHECK(LZ4_loadDictHC(st.s, dict.data(), 5000) == 5000);
        NANOLIZE_CHECK(next_block(st.s, src) == block);
    }
}

NANOLIZE_TEST(empty_dictionary_keeps_the_level_and_gives_the_plain_block) {
    const std::string dict = make_text(5000, 42);
    const std::string src = dict.substr(1000, 2000);
    const int levels[4] = {2, 5, 9, 12};
    Stream st;
    for (int li = 0; li < 4; li++) {
        LZ4_resetStreamHC_fast(st.s, levels[li]);
        NANOLIZE_CHECK(LZ4_loadDictHC(st.s, dict.data(), 0) == 0);
        NANOLIZE_CHECK(next_block(st.s, src) == hc(src, levels[li]));
        LZ4_resetStreamHC_fast(st.s, levels[li]);
        NANOLIZE_CHECK(LZ4_loadDictHC(st.s, dict.data(), -1) == 0);
        NANOLIZE_CHECK(next_block(st.s, src) == hc(src, levels[li]));
    }
}

NANOLIZE_TEST(only_the_last_64_kb_of_a_larger_dictionary_are_loaded) {
    const std::string big = make_noise(70000, 5);
    const std::string head = big.substr(0, 2000);     // before the last 64 KB
    const std::string kept = big.substr(6000, 2000);  // within them
    const int levels[3] = {2, 9, 12};
    Stream st;
    for (int li = 0; li < 3; li++) {
        LZ4_resetStreamHC_fast(st.s, levels[li]);
        NANOLIZE_CHECK(LZ4_loadDictHC(st.s, big.data(), 70000) == 65536);
        const std::string far = next_block(st.s, head);
        NANOLIZE_CHECK(far.size() > 2000u);
        LZ4_resetStreamHC_fast(st.s, levels[li]);
        NANOLIZE_CHECK(LZ4_loadDictHC(st.s, big.data(), 70000) == 65536);
        const std::string near = next_block(st.s, kept);
        NANOLIZE_CHECK(near.size() < 40u);
        NANOLIZE_CHECK(decode(near, 2000, big.data() + 4464, 65536) == kept);
    }
}

NANOLIZE_TEST(save_dict_returns_what_it_saved) {
    const std::string a = make_text(10000, 7);
    std::vector<char> buf(70000, '#');
    Stream st;
    // nothing compressed yet: nothing to save
    NANOLIZE_CHECK(LZ4_saveDictHC(st.s, buf.data(), 65536) == 0);
    NANOLIZE_CHECK(buf[0] == '#');
    next_block(st.s, a);
    // the whole history where there is room for it
    NANOLIZE_CHECK(LZ4_saveDictHC(st.s, buf.data(), 100000) == 10000);
    NANOLIZE_CHECK(std::string(buf.data(), 10000) == a);
    NANOLIZE_CHECK(buf[10000] == '#');
    // the history is now the saved copy: saving it again moves the same bytes
    std::vector<char> buf2(70000, '#');
    NANOLIZE_CHECK(LZ4_saveDictHC(st.s, buf2.data(), 65536) == 10000);
    NANOLIZE_CHECK(std::string(buf2.data(), 10000) == a);
    // a smaller room keeps the end of the history
    std::vector<char> buf3(200, '#');
    NANOLIZE_CHECK(LZ4_saveDictHC(st.s, buf3.data(), 100) == 100);
    NANOLIZE_CHECK(std::string(buf3.data(), 100) == a.substr(9900));
    NANOLIZE_CHECK(buf3[100] == '#');
    NANOLIZE_CHECK(LZ4_saveDictHC(st.s, buf2.data(), 65536) == 100);
}

NANOLIZE_TEST(save_dict_with_less_than_four_bytes_saves_nothing) {
    const std::string a = make_text(10000, 7);
    char buf[200];
    std::memset(buf, '#', sizeof(buf));
    Stream st;
    next_block(st.s, a);
    NANOLIZE_CHECK(LZ4_saveDictHC(st.s, buf, 3) == 0);
    NANOLIZE_CHECK(buf[0] == '#');
    NANOLIZE_CHECK(LZ4_saveDictHC(st.s, buf, 100) == 0);
    LZ4_resetStreamHC_fast(st.s, 9);
    next_block(st.s, a);
    NANOLIZE_CHECK(LZ4_saveDictHC(st.s, buf, 4) == 4);
    NANOLIZE_CHECK(std::string(buf, 4) == a.substr(9996));
    NANOLIZE_CHECK(buf[4] == '#');
    NANOLIZE_CHECK(LZ4_saveDictHC(st.s, buf + 100, 100) == 4);
    LZ4_resetStreamHC_fast(st.s, 9);
    next_block(st.s, a);
    NANOLIZE_CHECK(LZ4_saveDictHC(st.s, nullptr, 0) == 0);
    NANOLIZE_CHECK(LZ4_saveDictHC(st.s, buf, 100) == 0);
}

NANOLIZE_TEST(save_dict_keeps_at_most_64_kb) {
    const std::string a = make_noise(70000, 5);
    std::vector<char> buf(70000, '#');
    Stream st;
    LZ4_resetStreamHC_fast(st.s, 2);
    next_block(st.s, a);
    NANOLIZE_CHECK(LZ4_saveDictHC(st.s, buf.data(), 70000) == 65536);
    NANOLIZE_CHECK(std::string(buf.data(), 65536) == a.substr(4464));
    NANOLIZE_CHECK(buf[65536] == '#');
}

NANOLIZE_TEST(saved_history_serves_the_next_block_after_the_source_is_overwritten) {
    const std::string src = make_text(10000, 7);
    const int levels[5] = {2, 5, 9, 10, 12};
    const int rooms[2] = {65536, 3000};
    for (int li = 0; li < 5; li++) {
        for (int ri = 0; ri < 2; ri++) {
            Stream st;
            LZ4_resetStreamHC_fast(st.s, levels[li]);
            std::string work = src;
            next_block(st.s, work);
            std::vector<char> saved(65536, '#');
            const int kept = LZ4_saveDictHC(st.s, saved.data(), rooms[ri]);
            NANOLIZE_CHECK(kept == (rooms[ri] < 10000 ? rooms[ri] : 10000));
            NANOLIZE_CHECK(std::string(saved.data(), (std::size_t)kept) == src.substr(10000u - (std::size_t)kept));
            // the input buffer is reused for the next block: the end of the first one again
            work = src.substr(8000, 2000);
            const std::string block = next_block(st.s, work);
            NANOLIZE_CHECK(block.size() < 100u);
            NANOLIZE_CHECK(decode(block, 2000, saved.data(), (std::size_t)kept) == src.substr(8000, 2000));
        }
    }
}

NANOLIZE_TEST(attached_dictionary_is_the_history_of_the_working_stream) {
    const std::string dict = make_text(8000, 42);
    const std::string small = dict.substr(1000, 2000);
    const std::string large = dict.substr(500, 6000);
    const int levels[5] = {2, 5, 9, 10, 12};
    for (int li = 0; li < 5; li++) {
        Stream ds;
        LZ4_resetStreamHC_fast(ds.s, levels[li]);
        NANOLIZE_CHECK(LZ4_loadDictHC(ds.s, dict.data(), 8000) == 8000);
        Stream ws;
        const std::string* const inputs[2] = {&small, &large};
        for (int i = 0; i < 2; i++) {
            const std::string& src = *inputs[i];
            LZ4_resetStreamHC_fast(ws.s, levels[li]);
            LZ4_attach_HC_dictionary(ws.s, ds.s);
            const std::string block = next_block(ws.s, src);
            NANOLIZE_CHECK(block.size() * 4u < hc(src, levels[li]).size());
            NANOLIZE_CHECK(decode(block, src.size(), dict.data(), 8000) == src);
            // the dictionary stream serves again, unchanged
            LZ4_resetStreamHC_fast(ws.s, levels[li]);
            LZ4_attach_HC_dictionary(ws.s, ds.s);
            NANOLIZE_CHECK(next_block(ws.s, src) == block);
            // a reset takes the dictionary away
            LZ4_resetStreamHC_fast(ws.s, levels[li]);
            NANOLIZE_CHECK(next_block(ws.s, src) == hc(src, levels[li]));
        }
    }
}

NANOLIZE_TEST(attaching_null_or_an_empty_stream_leaves_no_dictionary) {
    const std::string dict = make_text(8000, 42);
    const std::string src = dict.substr(1000, 2000);
    const int levels[3] = {2, 9, 12};
    for (int li = 0; li < 3; li++) {
        Stream ds;
        LZ4_resetStreamHC_fast(ds.s, levels[li]);
        NANOLIZE_CHECK(LZ4_loadDictHC(ds.s, dict.data(), 8000) == 8000);
        Stream ws;
        LZ4_resetStreamHC_fast(ws.s, levels[li]);
        LZ4_attach_HC_dictionary(ws.s, ds.s);
        LZ4_attach_HC_dictionary(ws.s, nullptr);
        NANOLIZE_CHECK(next_block(ws.s, src) == hc(src, levels[li]));
        Stream empty;
        LZ4_resetStreamHC_fast(ws.s, levels[li]);
        LZ4_attach_HC_dictionary(ws.s, empty.s);
        NANOLIZE_CHECK(next_block(ws.s, src) == hc(src, levels[li]));
    }
}

NANOLIZE_TEST(attached_dictionary_replaces_the_history_of_a_used_stream) {
    const std::string dict = make_text(8000, 42);
    const std::string src = dict.substr(1000, 2000);
    const std::string earlier = make_text(3000, 77);
    const int levels[3] = {2, 9, 12};
    for (int li = 0; li < 3; li++) {
        Stream ds;
        LZ4_resetStreamHC_fast(ds.s, levels[li]);
        NANOLIZE_CHECK(LZ4_loadDictHC(ds.s, dict.data(), 8000) == 8000);
        Stream ws;
        LZ4_resetStreamHC_fast(ws.s, levels[li]);
        next_block(ws.s, earlier);
        LZ4_attach_HC_dictionary(ws.s, ds.s);
        const std::string block = next_block(ws.s, src);
        // decodable with the dictionary alone: nothing refers to the earlier block
        NANOLIZE_CHECK(decode(block, 2000, dict.data(), 8000) == src);
        NANOLIZE_CHECK(block.size() * 4u < hc(src, levels[li]).size());
    }
}
