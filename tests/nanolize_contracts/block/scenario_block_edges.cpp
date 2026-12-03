// What lib/lz4.c shows for edge inputs of the block functions, through the public header lib/lz4.h.
#define LZ4_STATIC_LINKING_ONLY
#define LZ4_DISABLE_DEPRECATE_WARNINGS
#include "nanolize.h"
#include "lz4.h"

#include <cstring>
#include <string>

namespace {

std::string hex(const char* p, int n) {
    static const char digits[] = "0123456789abcdef";
    std::string s;
    for (int i = 0; i < n; i++) {
        unsigned const c = (unsigned char)p[i];
        s.push_back(digits[c >> 4]);
        s.push_back(digits[c & 15]);
    }
    return s;
}

// result code of LZ4_decompress_safe and the decoded bytes
std::string show_decode(const std::string& blk, int capacity) {
    char out[512];
    std::memset(out, '.', sizeof(out));
    int const r = LZ4_decompress_safe(blk.data(), out, (int)blk.size(), capacity);
    return "code=" + std::to_string(r) + " out=" + (r > 0 ? hex(out, r) : std::string());
}

}  // namespace

NANOLIZE_SCENARIO(decode_match_with_offset_zero) {
    return show_decode(std::string("\x48" "abcd" "\x00\x00" "\x50" "vwxyz", 13), 64);
}

NANOLIZE_SCENARIO(decode_block_ending_after_literals_of_a_match_token) {
    return show_decode(std::string("\x48" "abcd", 5), 64);
}

NANOLIZE_SCENARIO(decode_match_ending_the_block_without_last_literals) {
    return show_decode(std::string("\x48" "abcd" "\x04\x00", 7), 64);
}

NANOLIZE_SCENARIO(decode_last_literals_shorter_than_five) {
    return show_decode(std::string("\x48" "abcd" "\x04\x00" "\x20" "yz", 10), 64);
}

NANOLIZE_SCENARIO(decode_exact_capacity_of_hand_written_block) {
    return show_decode(std::string("\x48" "abcd" "\x04\x00" "\x50" "vwxyz", 13), 21);
}

NANOLIZE_SCENARIO(decode_negative_capacity) {
    char out[8];
    const std::string blk("\x50" "hello", 6);
    return "code=" + std::to_string(LZ4_decompress_safe(blk.data(), out, 6, -1));
}

NANOLIZE_SCENARIO(decode_negative_compressed_size) {
    char out[8];
    const std::string blk("\x50" "hello", 6);
    return "code=" + std::to_string(LZ4_decompress_safe(blk.data(), out, -1, 8));
}

NANOLIZE_SCENARIO(decode_zero_token_into_zero_capacity) {
    char out[8];
    const char zero = 0;
    return "code=" + std::to_string(LZ4_decompress_safe(&zero, out, 1, 0));
}

NANOLIZE_SCENARIO(decode_non_empty_block_into_zero_capacity) {
    char out[8];
    const std::string blk("\x50" "hello", 6);
    return "code=" + std::to_string(LZ4_decompress_safe(blk.data(), out, 6, 0));
}

NANOLIZE_SCENARIO(partial_decode_with_target_zero) {
    char out[64];
    const std::string blk("\x48" "abcd" "\x04\x00" "\x50" "vwxyz", 13);
    return "code=" + std::to_string(LZ4_decompress_safe_partial(blk.data(), out, 13, 0, 64));
}

NANOLIZE_SCENARIO(partial_decode_target_inside_each_part) {
    const std::string blk("\x48" "abcd" "\x04\x00" "\x50" "vwxyz", 13);
    std::string shown;
    const int targets[] = {1, 4, 5, 16, 17, 21, 22};
    for (int i = 0; i < 7; i++) {
        char out[64];
        int const r = LZ4_decompress_safe_partial(blk.data(), out, 13, targets[i], 64);
        shown += std::to_string(targets[i]) + ":" + std::to_string(r) + ":" + (r > 0 ? std::string(out, (size_t)r) : std::string()) + "\n";
    }
    return shown;
}

NANOLIZE_SCENARIO(compress_negative_source_size) {
    char dst[64];
    return "code=" + std::to_string(LZ4_compress_default("abc", dst, -1, 64));
}

NANOLIZE_SCENARIO(compress_empty_input_with_null_source) {
    char dst[4] = {1, 1, 1, 1};
    int const r = LZ4_compress_default(NULL, dst, 0, 4);
    return "code=" + std::to_string(r) + " out=" + hex(dst, r > 0 ? r : 0);
}

NANOLIZE_SCENARIO(compress_small_inputs_into_exactly_fitting_destination) {
    std::string shown;
    const std::string src = "abcdefghijkl";
    for (int len = 1; len <= 12; len++) {
        char dst[64];
        int const fit = LZ4_compress_default(src.data(), dst, len, len + 1);
        int const tight = LZ4_compress_default(src.data(), dst, len, len);
        shown += std::to_string(len) + ":" + std::to_string(fit) + ":" + std::to_string(tight) + "\n";
    }
    return shown;
}

NANOLIZE_SCENARIO(compress_bound_of_negative_size) {
    return std::to_string(LZ4_compressBound(-1)) + " " + std::to_string(LZ4_compressBound(-2000000000));
}

NANOLIZE_SCENARIO(dest_size_target_one_and_zero_source) {
    std::string shown;
    char dst[16];
    std::memset(dst, 0x11, sizeof(dst));
    int consumed = 12;
    int r = LZ4_compress_destSize("abcdefghijkl", dst, &consumed, 1);
    shown += "target1: code=" + std::to_string(r) + " consumed=" + std::to_string(consumed) + " out=" + hex(dst, r > 0 ? r : 0) + "\n";
    consumed = 0;
    r = LZ4_compress_destSize("", dst, &consumed, 8);
    shown += "empty: code=" + std::to_string(r) + " consumed=" + std::to_string(consumed) + " out=" + hex(dst, r > 0 ? r : 0) + "\n";
    return shown;
}

NANOLIZE_SCENARIO(load_dict_shorter_than_four_bytes) {
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    if (s == NULL) return "init failed";
    return std::to_string(LZ4_loadDict(s, "abc", 3)) + " " + std::to_string(LZ4_loadDictSlow(s, "abc", 3)) + " " +
           std::to_string(LZ4_loadDict(s, NULL, 0));
}

NANOLIZE_SCENARIO(save_dict_negative_size_then_compress) {
    LZ4_stream_t body;
    LZ4_stream_t* const s = LZ4_initStream(&body, sizeof(body));
    if (s == NULL) return "init failed";
    const std::string src = "0123456789abcdefghijklmnopqrstuvwxyz0123456789";
    char dst[128];
    char safe[64];
    int const c1 = LZ4_compress_fast_continue(s, src.data(), dst, (int)src.size(), 128, 1);
    int const saved = LZ4_saveDict(s, safe, -5);
    int const c2 = LZ4_compress_fast_continue(s, src.data(), dst, (int)src.size(), 128, 1);
    char out[64];
    int const d = LZ4_decompress_safe(dst, out, c2, 64);
    return "first=" + std::to_string(c1 > 0) + " saved=" + std::to_string(saved) + " second_decodes_alone=" +
           std::to_string(d) + ":" + (d > 0 ? std::string(out, (size_t)d) : std::string());
}

NANOLIZE_SCENARIO(set_stream_decode_twice_then_decode) {
    LZ4_streamDecode_t d;
    const std::string dictA = "AAAAAAAAAA";
    const std::string dictB = "0123456789";
    const std::string blk("\x44" "abcd" "\x0C\x00" "\x50" "vwxyz", 13);
    char out[64];
    std::string shown;
    shown += std::to_string(LZ4_setStreamDecode(&d, dictA.data(), 10));
    shown += std::to_string(LZ4_setStreamDecode(&d, dictB.data(), 10)) + " ";
    int r = LZ4_decompress_safe_continue(&d, blk.data(), out, 13, 64);
    shown += std::to_string(r) + ":" + (r > 0 ? std::string(out, (size_t)r) : std::string()) + " ";
    shown += std::to_string(LZ4_setStreamDecode(&d, dictA.data(), 10)) + " ";
    r = LZ4_decompress_safe_continue(&d, blk.data(), out, 13, 64);
    shown += std::to_string(r) + ":" + (r > 0 ? std::string(out, (size_t)r) : std::string());
    return shown;
}

NANOLIZE_SCENARIO(decompress_incomplete_of_whole_and_cut_block) {
    const std::string blk("\x48" "abcd" "\x04\x00" "\x50" "vwxyz", 13);
    std::string shown;
    for (int avail = 0; avail <= 13; avail++) {
        char out[64];
        int srcSize = avail;
        int const r = LZ4_decompress_incomplete(blk.data(), out, &srcSize, 64, NULL, 0);
        shown += std::to_string(avail) + ": code=" + std::to_string(r) + " consumed=" + std::to_string(srcSize) + " out=" +
                 (r > 0 ? std::string(out, (size_t)r) : std::string()) + "\n";
    }
    return shown;
}

NANOLIZE_SCENARIO(decompress_incomplete_invalid_parameters) {
    const std::string blk("\x48" "abcd" "\x04\x00" "\x50" "vwxyz", 13);
    char out[64];
    int negative = -1;
    int whole = 13;
    int zero = 13;
    std::string shown;
    shown += std::to_string(LZ4_decompress_incomplete(blk.data(), out, NULL, 64, NULL, 0)) + " ";
    shown += std::to_string(LZ4_decompress_incomplete(blk.data(), out, &negative, 64, NULL, 0)) + " ";
    shown += std::to_string(LZ4_decompress_incomplete(blk.data(), out, &whole, 64, NULL, -1)) + " ";
    shown += std::to_string(LZ4_decompress_incomplete(blk.data(), out, &zero, 0, NULL, 0)) + ":" + std::to_string(zero);
    return shown;
}

NANOLIZE_SCENARIO(using_dict_with_negative_dict_size) {
    const std::string blk("\x50" "hello", 6);
    char out[16];
    return std::to_string(LZ4_decompress_safe_usingDict(blk.data(), out, 6, 16, "x", -1)) + " " +
           std::to_string(LZ4_decompress_safe_partial_usingDict(blk.data(), out, 6, 3, 16, "x", -1)) + " " +
           std::to_string(LZ4_decompress_fast_usingDict(blk.data(), out, 5, "x", -1));
}

NANOLIZE_SCENARIO(sizes_and_version) {
    return std::to_string(LZ4_versionNumber()) + " " + LZ4_versionString() + " " +
           std::to_string(LZ4_decoderRingBufferSize(1)) + " " + std::to_string(LZ4_DECOMPRESS_INPLACE_MARGIN(1000)) + " " +
           std::to_string(LZ4_COMPRESS_INPLACE_MARGIN);
}
