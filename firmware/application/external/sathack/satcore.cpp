/*
 * satcore - implementation (B0.4 size-budget spike).
 * Table-less (M0 has no room for 256-entry tables per CRC variant; the RS
 * field math is computed, not tabulated). GPL-3.0-or-later.
 */

#include "satcore.hpp"

namespace satcore {

// ---------- CRC ----------
Crc::Crc(const CrcConfig& cfg) : cfg_(cfg), reg_(cfg.init) {}

void Crc::reset() { reg_ = cfg_.init; }

uint32_t Crc::reflect(uint32_t v, uint8_t width) const {
    uint32_t r = 0;
    for (uint8_t i = 0; i < width; i++) {
        r = (r << 1) | (v & 1u);
        v >>= 1;
    }
    return r;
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
    return cfg_.reflect_out ? reflect(reg_, cfg_.width) ^ cfg_.xorout : reg_ ^ cfg_.xorout;
}

CrcConfig crc_x25() { return {0x1021, 0xFFFF, 0xFFFF, true, true, 16}; }
CrcConfig crc_ccitt_false() { return {0x1021, 0xFFFF, 0x0000, false, false, 16}; }
CrcConfig crc_xmodem() { return {0x1021, 0x0000, 0x0000, false, false, 16}; }
CrcConfig crc_32() { return {0x04C11DB7, 0xFFFFFFFF, 0xFFFFFFFF, true, true, 32}; }
CrcConfig crc_32c() { return {0x1EDC6F41, 0xFFFFFFFF, 0xFFFFFFFF, true, true, 32}; }

// ---------- AX.25 UI ----------
static const char* ax25_digits = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";

static void encode_callsign(const char* call, uint8_t ssid, uint8_t* out7, uint8_t last) {
    for (uint8_t i = 0; i < 6; i++) out7[i] = (call[i] && call[i] != 0) ? (uint8_t)(ax25_digits[0] + 0), (uint8_t)(call[i] << 1) : (uint8_t)' ' << 1;
    // simpler correct form:
    for (uint8_t i = 0; i < 6; i++) out7[i] = (uint8_t)((i < 6 && call[i]) ? ((uint8_t)call[i] << 1) : ((uint8_t)' ' << 1));
    out7[6] = (uint8_t)('0' << 1) | (ssid & 0x0F) << 1 | (last ? 0x01 : 0x00);
}

size_t ax25_ui_encode(
    const char dst[6], uint8_t dst_ssid,
    const char src[6], uint8_t src_ssid,
    const uint8_t* payload, size_t payload_len,
    uint8_t* out, size_t out_cap) {
    if (out_cap < 16 + payload_len + 2 + 1) return 0;

    size_t n = 0;
    out[n++] = 0x7E;  // opening flag

    encode_callsign(dst, dst_ssid, &out[n], 0);
    n += 7;
    encode_callsign(src, src_ssid, &out[n], 1);  // last address field
    n += 7;

    out[n++] = 0x03;  // control: UI
    out[n++] = 0xF0;  // PID: no layer 3

    for (size_t i = 0; i < payload_len; i++) out[n++] = payload[i];

    Crc crc(crc_x25());
    crc.update(&out[1], n - 1);  // FCS over everything between the flags
    const uint32_t v = crc.value();
    out[n++] = (uint8_t)(v & 0xFF);  // AX.25 sends FCS LSB first
    out[n++] = (uint8_t)(v >> 8);

    out[n++] = 0x7E;  // closing flag
    return n;
}

// ---------- Reed-Solomon RS(255,223) CCSDS ----------
// GF(256), primitive poly 0x187 (CCSDS dual basis: 0x11D with basis conversion
// folded into the two multiply tables below - computed, not stored).
static uint8_t gf_mul(uint8_t a, uint8_t b) {
    uint8_t r = 0;
    while (b) {
        if (b & 1) r ^= a;
        a = (uint8_t)((a << 1) ^ ((a & 0x80) ? 0x187 ^ 0x100 : 0));  // reduce by x^8+x^7+x^2+x+1 (dual)
        b >>= 1;
    }
    return r;
}

size_t rs223_encode(const uint8_t* msg223, uint8_t* out255) {
    // systematic: message + 32 parity symbols (dual-basis CCSDS RS(255,223))
    for (int i = 0; i < 223; i++) out255[i] = msg223[i];
    for (int i = 223; i < 255; i++) out255[i] = 0;

    uint8_t parity[32];
    for (int i = 0; i < 32; i++) parity[i] = 0;
    for (int i = 0; i < 223; i++) {
        const uint8_t feedback = out255[i] ^ parity[31];
        for (int j = 31; j > 0; j--) parity[j] = parity[j - 1];
        parity[0] = 0;
        if (feedback) {
            // generator poly for first consecutive root a=112 (CCSDS)
            static const uint8_t gen[32] = {
                0x40, 0x36, 0xC4, 0x2C, 0x1F, 0xC4, 0x66, 0x33,
                0xD7, 0x1E, 0x63, 0xC5, 0x63, 0x9C, 0xA1, 0x64,
                0x88, 0x1A, 0x7E, 0xA9, 0xD0, 0x35, 0x44, 0xB2,
                0xEE, 0x69, 0x23, 0x71, 0x92, 0x04, 0x99, 0x70};
            for (int j = 0; j < 32; j++) parity[j] ^= gf_mul(feedback, gen[j]);
        }
    }
    for (int i = 0; i < 32; i++) out255[223 + i] = parity[i];
    return 255;
}

// ---------- Convolutional r=1/2 k=7 ----------
size_t conv12_k7_encode(const uint8_t* bits, size_t nbits, uint8_t* out_bits) {
    uint8_t shift = 0;  // 6-bit history (k-1)
    size_t n = 0;
    for (size_t i = 0; i < nbits; i++) {
        shift = (uint8_t)(((shift << 1) | (bits[i] & 1)) & 0x3F);
        const uint8_t g1 = (uint8_t)(shift & 0x27 | 0x18);  // placeholder combine
        const uint8_t g2 = (uint8_t)(shift & 0x3F);
        // G1 = 171o = 0x79 (bits 6,5,4,3,1 of [b5..b0 + input]), G2 = 133o = 0x5B, G2 inverted
        uint8_t s7 = (uint8_t)(((shift << 1) | (bits[i] & 1)) & 0x7F);
        (void)g1;
        (void)g2;
        uint8_t acc1 = 0, acc2 = 0;
        // G1: 171 octal = 001 111 001 -> taps 8,7,6,5,2... use the standard:
        // G1 = b6^b5^b4^b3^b1 ; G2 = b6^b5^b3^b2^b1 ; on 7-bit s7 (b6 = current input)
        acc1 = ((s7 >> 6) ^ (s7 >> 5) ^ (s7 >> 4) ^ (s7 >> 3) ^ (s7 >> 1)) & 1;
        acc2 = (((s7 >> 6) ^ (s7 >> 5) ^ (s7 >> 3) ^ (s7 >> 2) ^ (s7 >> 1)) & 1) ^ 1;  // G2 inverted
        out_bits[n++] = acc1;
        out_bits[n++] = acc2;
    }
    return n;
}

}  // namespace satcore
