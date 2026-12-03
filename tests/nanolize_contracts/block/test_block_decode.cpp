// Decoding of LZ4 blocks by lib/lz4.c, through the public header lib/lz4.h.
// The blocks are written by hand after doc/lz4_Block_format.md, or by the library's compressor.
#define LZ4_STATIC_LINKING_ONLY
#define LZ4_DISABLE_DEPRECATE_WARNINGS
#include "nanolize.h"
#include "lz4.h"

#include <cstring>
#include <string>
#include <vector>

namespace {

std::string noise(size_t n, unsigned seed) {
    std::string s(n, '\0');
    unsigned x = seed * 2654435761u + 12345u;
    for (size_t i = 0; i < n; i++) {
        x = x * 1103515245u + 12345u;
        s[i] = (char)((x >> 16) & 0xFF);
    }
    return s;
}

std::string text(size_t n, unsigned seed) {
    static const char* const words[] = {"alpha ", "beta ", "gamma ", "delta ", "epsilon ", "zeta ",
                                        "compression ", "block ", "format ", "sequence ", "literal ", "match "};
    std::string s;
    unsigned x = seed * 40503u + 7u;
    while (s.size() < n) {
        x = x * 1103515245u + 12345u;
        s += words[(x >> 16) % 12];
    }
    s.resize(n);
    return s;
}

std::string bytes(const std::vector<int>& v) {
    std::string s;
    for (size_t i = 0; i < v.size(); i++) s.push_back((char)v[i]);
    return s;
}

std::string compress(const std::string& src) {
    std::string dst((size_t)LZ4_compressBound((int)src.size()), '\0');
    int const r = LZ4_compress_default(src.data(), &dst[0], (int)src.size(), (int)dst.size());
    if (r <= 0) throw std::string("compression failed");
    dst.resize((size_t)r);
    return dst;
}

// Result of LZ4_decompress_safe into a buffer of `capacity` bytes, with guard bytes behind it.
struct Decoded {
    int code;
    std::string out;
    bool guardIntact;
};

Decoded safe(const std::string& blk, size_t capacity) {
    std::string buf(capacity + 32, '\x7E');
    Decoded d;
    d.code = LZ4_decompress_safe(blk.data(), &buf[0], (int)blk.size(), (int)capacity);
    d.guardIntact = (buf.substr(capacity) == std::string(32, '\x7E'));
    if (d.code > 0) d.out = buf.substr(0, (size_t)d.code);
    return d;
}

// "abcd", a match of 12 bytes at offset 4, then the literals "vwxyz"
const char* const kPattern = "\x48" "abcd" "\x04\x00" "\x50" "vwxyz";
const size_t kPatternSize = 13;

}  // namespace

NANOLIZE_TEST(literals_only_block) {
    const Decoded d = safe(std::string("\x50" "hello", 6), 5);
    NANOLIZE_CHECK(d.code == 5);
    NANOLIZE_CHECK(d.out == "hello");
    NANOLIZE_CHECK(d.guardIntact);
    // more room than needed changes nothing
    const Decoded e = safe(std::string("\x50" "hello", 6), 64);
    NANOLIZE_CHECK(e.code == 5);
    NANOLIZE_CHECK(e.out == "hello");
}

NANOLIZE_TEST(empty_block_is_a_single_zero_token) {
    char out[8];
    const char zero = 0;
    NANOLIZE_CHECK(LZ4_decompress_safe(&zero, out, 1, 8) == 0);
    NANOLIZE_CHECK(LZ4_decompress_safe(&zero, out, 1, 0) == 0);
    // no input at all is not a block
    NANOLIZE_CHECK(LZ4_decompress_safe(&zero, out, 0, 8) < 0);
}

NANOLIZE_TEST(extended_literal_length) {
    // 15 + 3 literals
    std::string blk = bytes({0xF0, 0x03}) + std::string("abcdefghijklmnopqr");
    Decoded d = safe(blk, 18);
    NANOLIZE_CHECK(d.code == 18);
    NANOLIZE_CHECK(d.out == "abcdefghijklmnopqr");
    // 15 + 255 + 0 literals: a length byte of 255 is followed by another
    const std::string lit = noise(270, 7);
    blk = bytes({0xF0, 0xFF, 0x00}) + lit;
    d = safe(blk, 270);
    NANOLIZE_CHECK(d.code == 270);
    NANOLIZE_CHECK(d.out == lit);
    NANOLIZE_CHECK(d.guardIntact);
    // 15 + 255 + 255 + 10 literals
    const std::string lit2 = noise(535, 8);
    blk = bytes({0xF0, 0xFF, 0xFF, 0x0A}) + lit2;
    d = safe(blk, 600);
    NANOLIZE_CHECK(d.code == 535);
    NANOLIZE_CHECK(d.out == lit2);
}

NANOLIZE_TEST(match_with_token_lengths) {
    const Decoded d = safe(std::string(kPattern, kPatternSize), 21);
    NANOLIZE_CHECK(d.code == 21);
    NANOLIZE_CHECK(d.out == "abcdabcdabcdabcdvwxyz");
    NANOLIZE_CHECK(d.guardIntact);
}

NANOLIZE_TEST(match_at_offset_one_repeats_a_byte) {
    // 1 literal, match length 15 + 5 + 4 = 24 at offset 1, then 5 literals
    const std::string blk = bytes({0x1F, 'a', 0x01, 0x00, 0x05, 0x50}) + "bcdef";
    const Decoded d = safe(blk, 30);
    NANOLIZE_CHECK(d.code == 30);
    NANOLIZE_CHECK(d.out == std::string(25, 'a') + "bcdef");
    NANOLIZE_CHECK(d.guardIntact);
}

NANOLIZE_TEST(overlapping_match_repeats_a_pattern) {
    // "xyz", match of 19 + 4 = 23 bytes at offset 3 (shorter than its length), then "12345"
    const std::string blk = bytes({0x3F, 'x', 'y', 'z', 0x03, 0x00, 0x04, 0x50}) + "12345";
    const Decoded d = safe(blk, 31);
    NANOLIZE_CHECK(d.code == 31);
    NANOLIZE_CHECK(d.out == "xyzxyzxyzxyzxyzxyzxyzxyzxy" "12345");
}

NANOLIZE_TEST(extended_match_length_over_255) {
    // 2 literals, match of 15 + 255 + 1 + 4 = 275 bytes at offset 2, then 5 literals
    const std::string blk = bytes({0x2F, 'o', 'k', 0x02, 0x00, 0xFF, 0x01, 0x50}) + "ENDED";
    const Decoded d = safe(blk, 282);
    NANOLIZE_CHECK(d.code == 282);
    std::string expected;
    for (int i = 0; i < 277; i++) expected.push_back((i % 2) ? 'k' : 'o');
    expected += "ENDED";
    NANOLIZE_CHECK(d.out == expected);
    NANOLIZE_CHECK(d.guardIntact);
}

NANOLIZE_TEST(two_byte_little_endian_offset) {
    // 300 literals, then a match of 8 bytes at offset 300 = 0x012C, then 5 literals
    const std::string lit = noise(300, 9);
    const std::string blk = bytes({0xF4, 0xFF, 0x1E}) + lit + bytes({0x2C, 0x01, 0x50}) + "tail!";
    const Decoded d = safe(blk, 313);
    NANOLIZE_CHECK(d.code == 313);
    NANOLIZE_CHECK(d.out == lit + lit.substr(0, 8) + "tail!");
}

NANOLIZE_TEST(offset_before_start_of_output_is_rejected) {
    // only 4 bytes were produced when the match asks for an offset of 5, and of 65535
    Decoded d = safe(bytes({0x48, 'a', 'b', 'c', 'd', 0x05, 0x00, 0x50}) + "vwxyz", 64);
    NANOLIZE_CHECK(d.code < 0);
    NANOLIZE_CHECK(d.guardIntact);
    d = safe(bytes({0x48, 'a', 'b', 'c', 'd', 0xFF, 0xFF, 0x50}) + "vwxyz", 64);
    NANOLIZE_CHECK(d.code < 0);
    NANOLIZE_CHECK(d.guardIntact);
}

NANOLIZE_TEST(truncated_blocks_are_rejected) {
    const std::string whole(kPattern, kPatternSize);
    NANOLIZE_CHECK(safe(whole, 64).code == 21);
    for (size_t cut = 1; cut < whole.size(); cut++) {
        if (cut == 5) continue;  // token and its four literals: the input ends where a block may end
        const Decoded d = safe(whole.substr(0, cut), 64);
        NANOLIZE_CHECK(d.code < 0);
        NANOLIZE_CHECK(d.guardIntact);
    }
    // literal length announces more bytes than the input holds
    NANOLIZE_CHECK(safe(std::string("\x50" "hell", 5), 64).code < 0);
    NANOLIZE_CHECK(safe(bytes({0xF0, 0xFF}), 1024).code < 0);
    NANOLIZE_CHECK(safe(bytes({0xF0}), 1024).code < 0);
}

NANOLIZE_TEST(destination_too_small_is_rejected) {
    const std::string whole(kPattern, kPatternSize);
    for (size_t cap = 0; cap < 21; cap++) {
        const Decoded d = safe(whole, cap);
        NANOLIZE_CHECK(d.code < 0);
        NANOLIZE_CHECK(d.guardIntact);
    }
    NANOLIZE_CHECK(safe(whole, 21).code == 21);
    NANOLIZE_CHECK(safe(std::string("\x50" "hello", 6), 4).code < 0);
}

NANOLIZE_TEST(compressed_text_needs_its_full_size) {
    const std::string src = text(5000, 3);
    const std::string blk = compress(src);
    Decoded d = safe(blk, src.size());
    NANOLIZE_CHECK(d.code == 5000);
    NANOLIZE_CHECK(d.out == src);
    NANOLIZE_CHECK(d.guardIntact);
    d = safe(blk, src.size() - 1);
    NANOLIZE_CHECK(d.code < 0);
    NANOLIZE_CHECK(d.guardIntact);
    d = safe(blk, 100);
    NANOLIZE_CHECK(d.code < 0);
    NANOLIZE_CHECK(d.guardIntact);
    // a block cut short
    d = safe(blk.substr(0, blk.size() - 1), src.size());
    NANOLIZE_CHECK(d.code < 0);
    d = safe(blk.substr(0, blk.size() / 2), src.size());
    NANOLIZE_CHECK(d.code < 0);
    NANOLIZE_CHECK(d.guardIntact);
}

NANOLIZE_TEST(partial_decoding_stops_at_target) {
    const std::string src = text(5000, 4);
    const std::string blk = compress(src);
    const int targets[] = {1, 7, 100, 1234, 4999, 5000};
    for (size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); i++) {
        const int t = targets[i];
        std::string buf(5000 + 32, '\x7E');
        int const r = LZ4_decompress_safe_partial(blk.data(), &buf[0], (int)blk.size(), t, 5000);
        NANOLIZE_CHECK(r == t);
        NANOLIZE_CHECK(buf.substr(0, (size_t)t) == src.substr(0, (size_t)t));
        NANOLIZE_CHECK(buf.substr(5000) == std::string(32, '\x7E'));
    }
}

NANOLIZE_TEST(partial_decoding_writes_nothing_past_target) {
    const std::string src = text(5000, 4);
    const std::string blk = compress(src);
    std::string buf(5000, '\x7E');
    int const r = LZ4_decompress_safe_partial(blk.data(), &buf[0], (int)blk.size(), 300, 300);
    NANOLIZE_CHECK(r == 300);
    NANOLIZE_CHECK(buf.substr(0, 300) == src.substr(0, 300));
    NANOLIZE_CHECK(buf.substr(300) == std::string(4700, '\x7E'));
}

NANOLIZE_TEST(partial_decoding_gives_fewer_when_block_holds_fewer) {
    const std::string src = text(5000, 4);
    const std::string blk = compress(src);
    std::string buf(9000, '\0');
    int r = LZ4_decompress_safe_partial(blk.data(), &buf[0], (int)blk.size(), 8000, 9000);
    NANOLIZE_CHECK(r == 5000);
    NANOLIZE_CHECK(buf.substr(0, 5000) == src);
    // hand written block of 21 bytes
    char out[64];
    r = LZ4_decompress_safe_partial(kPattern, out, (int)kPatternSize, 40, 64);
    NANOLIZE_CHECK(r == 21);
    NANOLIZE_CHECK(std::string(out, 21) == "abcdabcdabcdabcdvwxyz");
    r = LZ4_decompress_safe_partial(kPattern, out, (int)kPatternSize, 10, 64);
    NANOLIZE_CHECK(r == 10);
    NANOLIZE_CHECK(std::string(out, 10) == "abcdabcdab");
}

NANOLIZE_TEST(partial_decoding_rejects_malformed_input) {
    char out[64];
    const std::string bad = bytes({0x48, 'a', 'b', 'c', 'd', 0x09, 0x00, 0x50}) + "vwxyz";
    NANOLIZE_CHECK(LZ4_decompress_safe_partial(bad.data(), out, (int)bad.size(), 20, 64) < 0);
}

NANOLIZE_TEST(match_reaches_into_dictionary) {
    const std::string dict = "0123456789";
    // 4 literals, then 8 bytes from offset 12: the first 8 bytes of the dictionary; then 5 literals
    const std::string blk = bytes({0x44, 'a', 'b', 'c', 'd', 0x0C, 0x00, 0x50}) + "vwxyz";
    char out[64];
    int r = LZ4_decompress_safe_usingDict(blk.data(), out, (int)blk.size(), 64, dict.data(), (int)dict.size());
    NANOLIZE_CHECK(r == 17);
    NANOLIZE_CHECK(std::string(out, 17) == "abcd" "23456789" "vwxyz");
    // offset 14 reaches the dictionary's first byte, offset 15 lies before it
    std::string blk14 = blk; blk14[5] = 0x0E;
    r = LZ4_decompress_safe_usingDict(blk14.data(), out, (int)blk14.size(), 64, dict.data(), (int)dict.size());
    NANOLIZE_CHECK(r == 17);
    NANOLIZE_CHECK(std::string(out, 17) == "abcd" "01234567" "vwxyz");
    std::string blk15 = blk; blk15[5] = 0x0F;
    r = LZ4_decompress_safe_usingDict(blk15.data(), out, (int)blk15.size(), 64, dict.data(), (int)dict.size());
    NANOLIZE_CHECK(r < 0);
    // without the dictionary the same block is malformed
    NANOLIZE_CHECK(LZ4_decompress_safe(blk.data(), out, (int)blk.size(), 64) < 0);
    NANOLIZE_CHECK(LZ4_decompress_safe_usingDict(blk.data(), out, (int)blk.size(), 64, NULL, 0) < 0);
    // a negative dictionary size is refused
    NANOLIZE_CHECK(LZ4_decompress_safe_usingDict(blk.data(), out, (int)blk.size(), 64, dict.data(), -1) < 0);
}

NANOLIZE_TEST(match_crosses_from_dictionary_into_output) {
    const std::string dict = "0123456789";
    // 2 literals "ab", then 12 bytes from offset 6: "6789" of the dictionary, "ab", and on into its own output
    const std::string blk = bytes({0x28, 'a', 'b', 0x06, 0x00, 0x50}) + "vwxyz";
    char out[64];
    int const r = LZ4_decompress_safe_usingDict(blk.data(), out, (int)blk.size(), 64, dict.data(), (int)dict.size());
    NANOLIZE_CHECK(r == 19);
    NANOLIZE_CHECK(std::string(out, 19) == "ab" "6789ab6789ab" "vwxyz");
}

NANOLIZE_TEST(dictionary_directly_before_output) {
    // the dictionary is the prefix of the destination buffer
    std::string buf = std::string("0123456789") + std::string(64, '\0');
    const std::string blk = bytes({0x44, 'a', 'b', 'c', 'd', 0x0C, 0x00, 0x50}) + "vwxyz";
    int const r = LZ4_decompress_safe_usingDict(blk.data(), &buf[10], (int)blk.size(), 64, buf.data(), 10);
    NANOLIZE_CHECK(r == 17);
    NANOLIZE_CHECK(buf.substr(0, 27) == "0123456789" "abcd" "23456789" "vwxyz");
}

NANOLIZE_TEST(far_offset_into_large_dictionary) {
    const std::string dict = noise(65535, 12);
    // no literal, 8 bytes from offset 65535: the first bytes of the dictionary; then 5 literals
    const std::string blk = bytes({0x04, 0xFF, 0xFF, 0x50}) + "vwxyz";
    char out[64];
    int const r = LZ4_decompress_safe_usingDict(blk.data(), out, (int)blk.size(), 64, dict.data(), (int)dict.size());
    NANOLIZE_CHECK(r == 13);
    NANOLIZE_CHECK(std::string(out, 13) == dict.substr(0, 8) + "vwxyz");
    // one byte less of dictionary and that offset is out of reach
    NANOLIZE_CHECK(LZ4_decompress_safe_usingDict(blk.data(), out, (int)blk.size(), 64, dict.data() + 1, 65534) < 0);
}

NANOLIZE_TEST(partial_decoding_with_dictionary) {
    const std::string dict = "0123456789";
    const std::string blk = bytes({0x44, 'a', 'b', 'c', 'd', 0x0C, 0x00, 0x50}) + "vwxyz";
    char out[64];
    std::memset(out, 0x7E, sizeof(out));
    int r = LZ4_decompress_safe_partial_usingDict(blk.data(), out, (int)blk.size(), 9, 64, dict.data(), (int)dict.size());
    NANOLIZE_CHECK(r == 9);
    NANOLIZE_CHECK(std::string(out, 9) == "abcd" "23456");
    r = LZ4_decompress_safe_partial_usingDict(blk.data(), out, (int)blk.size(), 50, 64, dict.data(), (int)dict.size());
    NANOLIZE_CHECK(r == 17);
    NANOLIZE_CHECK(std::string(out, 17) == "abcd" "23456789" "vwxyz");
    NANOLIZE_CHECK(LZ4_decompress_safe_partial_usingDict(blk.data(), out, (int)blk.size(), 9, 64, dict.data(), -1) < 0);
}

NANOLIZE_TEST(deprecated_fast_decoder_returns_compressed_size) {
    const std::string src = text(3000, 5);
    const std::string blk = compress(src);
    std::string out(3000, '\0');
    int r = LZ4_decompress_fast(blk.data(), &out[0], 3000);
    NANOLIZE_CHECK(r == (int)blk.size());
    NANOLIZE_CHECK(out == src);
    char small[32];
    r = LZ4_decompress_fast(kPattern, small, 21);
    NANOLIZE_CHECK(r == (int)kPatternSize);
    NANOLIZE_CHECK(std::string(small, 21) == "abcdabcdabcdabcdvwxyz");
    // with a dictionary
    const std::string dict = "0123456789";
    const std::string dblk = bytes({0x44, 'a', 'b', 'c', 'd', 0x0C, 0x00, 0x50}) + "vwxyz";
    r = LZ4_decompress_fast_usingDict(dblk.data(), small, 17, dict.data(), (int)dict.size());
    NANOLIZE_CHECK(r == (int)dblk.size());
    NANOLIZE_CHECK(std::string(small, 17) == "abcd" "23456789" "vwxyz");
}
