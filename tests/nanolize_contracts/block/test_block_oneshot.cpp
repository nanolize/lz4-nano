// One-shot block compression of lib/lz4.c, through the public header lib/lz4.h.
#define LZ4_STATIC_LINKING_ONLY
#define LZ4_DISABLE_DEPRECATE_WARNINGS
#include "nanolize.h"
#include "lz4.h"

#include <climits>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

// Deterministic pseudo random bytes: they do not compress.
std::string noise(size_t n, unsigned seed) {
    std::string s(n, '\0');
    unsigned x = seed * 2654435761u + 12345u;
    for (size_t i = 0; i < n; i++) {
        x = x * 1103515245u + 12345u;
        s[i] = (char)((x >> 16) & 0xFF);
    }
    return s;
}

// Deterministic text of a small vocabulary: it compresses well.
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

std::string compress_with(const std::string& src, int acceleration) {
    std::string dst((size_t)LZ4_compressBound((int)src.size()), '\0');
    int const r = LZ4_compress_fast(src.data(), &dst[0], (int)src.size(), (int)dst.size(), acceleration);
    if (r <= 0) throw std::string("compression failed");
    dst.resize((size_t)r);
    return dst;
}

std::string decode(const std::string& blk, size_t capacity) {
    std::string out(capacity + 1, '\0');
    int const r = LZ4_decompress_safe(blk.data(), &out[0], (int)blk.size(), (int)capacity);
    if (r < 0) throw std::string("decoding failed");
    out.resize((size_t)r);
    return out;
}

// An independent decoder of the block format, which also records what the format's end rules speak of.
struct Parsed {
    bool ok;
    std::string out;
    bool hasMatch;
    size_t lastMatchStart;
    size_t lastLiterals;
    size_t sequences;
};

Parsed parse_block(const std::string& blk) {
    Parsed p;
    p.ok = false; p.hasMatch = false; p.lastMatchStart = 0; p.lastLiterals = 0; p.sequences = 0;
    size_t ip = 0;
    const size_t n = blk.size();
    for (;;) {
        if (ip >= n) return p;
        unsigned const tok = (unsigned char)blk[ip++];
        size_t ll = tok >> 4;
        if (ll == 15) {
            unsigned b;
            do {
                if (ip >= n) return p;
                b = (unsigned char)blk[ip++];
                ll += b;
            } while (b == 255);
        }
        if (ip + ll > n) return p;
        p.out.append(blk, ip, ll);
        ip += ll;
        p.sequences++;
        if (ip == n) { p.lastLiterals = ll; p.ok = true; return p; }
        if (ip + 2 > n) return p;
        size_t const off = (size_t)(unsigned char)blk[ip] | ((size_t)(unsigned char)blk[ip + 1] << 8);
        ip += 2;
        if (off == 0 || off > p.out.size()) return p;
        size_t ml = tok & 15;
        if (ml == 15) {
            unsigned b;
            do {
                if (ip >= n) return p;
                b = (unsigned char)blk[ip++];
                ml += b;
            } while (b == 255);
        }
        ml += 4;
        p.hasMatch = true;
        p.lastMatchStart = p.out.size();
        for (size_t i = 0; i < ml; i++) p.out.push_back(p.out[p.out.size() - off]);
    }
}

}  // namespace

NANOLIZE_TEST(version_matches_header_macros) {
    NANOLIZE_CHECK(LZ4_versionNumber() == LZ4_VERSION_NUMBER);
    NANOLIZE_CHECK(LZ4_versionNumber() == LZ4_VERSION_MAJOR * 10000 + LZ4_VERSION_MINOR * 100 + LZ4_VERSION_RELEASE);
    NANOLIZE_CHECK(LZ4_versionNumber() == 11200);
    NANOLIZE_CHECK(std::string(LZ4_versionString()) == LZ4_VERSION_STRING);
    NANOLIZE_CHECK(std::string(LZ4_versionString()) == "1.12.0");
}

NANOLIZE_TEST(compress_bound_values) {
    NANOLIZE_CHECK(LZ4_compressBound(0) == 16);
    NANOLIZE_CHECK(LZ4_compressBound(1) == 17);
    NANOLIZE_CHECK(LZ4_compressBound(254) == 270);
    NANOLIZE_CHECK(LZ4_compressBound(255) == 272);
    NANOLIZE_CHECK(LZ4_compressBound(1000) == 1019);
    NANOLIZE_CHECK(LZ4_compressBound(65536) == 65536 + 257 + 16);
    NANOLIZE_CHECK(LZ4_compressBound(LZ4_MAX_INPUT_SIZE) == 0x7E000000 + 0x7E000000 / 255 + 16);
    NANOLIZE_CHECK(LZ4_compressBound(LZ4_MAX_INPUT_SIZE + 1) == 0);
    NANOLIZE_CHECK(LZ4_compressBound(INT_MAX) == 0);
    // the function and the macro of the header agree
    NANOLIZE_CHECK(LZ4_compressBound(12345) == LZ4_COMPRESSBOUND(12345));
    NANOLIZE_CHECK(LZ4_compressBound(LZ4_MAX_INPUT_SIZE + 1) == LZ4_COMPRESSBOUND(LZ4_MAX_INPUT_SIZE + 1));
}

NANOLIZE_TEST(empty_input_is_one_zero_token) {
    char dst[16];
    std::memset(dst, 0x55, sizeof(dst));
    int const r = LZ4_compress_default("", dst, 0, (int)sizeof(dst));
    NANOLIZE_CHECK(r == 1);
    NANOLIZE_CHECK(dst[0] == 0);
    char out[4];
    NANOLIZE_CHECK(LZ4_decompress_safe(dst, out, 1, (int)sizeof(out)) == 0);
    // no room at all for the single token
    NANOLIZE_CHECK(LZ4_compress_default("", dst, 0, 0) == 0);
}

NANOLIZE_TEST(inputs_below_13_bytes_are_stored_as_literals) {
    const std::string full = "abcabcabcabc";  // repetitive, yet too short for a match
    for (size_t len = 1; len <= 12; len++) {
        const std::string src = full.substr(0, len);
        char dst[64];
        int const r = LZ4_compress_default(src.data(), dst, (int)len, (int)sizeof(dst));
        NANOLIZE_CHECK(r == (int)len + 1);
        NANOLIZE_CHECK((unsigned char)dst[0] == (unsigned)(len << 4));
        NANOLIZE_CHECK(std::string(dst + 1, len) == src);
    }
}

NANOLIZE_TEST(literal_length_15_and_more_takes_length_bytes) {
    // incompressible bytes: a single sequence of literals
    {
        const std::string src = noise(15, 1);
        const std::string blk = compress_with(src, 1);
        NANOLIZE_CHECK(blk.size() == 17);
        NANOLIZE_CHECK((unsigned char)blk[0] == 0xF0);
        NANOLIZE_CHECK((unsigned char)blk[1] == 0);
        NANOLIZE_CHECK(blk.substr(2) == src);
    }
    {
        const std::string src = noise(270, 2);
        const std::string blk = compress_with(src, 1);
        NANOLIZE_CHECK(blk.size() == 273);
        NANOLIZE_CHECK((unsigned char)blk[0] == 0xF0);
        NANOLIZE_CHECK((unsigned char)blk[1] == 255);
        NANOLIZE_CHECK((unsigned char)blk[2] == 0);
        NANOLIZE_CHECK(blk.substr(3) == src);
    }
    {
        const std::string src = noise(300, 3);
        const std::string blk = compress_with(src, 1);
        NANOLIZE_CHECK(blk.size() == 303);
        NANOLIZE_CHECK((unsigned char)blk[1] == 255);
        NANOLIZE_CHECK((unsigned char)blk[2] == 30);
        NANOLIZE_CHECK(blk.substr(3) == src);
    }
}

NANOLIZE_TEST(round_trip_of_compressible_text) {
    const std::string src = text(20000, 5);
    std::string dst((size_t)LZ4_compressBound((int)src.size()), '\0');
    int const c = LZ4_compress_default(src.data(), &dst[0], (int)src.size(), (int)dst.size());
    NANOLIZE_CHECK(c > 0);
    NANOLIZE_CHECK(c < (int)src.size() / 2);
    dst.resize((size_t)c);
    std::string out(src.size(), '\0');
    int const d = LZ4_decompress_safe(dst.data(), &out[0], c, (int)out.size());
    NANOLIZE_CHECK(d == (int)src.size());
    NANOLIZE_CHECK(out == src);
}

NANOLIZE_TEST(round_trip_of_noise_stays_within_bound) {
    const size_t sizes[] = {13, 14, 64, 255, 256, 4096, 70000};
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        const std::string src = noise(sizes[i], (unsigned)(10 + i));
        std::string dst((size_t)LZ4_compressBound((int)src.size()), '\0');
        int const c = LZ4_compress_default(src.data(), &dst[0], (int)src.size(), (int)dst.size());
        NANOLIZE_CHECK(c > (int)src.size());
        NANOLIZE_CHECK(c <= LZ4_compressBound((int)src.size()));
        dst.resize((size_t)c);
        NANOLIZE_CHECK(decode(dst, src.size()) == src);
    }
}

NANOLIZE_TEST(written_blocks_follow_the_format_end_rules) {
    std::vector<std::string> inputs;
    inputs.push_back(std::string(13, 'a'));
    inputs.push_back(std::string(14, 'a'));
    inputs.push_back(std::string(64, 'z'));
    inputs.push_back(std::string(5000, 'q'));
    inputs.push_back(text(3000, 21));
    inputs.push_back(text(70000, 22));
    inputs.push_back(noise(500, 23) + noise(500, 23) + noise(500, 23));
    inputs.push_back(text(100, 24) + noise(40, 25) + text(100, 24));
    for (size_t i = 0; i < inputs.size(); i++) {
        const std::string& src = inputs[i];
        const std::string blk = compress_with(src, 1);
        NANOLIZE_CHECK(blk.size() < src.size());
        const Parsed p = parse_block(blk);
        NANOLIZE_CHECK(p.ok);
        NANOLIZE_CHECK(p.out == src);
        NANOLIZE_CHECK(p.hasMatch);
        NANOLIZE_CHECK(p.lastLiterals >= 5);
        NANOLIZE_CHECK(p.lastMatchStart + 12 <= src.size());
        NANOLIZE_CHECK(decode(blk, src.size()) == src);
    }
}

NANOLIZE_TEST(destination_too_small_returns_zero) {
    const std::string src = noise(1000, 31);
    std::string dst(2000, '\0');
    int const full = LZ4_compress_default(src.data(), &dst[0], (int)src.size(), (int)dst.size());
    NANOLIZE_CHECK(full == 1000 + 1 + 4);
    NANOLIZE_CHECK(LZ4_compress_default(src.data(), &dst[0], (int)src.size(), full) == full);
    NANOLIZE_CHECK(LZ4_compress_default(src.data(), &dst[0], (int)src.size(), full - 1) == 0);
    NANOLIZE_CHECK(LZ4_compress_default(src.data(), &dst[0], (int)src.size(), 1) == 0);
    NANOLIZE_CHECK(LZ4_compress_default(src.data(), &dst[0], (int)src.size(), 0) == 0);

    const std::string txt = text(4000, 32);
    int const c = LZ4_compress_default(txt.data(), &dst[0], (int)txt.size(), (int)dst.size());
    NANOLIZE_CHECK(c > 0);
    std::string tight((size_t)c, '\0');
    NANOLIZE_CHECK(LZ4_compress_default(txt.data(), &tight[0], (int)txt.size(), c) == c);
    NANOLIZE_CHECK(decode(tight, txt.size()) == txt);
    NANOLIZE_CHECK(LZ4_compress_default(txt.data(), &tight[0], (int)txt.size(), c - 1) == 0);
    NANOLIZE_CHECK(LZ4_compress_fast(txt.data(), &tight[0], (int)txt.size(), c - 1, 1) == 0);
}

NANOLIZE_TEST(input_above_max_input_size_returns_zero) {
    char src[32];
    char dst[64];
    std::memset(src, 'a', sizeof(src));
    NANOLIZE_CHECK(LZ4_compress_default(src, dst, LZ4_MAX_INPUT_SIZE + 1, (int)sizeof(dst)) == 0);
    NANOLIZE_CHECK(LZ4_compress_fast(src, dst, INT_MAX, (int)sizeof(dst), 1) == 0);
    std::vector<char> state((size_t)LZ4_sizeofState() + 16);
    void* const st = LZ4_initStream(&state[0], state.size());
    NANOLIZE_CHECK(st != NULL);
    NANOLIZE_CHECK(LZ4_compress_fast_extState(st, src, dst, LZ4_MAX_INPUT_SIZE + 1, (int)sizeof(dst), 1) == 0);
}

NANOLIZE_TEST(acceleration_below_one_is_the_default) {
    const std::string src = text(30000, 41) + noise(300, 42) + text(8000, 41);
    const std::string def = compress_with(src, 1);
    std::string viaDefault((size_t)LZ4_compressBound((int)src.size()), '\0');
    int const c = LZ4_compress_default(src.data(), &viaDefault[0], (int)src.size(), (int)viaDefault.size());
    NANOLIZE_CHECK(c == (int)def.size());
    viaDefault.resize((size_t)c);
    NANOLIZE_CHECK(viaDefault == def);
    NANOLIZE_CHECK(LZ4_ACCELERATION_DEFAULT == 1);
    NANOLIZE_CHECK(compress_with(src, 0) == def);
    NANOLIZE_CHECK(compress_with(src, -1) == def);
    NANOLIZE_CHECK(compress_with(src, INT_MIN) == def);
    // acceleration is not ignored: a larger factor trades ratio for speed
    const std::string fast = compress_with(src, 50);
    NANOLIZE_CHECK(fast.size() > def.size());
    NANOLIZE_CHECK(decode(fast, src.size()) == src);
}

NANOLIZE_TEST(acceleration_above_max_is_the_max) {
    NANOLIZE_CHECK(LZ4_ACCELERATION_MAX == 65537);
    const std::string src = text(30000, 43);
    const std::string def = compress_with(src, 1);
    const std::string atMax = compress_with(src, LZ4_ACCELERATION_MAX);
    NANOLIZE_CHECK(atMax.size() > def.size());
    NANOLIZE_CHECK(compress_with(src, LZ4_ACCELERATION_MAX + 1) == atMax);
    NANOLIZE_CHECK(compress_with(src, 1000000) == atMax);
    NANOLIZE_CHECK(compress_with(src, INT_MAX) == atMax);
    NANOLIZE_CHECK(decode(atMax, src.size()) == src);
    NANOLIZE_CHECK(parse_block(atMax).out == src);
}

NANOLIZE_TEST(external_state_of_sizeof_state_bytes) {
    int const stateSize = LZ4_sizeofState();
    NANOLIZE_CHECK(stateSize > 0);
    NANOLIZE_CHECK((size_t)stateSize <= sizeof(LZ4_stream_t));
    NANOLIZE_CHECK(sizeof(LZ4_stream_t) >= LZ4_STREAM_MINSIZE);
    void* const state = std::malloc((size_t)stateSize);
    NANOLIZE_CHECK(state != NULL);
    std::memset(state, 0xA5, (size_t)stateSize);  // garbage: extState initialises by itself

    const std::string src = text(10000, 51);
    std::string dst((size_t)LZ4_compressBound((int)src.size()), '\0');
    int const c1 = LZ4_compress_fast_extState(state, src.data(), &dst[0], (int)src.size(), (int)dst.size(), 1);
    NANOLIZE_CHECK(c1 > 0 && c1 < (int)src.size() / 2);
    const std::string first = dst.substr(0, (size_t)c1);
    NANOLIZE_CHECK(decode(first, src.size()) == src);

    // the same state serves again, for another input and for the same one
    const std::string other = noise(700, 52);
    int const c2 = LZ4_compress_fast_extState(state, other.data(), &dst[0], (int)other.size(), (int)dst.size(), 1);
    NANOLIZE_CHECK(c2 == 700 + 1 + 3);
    NANOLIZE_CHECK(decode(dst.substr(0, (size_t)c2), other.size()) == other);
    int const c3 = LZ4_compress_fast_extState(state, src.data(), &dst[0], (int)src.size(), (int)dst.size(), 1);
    NANOLIZE_CHECK(c3 == c1);
    NANOLIZE_CHECK(dst.substr(0, (size_t)c3) == first);

    // limited output with an external state
    NANOLIZE_CHECK(LZ4_compress_fast_extState(state, src.data(), &dst[0], (int)src.size(), c1 - 1, 1) == 0);
    NANOLIZE_CHECK(LZ4_compress_fast_extState(state, src.data(), &dst[0], (int)src.size(), c1, 1) == c1);
    std::free(state);
}

NANOLIZE_TEST(external_state_fast_reset_after_init) {
    LZ4_stream_t state;
    NANOLIZE_CHECK(LZ4_initStream(&state, sizeof(state)) != NULL);
    const std::string a = text(6000, 61);
    const std::string b = text(6000, 62);
    std::string dst((size_t)LZ4_compressBound(6000), '\0');
    for (int round = 0; round < 3; round++) {
        const std::string& src = (round == 1) ? b : a;
        int const c = LZ4_compress_fast_extState_fastReset(&state, src.data(), &dst[0], (int)src.size(), (int)dst.size(), 1);
        NANOLIZE_CHECK(c > 0 && c < 3000);
        // each call is independent of the one before: the block decodes on its own
        NANOLIZE_CHECK(decode(dst.substr(0, (size_t)c), src.size()) == src);
        NANOLIZE_CHECK(parse_block(dst.substr(0, (size_t)c)).out == src);
    }
    NANOLIZE_CHECK(LZ4_compress_fast_extState_fastReset(&state, a.data(), &dst[0], (int)a.size(), 10, 1) == 0);
}

NANOLIZE_TEST(dest_size_fills_destination_and_reports_consumed) {
    const std::string src = noise(1000, 71);
    char dst[128];
    std::memset(dst, 0, sizeof(dst));
    int consumed = (int)src.size();
    int const c = LZ4_compress_destSize(src.data(), dst, &consumed, 100);
    NANOLIZE_CHECK(c > 0 && c <= 100);
    NANOLIZE_CHECK(c >= 95);  // filled as far as it can
    NANOLIZE_CHECK(consumed > 0 && consumed < 1000);
    NANOLIZE_CHECK(consumed <= c - 1);  // noise does not shrink
    std::string out(1000, '\0');
    int const d = LZ4_decompress_safe(dst, &out[0], c, (int)out.size());
    NANOLIZE_CHECK(d == consumed);
    NANOLIZE_CHECK(out.substr(0, (size_t)d) == src.substr(0, (size_t)consumed));
}

NANOLIZE_TEST(dest_size_large_enough_consumes_everything) {
    const std::string src = text(5000, 72);
    std::string dst((size_t)LZ4_compressBound((int)src.size()), '\0');
    int consumed = (int)src.size();
    int const c = LZ4_compress_destSize(src.data(), &dst[0], &consumed, (int)dst.size());
    NANOLIZE_CHECK(consumed == 5000);
    NANOLIZE_CHECK(c > 0 && c < 2500);
    NANOLIZE_CHECK(decode(dst.substr(0, (size_t)c), src.size()) == src);

    // a destination below the bound that still holds the whole compressed text
    int consumed2 = (int)src.size();
    std::string dst2((size_t)c + 64, '\0');
    int const c2 = LZ4_compress_destSize(src.data(), &dst2[0], &consumed2, (int)dst2.size());
    NANOLIZE_CHECK(consumed2 == 5000);
    NANOLIZE_CHECK(c2 > 0 && c2 <= (int)dst2.size());
    NANOLIZE_CHECK(decode(dst2.substr(0, (size_t)c2), src.size()) == src);
}

NANOLIZE_TEST(dest_size_of_compressible_text_in_small_destinations) {
    const std::string src = text(20000, 73);
    const int targets[] = {1, 2, 13, 64, 500, 3000};
    int previous = 0;
    for (size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); i++) {
        std::string dst((size_t)targets[i], '\0');
        int consumed = (int)src.size();
        int const c = LZ4_compress_destSize(src.data(), &dst[0], &consumed, targets[i]);
        NANOLIZE_CHECK(c > 0 && c <= targets[i]);
        NANOLIZE_CHECK(consumed >= 0 && consumed <= 20000);
        NANOLIZE_CHECK(consumed >= previous);  // more room never takes less input
        previous = consumed;
        std::string out(src.size(), '\0');
        int const d = LZ4_decompress_safe(dst.data(), &out[0], c, (int)out.size());
        NANOLIZE_CHECK(d == consumed);
        NANOLIZE_CHECK(out.substr(0, (size_t)d) == src.substr(0, (size_t)consumed));
    }
    NANOLIZE_CHECK(previous > 3000);  // 3000 bytes of destination hold more than 3000 bytes of text
}

NANOLIZE_TEST(dest_size_with_external_state) {
    LZ4_stream_t state;
    std::memset(&state, 0x3C, sizeof(state));
    const std::string src = noise(2000, 74);
    char dst[256];
    int consumed = (int)src.size();
    int const c = LZ4_compress_destSize_extState(&state, src.data(), dst, &consumed, 200, 1);
    NANOLIZE_CHECK(c > 0 && c <= 200);
    NANOLIZE_CHECK(consumed > 0 && consumed < 200);
    std::string out(2000, '\0');
    int const d = LZ4_decompress_safe(dst, &out[0], c, (int)out.size());
    NANOLIZE_CHECK(d == consumed);
    NANOLIZE_CHECK(out.substr(0, (size_t)d) == src.substr(0, (size_t)consumed));
    // same answer as the plain function gives for the default acceleration
    char dst2[256];
    int consumed2 = (int)src.size();
    int const c2 = LZ4_compress_destSize(src.data(), dst2, &consumed2, 200);
    NANOLIZE_CHECK(c2 == c);
    NANOLIZE_CHECK(consumed2 == consumed);
    NANOLIZE_CHECK(std::string(dst2, (size_t)c2) == std::string(dst, (size_t)c));
}
