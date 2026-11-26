/*
 * satcore - see satcore.hpp.
 *
 * Flash is the scarce thing here (32k for the whole app), so CRC and the
 * GF(256) multiply are done bit by bit instead of with tables. Keep string
 * literals and malloc out of this file.
 *
 * Copyright (C) 2026 radon
 * GPL-3.0-or-later
 */

#include "satcore.hpp"

namespace ui::external_app::satmodul::satcore {

// CRC
static uint32_t reflect(uint32_t v, uint8_t width) {
    uint32_t r = 0;
    for (uint8_t i = 0; i < width; i++) {
        r = (r << 1) | (v & 1u);
        v >>= 1;
    }
    return r;
}

Crc::Crc(const CrcConfig& cfg)
    : cfg_(cfg), reg_(cfg.init) {}

void Crc::reset() {
    reg_ = cfg_.init;
}

void Crc::update(const uint8_t* data, size_t len) {
    const uint8_t width = cfg_.width;
    const uint32_t mask = (width == 32) ? 0xFFFFFFFFu : ((1u << width) - 1);
    const uint32_t top_bit = 1u << (width - 1);

    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];
        if (cfg_.reflect_in) b = (uint8_t)reflect(b, 8);
        reg_ ^= (uint32_t)b << (width - 8);
        for (uint8_t bit = 0; bit < 8; bit++) {
            if (reg_ & top_bit)
                reg_ = ((reg_ << 1) ^ cfg_.poly) & mask;
            else
                reg_ = (reg_ << 1) & mask;
        }
    }
}

uint32_t Crc::value() const {
    const uint32_t v = cfg_.reflect_out ? reflect(reg_, cfg_.width) : reg_;
    return v ^ cfg_.xorout;
}

CrcConfig crc_x25() {
    return {0x1021, 0xFFFF, 0xFFFF, true, true, 16};
}
CrcConfig crc_ccitt_false() {
    return {0x1021, 0xFFFF, 0x0000, false, false, 16};
}
CrcConfig crc_xmodem() {
    return {0x1021, 0x0000, 0x0000, false, false, 16};
}
CrcConfig crc_32() {
    return {0x04C11DB7, 0xFFFFFFFF, 0xFFFFFFFF, true, true, 32};
}
CrcConfig crc_32c() {
    return {0x1EDC6F41, 0xFFFFFFFF, 0xFFFFFFFF, true, true, 32};
}

// AX.25 UI
static void encode_callsign(const char* call, uint8_t ssid, uint8_t* out7, bool last) {
    bool ended = false;
    for (uint8_t i = 0; i < 6; i++) {
        char c = ' ';
        if (!ended) {
            if (call[i] == 0)
                ended = true;
            else
                c = call[i];
        }
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        out7[i] = (uint8_t)((uint8_t)c << 1);
    }
    // 011SSSSx - the two reserved bits are sent as 1, x marks the last address
    out7[6] = (uint8_t)(0x60 | ((ssid & 0x0F) << 1) | (last ? 0x01 : 0x00));
}

size_t ax25_ui_frame(
    const char* dst,
    uint8_t dst_ssid,
    const char* src,
    uint8_t src_ssid,
    const uint8_t* payload,
    size_t payload_len,
    uint8_t* out,
    size_t out_cap) {
    if (out_cap < ax25_ui_overhead + payload_len) return 0;

    size_t n = 0;
    encode_callsign(dst, dst_ssid, &out[n], false);
    n += 7;
    encode_callsign(src, src_ssid, &out[n], true);  // last address field
    n += 7;

    out[n++] = 0x03;  // control: UI
    out[n++] = 0xF0;  // PID: no layer 3

    for (size_t i = 0; i < payload_len; i++) out[n++] = payload[i];

    Crc crc(crc_x25());
    crc.update(out, n);
    const uint32_t v = crc.value();
    out[n++] = (uint8_t)(v & 0xFF);  // AX.25 sends the FCS low byte first
    out[n++] = (uint8_t)(v >> 8);
    return n;
}

// HDLC bit stream
namespace {
struct BitSink {
    uint8_t* out;
    size_t cap_bits;
    size_t n;
    uint32_t lfsr;
    uint8_t level;
    bool nrzi;
    bool g3ruh;
    bool overflow;

    void put(uint8_t bit) {
        if (nrzi) {
            if (!bit) level ^= 1;
            bit = level;
        }
        if (g3ruh) {
            bit = (uint8_t)((bit ^ (lfsr >> 16) ^ (lfsr >> 11)) & 1);
            lfsr = (lfsr << 1) | bit;
        }
        if (n >= cap_bits) {
            overflow = true;
            return;
        }
        const uint8_t mask = (uint8_t)(0x80 >> (n & 7));
        if (bit)
            out[n >> 3] |= mask;
        else
            out[n >> 3] &= (uint8_t)~mask;
        n++;
    }

    void put_flags(uint16_t count) {
        for (uint16_t f = 0; f < count; f++)
            for (uint8_t i = 0; i < 8; i++) put((0x7E >> i) & 1);
    }
};
}  // namespace

size_t hdlc_encode(
    const uint8_t* frame,
    size_t frame_len,
    const HdlcConfig& cfg,
    uint8_t* out,
    size_t out_cap_bytes) {
    BitSink sink{out, out_cap_bytes * 8, 0, 0, 0, cfg.nrzi, cfg.g3ruh, false};

    sink.put_flags(cfg.pre_flags);

    uint8_t ones = 0;
    for (size_t i = 0; i < frame_len; i++) {
        for (uint8_t b = 0; b < 8; b++) {
            const uint8_t bit = (frame[i] >> b) & 1;  // LSB first
            sink.put(bit);
            if (bit) {
                if (++ones == 5) {
                    sink.put(0);  // stuffed bit
                    ones = 0;
                }
            } else {
                ones = 0;
            }
        }
    }

    sink.put_flags(cfg.post_flags);
    return sink.overflow ? 0 : sink.n;
}

// Morse
// Codes are a leading 1 followed by the elements (0 dit, 1 dah), so the
// length comes for free: E = 0b10, A = 0b101, zero = 0b111111.
static uint8_t morse_code(char c) {
    static const uint8_t letters[26] = {
        5, 24, 26, 12, 2, 18, 14, 16, 4, 23, 13, 20, 7,
        6, 15, 22, 29, 10, 8, 3, 9, 17, 11, 25, 27, 28};
    static const uint8_t digits[10] = {63, 47, 39, 35, 33, 32, 48, 56, 60, 62};

    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return letters[c - 'A'];
    if (c >= '0' && c <= '9') return digits[c - '0'];
    switch (c) {
        case '/':
            return 50;
        case '-':
            return 97;
        case '.':
            return 85;
        case ',':
            return 115;
        case '?':
            return 76;
        case '=':
            return 49;
        default:
            return 0;
    }
}

size_t morse_encode(const char* text, size_t text_len, uint8_t* out, size_t out_cap_bytes) {
    BitSink sink{out, out_cap_bytes * 8, 0, 0, 0, false, false, false};
    uint8_t gap = 0;  // units of silence owed before the next letter

    for (size_t i = 0; i < text_len; i++) {
        const uint8_t code = morse_code(text[i]);
        if (code == 0) {
            if (sink.n) gap = 7;
            continue;
        }
        for (; gap; gap--) sink.put(0);

        int8_t top = 7;
        while (!(code & (1u << top))) top--;
        for (int8_t b = (int8_t)(top - 1); b >= 0; b--) {
            const uint8_t units = (code & (1u << b)) ? 3 : 1;
            for (uint8_t u = 0; u < units; u++) sink.put(1);
            if (b) sink.put(0);
        }
        gap = 3;
    }

    // always end key-up; keep the word gap if the text ended with a space
    if (sink.n)
        for (uint8_t u = (gap == 7) ? 7 : 1; u; u--) sink.put(0);
    return sink.overflow ? 0 : sink.n;
}

// Reed-Solomon RS(255,223) CCSDS
static uint8_t gf_mul(uint8_t a, uint8_t b) {
    uint8_t r = 0;
    while (b) {
        if (b & 1) r ^= a;
        a = (uint8_t)((a << 1) ^ ((a & 0x80) ? 0x87 : 0));  // x^8 = x^7+x^2+x+1
        b >>= 1;
    }
    return r;
}

// The basis change is a GF(2)-linear map, so 8 row masks do the job of the
// usual 256-byte lookup table.
static uint8_t gf_map(uint8_t v, const uint8_t* rows) {
    uint8_t r = 0;
    for (uint8_t k = 0; k < 8; k++)
        if (v & (1u << k)) r ^= rows[k];
    return r;
}

size_t rs223_encode(const uint8_t* msg223, uint8_t* out255, bool dual_basis) {
    // generator polynomial, x^0 .. x^31 (x^32 is 1). It reads the same both
    // ways, which is a handy check when retyping it.
    static const uint8_t gen[32] = {
        0x01, 0x5B, 0x7F, 0x56, 0x10, 0x1E, 0x0D, 0xEB,
        0x61, 0xA5, 0x08, 0x2A, 0x36, 0x56, 0xAB, 0x20,
        0x71, 0x20, 0xAB, 0x56, 0x36, 0x2A, 0x08, 0xA5,
        0x61, 0xEB, 0x0D, 0x1E, 0x10, 0x56, 0x7F, 0x5B};
    // rows of the Tal matrix and of its inverse
    static const uint8_t to_dual[8] = {0x7B, 0xAF, 0x99, 0xFA, 0x86, 0xEC, 0xEF, 0x8D};
    static const uint8_t from_dual[8] = {0xCC, 0xAC, 0x79, 0xF0, 0xFD, 0x2E, 0x42, 0xC5};

    uint8_t rem[32];  // rem[31] goes out first
    for (int i = 0; i < 32; i++) rem[i] = 0;

    for (int i = 0; i < 223; i++) {
        const uint8_t d = dual_basis ? gf_map(msg223[i], from_dual) : msg223[i];
        const uint8_t feedback = d ^ rem[31];
        for (int j = 31; j > 0; j--) rem[j] = rem[j - 1] ^ gf_mul(feedback, gen[j]);
        rem[0] = gf_mul(feedback, gen[0]);
        out255[i] = msg223[i];
    }
    for (int i = 0; i < 32; i++) {
        const uint8_t p = rem[31 - i];
        out255[223 + i] = dual_basis ? gf_map(p, to_dual) : p;
    }
    return 255;
}

// Convolutional r=1/2 k=7
static uint8_t parity7(uint8_t v) {
    v ^= v >> 4;
    v ^= v >> 2;
    v ^= v >> 1;
    return v & 1;
}

size_t conv12_k7_encode(const uint8_t* bits, size_t nbits, uint8_t* out_bits, bool invert_g2) {
    uint8_t history = 0;  // last 6 inputs, newest in bit 5
    size_t n = 0;
    for (size_t i = 0; i < nbits; i++) {
        const uint8_t reg = (uint8_t)(((bits[i] & 1) << 6) | history);  // bit 6 = input
        out_bits[n++] = parity7(reg & 0x79);                            // 171 octal
        out_bits[n++] = parity7(reg & 0x5B) ^ (invert_g2 ? 1 : 0);      // 133 octal
        history = reg >> 1;
    }
    return n;
}

}  // namespace ui::external_app::satmodul::satcore
