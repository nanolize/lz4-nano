// Streaming compression and decompression with dictionaries of lib/lz4.c, through the public header lib/lz4.h.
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

// One block of a stream, compressed with room for the worst case.
std::string next_block(LZ4_stream_t* stream, const char* src, int srcSize) {
    std::string dst((size_t)LZ4_compressBound(srcSize), '\0');
    int const r = LZ4_compress_fast_continue(stream, src, &dst[0], srcSize, (int)dst.size(), 1);
    if (r <= 0) throw std::string("stream compression failed");
    dst.resize((size_t)r);
    return dst;
}

}  // namespace

NANOLIZE_TEST(init_stream_rejects_unusable_buffers) {
    LZ4_stream_t body;
    NANOLIZE_CHECK(LZ4_initStream(NULL, sizeof(body)) == NULL);
    NANOLIZE_CHECK(LZ4_initStream(&body, sizeof(body) - 1) == NULL);
    NANOLIZE_CHECK(LZ4_initStream(&body, 0) == NULL);
    // a buffer large enough, at an odd address
    std::vector<LZ4_stream_t> two(2);
    char* const odd = (char*)&two[0] + 1;
    NANOLIZE_CHECK(LZ4_initStream(odd, sizeof(LZ4_stream_t)) == NULL);
    // suitable size and alignment
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    const std::string src = noise(200, 1) + noise(200, 1);
    const std::string blk = next_block(s, src.data(), (int)src.size());
    NANOLIZE_CHECK(blk.size() < 300);
    std::string out(400, '\0');
    NANOLIZE_CHECK(LZ4_decompress_safe(blk.data(), &out[0], (int)blk.size(), 400) == 400);
    NANOLIZE_CHECK(out == src);
}

NANOLIZE_TEST(create_and_free_stream) {
    LZ4_stream_t* const s = LZ4_createStream();
    NANOLIZE_CHECK(s != NULL);
    const std::string src = noise(100, 2) + noise(100, 2);
    const std::string blk = next_block(s, src.data(), (int)src.size());
    std::string out(200, '\0');
    NANOLIZE_CHECK(LZ4_decompress_safe(blk.data(), &out[0], (int)blk.size(), 200) == 200);
    NANOLIZE_CHECK(out == src);
    NANOLIZE_CHECK(LZ4_freeStream(s) == 0);
    NANOLIZE_CHECK(LZ4_freeStream(NULL) == 0);
    LZ4_streamDecode_t* const d = LZ4_createStreamDecode();
    NANOLIZE_CHECK(d != NULL);
    NANOLIZE_CHECK(LZ4_setStreamDecode(d, NULL, 0) == 1);
    NANOLIZE_CHECK(LZ4_decompress_safe_continue(d, blk.data(), &out[0], (int)blk.size(), 200) == 200);
    NANOLIZE_CHECK(out == src);
    NANOLIZE_CHECK(LZ4_freeStreamDecode(d) == 0);
    NANOLIZE_CHECK(LZ4_freeStreamDecode(NULL) == 0);
}

NANOLIZE_TEST(later_blocks_refer_to_earlier_ones) {
    // three blocks of the same noise, next to each other in one buffer
    const std::string unit = noise(1000, 3);
    const std::string src = unit + unit + unit;
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    const std::string b1 = next_block(s, src.data(), 1000);
    const std::string b2 = next_block(s, src.data() + 1000, 1000);
    const std::string b3 = next_block(s, src.data() + 2000, 1000);
    NANOLIZE_CHECK(b1.size() == 1005);  // noise: literals only
    NANOLIZE_CHECK(b2.size() < 40);     // a copy of the block before
    NANOLIZE_CHECK(b3.size() < 40);

    std::string out(3000, '\0');
    LZ4_streamDecode_t dbody;
    NANOLIZE_CHECK(LZ4_setStreamDecode(&dbody, NULL, 0) == 1);
    NANOLIZE_CHECK(LZ4_decompress_safe_continue(&dbody, b1.data(), &out[0], (int)b1.size(), 1000) == 1000);
    NANOLIZE_CHECK(LZ4_decompress_safe_continue(&dbody, b2.data(), &out[1000], (int)b2.size(), 1000) == 1000);
    NANOLIZE_CHECK(LZ4_decompress_safe_continue(&dbody, b3.data(), &out[2000], (int)b3.size(), 1000) == 1000);
    NANOLIZE_CHECK(out == src);

    // the second block alone is no block of its own: its matches lie before its start
    std::string alone(1000, '\0');
    NANOLIZE_CHECK(LZ4_decompress_safe(b2.data(), &alone[0], (int)b2.size(), 1000) < 0);
    // after a reset of the decoder it is refused as well
    NANOLIZE_CHECK(LZ4_setStreamDecode(&dbody, NULL, 0) == 1);
    NANOLIZE_CHECK(LZ4_decompress_safe_continue(&dbody, b2.data(), &alone[0], (int)b2.size(), 1000) < 0);
    // the first 1000 decoded bytes as dictionary make it decodable anywhere
    NANOLIZE_CHECK(LZ4_decompress_safe_usingDict(b2.data(), &alone[0], (int)b2.size(), 1000, out.data(), 1000) == 1000);
    NANOLIZE_CHECK(alone == unit);
}

NANOLIZE_TEST(reset_fast_forgets_the_history) {
    const std::string unit = noise(1000, 4);
    const std::string src = unit + unit;
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    const std::string b1 = next_block(s, src.data(), 1000);
    NANOLIZE_CHECK(b1.size() == 1005);
    LZ4_resetStream_fast(s);
    const std::string b2 = next_block(s, src.data() + 1000, 1000);
    NANOLIZE_CHECK(b2.size() == 1005);
    std::string out(1000, '\0');
    NANOLIZE_CHECK(LZ4_decompress_safe(b2.data(), &out[0], (int)b2.size(), 1000) == 1000);
    NANOLIZE_CHECK(out == unit);
    // without a reset the next block uses the one before
    const std::string b3 = next_block(s, src.data(), 1000);
    NANOLIZE_CHECK(b3.size() < 40);
    // the deprecated full reset forgets as well
    LZ4_resetStream(s);
    const std::string b4 = next_block(s, src.data() + 1000, 1000);
    NANOLIZE_CHECK(b4.size() == 1005);
}

NANOLIZE_TEST(stream_block_too_large_for_destination_returns_zero) {
    const std::string src = noise(1000, 5);
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    char dst[1100];
    NANOLIZE_CHECK(LZ4_compress_fast_continue(s, src.data(), dst, 1000, 1004, 1) == 0);
    // after an error the stream is reset before it is used again
    NANOLIZE_CHECK(LZ4_initStream(&body, sizeof(body)) != NULL);
    NANOLIZE_CHECK(LZ4_compress_fast_continue(s, src.data(), dst, 1000, 1005, 1) == 1005);
}

NANOLIZE_TEST(load_dict_returns_loaded_size) {
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    const std::string big = noise(70000, 6);
    NANOLIZE_CHECK(LZ4_loadDict(s, big.data(), 100) == 100);
    NANOLIZE_CHECK(LZ4_loadDict(s, big.data(), 65535) == 65535);
    NANOLIZE_CHECK(LZ4_loadDict(s, big.data(), 65536) == 65536);
    NANOLIZE_CHECK(LZ4_loadDict(s, big.data(), 65537) == 65536);
    NANOLIZE_CHECK(LZ4_loadDict(s, big.data(), 70000) == 65536);
    NANOLIZE_CHECK(LZ4_loadDict(s, big.data(), 0) == 0);
    NANOLIZE_CHECK(LZ4_loadDictSlow(s, big.data(), 100) == 100);
    NANOLIZE_CHECK(LZ4_loadDictSlow(s, big.data(), 70000) == 65536);
    NANOLIZE_CHECK(LZ4_loadDictSlow(s, big.data(), 0) == 0);
}

NANOLIZE_TEST(only_last_64k_of_dictionary_are_used) {
    const std::string dict = noise(70000, 7);
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    // the tail of the dictionary is found again
    NANOLIZE_CHECK(LZ4_loadDict(s, dict.data(), 70000) == 65536);
    const std::string tail = dict.substr(69000, 1000);
    const std::string bTail = next_block(s, tail.data(), 1000);
    NANOLIZE_CHECK(bTail.size() < 40);
    std::string out(1000, '\0');
    // decoding needs no more than the last 64 KB
    NANOLIZE_CHECK(LZ4_decompress_safe_usingDict(bTail.data(), &out[0], (int)bTail.size(), 1000,
                                                 dict.data() + 70000 - 65536, 65536) == 1000);
    NANOLIZE_CHECK(out == tail);
    // the head, more than 64 KB before the end, was not loaded
    NANOLIZE_CHECK(LZ4_loadDict(s, dict.data(), 70000) == 65536);
    const std::string head = dict.substr(0, 1000);
    const std::string bHead = next_block(s, head.data(), 1000);
    NANOLIZE_CHECK(bHead.size() == 1005);
}

NANOLIZE_TEST(dictionary_round_trip_fast_and_slow) {
    const std::string dict = noise(4000, 8);
    const std::string src = dict.substr(500, 700) + noise(100, 9) + dict.substr(3000, 900);
    for (int slow = 0; slow < 2; slow++) {
        LZ4_stream_t body;
        LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
        NANOLIZE_CHECK(s != NULL);
        int const loaded = slow ? LZ4_loadDictSlow(s, dict.data(), 4000) : LZ4_loadDict(s, dict.data(), 4000);
        NANOLIZE_CHECK(loaded == 4000);
        const std::string blk = next_block(s, src.data(), (int)src.size());
        NANOLIZE_CHECK(blk.size() < 200);
        std::string out(src.size(), '\0');
        NANOLIZE_CHECK(LZ4_decompress_safe_usingDict(blk.data(), &out[0], (int)blk.size(), (int)out.size(),
                                                     dict.data(), 4000) == (int)src.size());
        NANOLIZE_CHECK(out == src);
        // streaming decoder with the dictionary set
        LZ4_streamDecode_t d;
        NANOLIZE_CHECK(LZ4_setStreamDecode(&d, dict.data(), 4000) == 1);
        std::string out2(src.size(), '\0');
        NANOLIZE_CHECK(LZ4_decompress_safe_continue(&d, blk.data(), &out2[0], (int)blk.size(), (int)out2.size()) == (int)src.size());
        NANOLIZE_CHECK(out2 == src);
        // without the dictionary the block is refused
        NANOLIZE_CHECK(LZ4_decompress_safe(blk.data(), &out[0], (int)blk.size(), (int)out.size()) < 0);
    }
}

NANOLIZE_TEST(load_dict_forgets_previous_data) {
    const std::string unit = noise(1000, 10);
    const std::string dict = noise(500, 11);
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    NANOLIZE_CHECK(next_block(s, unit.data(), 1000).size() == 1005);
    NANOLIZE_CHECK(LZ4_loadDict(s, dict.data(), 500) == 500);
    // the block compressed before the load is no history any more
    const std::string copy = unit;
    const std::string blk = next_block(s, copy.data(), 1000);
    NANOLIZE_CHECK(blk.size() == 1005);
}

NANOLIZE_TEST(save_dict_moves_the_history) {
    std::string src = noise(1000, 12);
    const std::string original = src;
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    const std::string b1 = next_block(s, src.data(), 1000);
    NANOLIZE_CHECK(b1.size() == 1005);
    std::string safe(65536, '\0');
    NANOLIZE_CHECK(LZ4_saveDict(s, &safe[0], 65536) == 1000);
    NANOLIZE_CHECK(safe.substr(0, 1000) == original);
    // the source may now change: the stream reads its history from the safe buffer
    std::memset(&src[0], 0, src.size());
    const std::string again = original;
    const std::string b2 = next_block(s, again.data(), 1000);
    NANOLIZE_CHECK(b2.size() < 40);
    std::string out(1000, '\0');
    NANOLIZE_CHECK(LZ4_decompress_safe_usingDict(b2.data(), &out[0], (int)b2.size(), 1000, safe.data(), 1000) == 1000);
    NANOLIZE_CHECK(out == original);
}

NANOLIZE_TEST(save_dict_keeps_at_most_what_is_asked) {
    const std::string src = noise(1000, 13);
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    // nothing compressed yet: nothing to save
    char small[128];
    NANOLIZE_CHECK(LZ4_saveDict(s, small, 100) == 0);
    NANOLIZE_CHECK(next_block(s, src.data(), 1000).size() == 1005);
    std::memset(small, 0x7E, sizeof(small));
    NANOLIZE_CHECK(LZ4_saveDict(s, small, 100) == 100);
    NANOLIZE_CHECK(std::string(small, 100) == src.substr(900));  // the last bytes
    NANOLIZE_CHECK(std::string(small + 100, 28) == std::string(28, '\x7E'));
    // what was saved is all that is left: a second save cannot give more
    char more[1024];
    NANOLIZE_CHECK(LZ4_saveDict(s, more, 1000) == 100);
    NANOLIZE_CHECK(std::string(more, 100) == src.substr(900));
    NANOLIZE_CHECK(LZ4_saveDict(s, more, 0) == 0);
}

NANOLIZE_TEST(save_dict_caps_at_64k) {
    const std::string src = noise(70000, 14);
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    NANOLIZE_CHECK(next_block(s, src.data(), 70000).size() > 70000);
    std::string safe(80000, '\x7E');
    NANOLIZE_CHECK(LZ4_saveDict(s, &safe[0], 80000) == 65536);
    NANOLIZE_CHECK(safe.substr(0, 65536) == src.substr(70000 - 65536));
    NANOLIZE_CHECK(safe.substr(65536) == std::string(80000 - 65536, '\x7E'));
}

NANOLIZE_TEST(attached_dictionary_is_used_without_loading) {
    const std::string dict = noise(3000, 15);
    LZ4_stream_t dictBody;
    LZ4_stream_t* const ds = LZ4_initStream(&dictBody, sizeof(dictBody));
    NANOLIZE_CHECK(ds != NULL);
    NANOLIZE_CHECK(LZ4_loadDict(ds, dict.data(), 3000) == 3000);

    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    const std::string src = dict.substr(1000, 1500);
    // the same dictionary stream serves several sessions
    for (int session = 0; session < 3; session++) {
        LZ4_resetStream_fast(s);
        LZ4_attach_dictionary(s, ds);
        const std::string blk = next_block(s, src.data(), (int)src.size());
        NANOLIZE_CHECK(blk.size() < 60);
        std::string out(src.size(), '\0');
        NANOLIZE_CHECK(LZ4_decompress_safe_usingDict(blk.data(), &out[0], (int)blk.size(), (int)out.size(),
                                                     dict.data(), 3000) == (int)src.size());
        NANOLIZE_CHECK(out == src);
    }
    // attaching NULL removes the dictionary
    LZ4_resetStream_fast(s);
    LZ4_attach_dictionary(s, ds);
    LZ4_attach_dictionary(s, NULL);
    const std::string plain = next_block(s, src.data(), (int)src.size());
    NANOLIZE_CHECK(plain.size() > src.size());
    std::string out(src.size(), '\0');
    NANOLIZE_CHECK(LZ4_decompress_safe(plain.data(), &out[0], (int)plain.size(), (int)out.size()) == (int)src.size());
    NANOLIZE_CHECK(out == src);
}

NANOLIZE_TEST(set_stream_decode_return_values) {
    LZ4_streamDecode_t d;
    const std::string dict = "0123456789";
    NANOLIZE_CHECK(LZ4_setStreamDecode(&d, NULL, 0) == 1);
    NANOLIZE_CHECK(LZ4_setStreamDecode(&d, dict.data(), 10) == 1);
    NANOLIZE_CHECK(LZ4_setStreamDecode(&d, dict.data(), 0) == 1);
    NANOLIZE_CHECK(LZ4_setStreamDecode(&d, dict.data(), -1) == 0);
    // a hand written block that copies from the dictionary
    NANOLIZE_CHECK(LZ4_setStreamDecode(&d, dict.data(), 10) == 1);
    const std::string blk = std::string("\x44" "abcd" "\x0C\x00" "\x50" "vwxyz", 13);
    char out[64];
    NANOLIZE_CHECK(LZ4_decompress_safe_continue(&d, blk.data(), out, 13, 64) == 17);
    NANOLIZE_CHECK(std::string(out, 17) == "abcd" "23456789" "vwxyz");
    // the next block, decoded right behind, reaches the block before it and the dictionary:
    // offset 17 is the start of the first block, offset 27 the start of the dictionary
    const std::string blk2 = std::string("\x04" "\x11\x00" "\x04" "\x23\x00" "\x50" "VWXYZ", 12);
    NANOLIZE_CHECK(LZ4_decompress_safe_continue(&d, blk2.data(), out + 17, 12, 47) == 21);
    NANOLIZE_CHECK(std::string(out + 17, 21) == "abcd2345" "01234567" "VWXYZ");
    // malformed input is reported by the streaming decoder too
    NANOLIZE_CHECK(LZ4_setStreamDecode(&d, NULL, 0) == 1);
    NANOLIZE_CHECK(LZ4_decompress_safe_continue(&d, blk.data(), out, 13, 64) < 0);
}

NANOLIZE_TEST(decoder_ring_buffer_size_values) {
    NANOLIZE_CHECK(LZ4_decoderRingBufferSize(1024) == 65536 + 64 + 1024);
    NANOLIZE_CHECK(LZ4_decoderRingBufferSize(1024) == LZ4_DECODER_RING_BUFFER_SIZE(1024));
    NANOLIZE_CHECK(LZ4_decoderRingBufferSize(65536) == 131136);
    NANOLIZE_CHECK(LZ4_decoderRingBufferSize(17) == 65536 + 64 + 17);
    NANOLIZE_CHECK(LZ4_decoderRingBufferSize(16) == 65536 + 64 + 16);
    // block sizes below 16 count as 16
    NANOLIZE_CHECK(LZ4_decoderRingBufferSize(15) == 65536 + 64 + 16);
    NANOLIZE_CHECK(LZ4_decoderRingBufferSize(0) == 65536 + 64 + 16);
    NANOLIZE_CHECK(LZ4_decoderRingBufferSize(-1) == 0);
    NANOLIZE_CHECK(LZ4_decoderRingBufferSize(LZ4_MAX_INPUT_SIZE) == 65536 + 64 + LZ4_MAX_INPUT_SIZE);
    NANOLIZE_CHECK(LZ4_decoderRingBufferSize(LZ4_MAX_INPUT_SIZE + 1) == 0);
}

NANOLIZE_TEST(decoding_into_a_ring_buffer_of_the_minimum_size) {
    // a pattern of 60000 bytes of noise repeated: matches lie 60000 bytes back
    const std::string period = noise(60000, 16);
    std::string src;
    while (src.size() < 300000) src += period;
    src.resize(300000);
    const int blockSize = 4096;
    const int ringSize = LZ4_decoderRingBufferSize(blockSize);
    NANOLIZE_CHECK(ringSize == 69696);
    std::vector<char> ring((size_t)ringSize);

    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    LZ4_streamDecode_t d;
    NANOLIZE_CHECK(LZ4_setStreamDecode(&d, NULL, 0) == 1);

    int ringPos = 0;
    int wraps = 0;
    size_t compressedTotal = 0;
    for (size_t pos = 0; pos < src.size(); pos += (size_t)blockSize) {
        int const n = (int)((src.size() - pos < (size_t)blockSize) ? src.size() - pos : (size_t)blockSize);
        const std::string blk = next_block(s, src.data() + pos, n);
        compressedTotal += blk.size();
        if (ringSize - ringPos < blockSize) { ringPos = 0; wraps++; }
        int const r = LZ4_decompress_safe_continue(&d, blk.data(), &ring[(size_t)ringPos], (int)blk.size(), blockSize);
        NANOLIZE_CHECK(r == n);
        NANOLIZE_CHECK(std::memcmp(&ring[(size_t)ringPos], src.data() + pos, (size_t)n) == 0);
        ringPos += r;
    }
    NANOLIZE_CHECK(wraps >= 3);
    // later periods are found in the history
    NANOLIZE_CHECK(compressedTotal < src.size() / 2);
}

NANOLIZE_TEST(double_buffer_on_both_sides) {
    // each block lies in one of two separate buffers, on the encoding and on the decoding side
    const std::string unit = noise(1024, 17);
    char encBuf[2][1100];  // separated by more than a byte
    char decBuf[2][1100];
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    LZ4_streamDecode_t d;
    NANOLIZE_CHECK(LZ4_setStreamDecode(&d, NULL, 0) == 1);
    for (int i = 0; i < 8; i++) {
        char* const in = encBuf[i % 2];
        // each block: the block before it, rotated by 100 bytes
        for (int k = 0; k < 1024; k++) in[k] = unit[(size_t)((k + 100 * i) % 1024)];
        const std::string expected(in, 1024);
        const std::string blk = next_block(s, in, 1024);
        if (i == 0) { NANOLIZE_CHECK(blk.size() == 1024 + 1 + 4); }
        NANOLIZE_CHECK((int)blk.size() <= LZ4_compressBound(1024));
        char* const out = decBuf[i % 2];
        NANOLIZE_CHECK(LZ4_decompress_safe_continue(&d, blk.data(), out, (int)blk.size(), 1024) == 1024);
        NANOLIZE_CHECK(std::string(out, 1024) == expected);
    }
}

NANOLIZE_TEST(deprecated_fast_continue_follows_the_stream) {
    const std::string unit = noise(500, 18);
    const std::string src = unit + unit;
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    NANOLIZE_CHECK(s != NULL);
    const std::string b1 = next_block(s, src.data(), 500);
    const std::string b2 = next_block(s, src.data() + 500, 500);
    NANOLIZE_CHECK(b2.size() < 40);
    LZ4_streamDecode_t d;
    NANOLIZE_CHECK(LZ4_setStreamDecode(&d, NULL, 0) == 1);
    std::string out(1000, '\0');
    NANOLIZE_CHECK(LZ4_decompress_fast_continue(&d, b1.data(), &out[0], 500) == (int)b1.size());
    NANOLIZE_CHECK(LZ4_decompress_fast_continue(&d, b2.data(), &out[500], 500) == (int)b2.size());
    NANOLIZE_CHECK(out == src);
}
