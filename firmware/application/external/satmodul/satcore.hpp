/*
 * satcore - framing, line coding and FEC for SatModul.
 *
 * No Mayhem includes in here, so the same file builds on a PC for the tests
 * (satcore_host_test.py).
 *
 * The long namespace is not a mistake. external.ld only puts a symbol in the
 * app's region if its mangled name has "ui", "external_app" and the app name
 * in it; with a plain `satcore` namespace everything lands in the base
 * firmware instead.
 *
 * Copyright (C) 2026 radon
 * GPL-3.0-or-later
 */

#ifndef SATMODUL_SATCORE_HPP
#define SATMODUL_SATCORE_HPP

#include <cstdint>
#include <cstddef>

namespace ui::external_app::satmodul::satcore {

// Bitwise CRC, any 8/16/32-bit polynomial. Slow but tiny; we only run it over
// a frame or two.
struct CrcConfig {
    uint32_t poly;
    uint32_t init;
    uint32_t xorout;
    bool reflect_in;
    bool reflect_out;
    uint8_t width;  // 8, 16 or 32
};

class Crc {
   public:
    explicit Crc(const CrcConfig& cfg);
    void reset();
    void update(const uint8_t* data, size_t len);
    uint32_t value() const;

   private:
    CrcConfig cfg_;
    uint32_t reg_;
};

CrcConfig crc_x25();          // CRC-16/X.25 (AX.25)
CrcConfig crc_ccitt_false();  // CRC-16/CCITT-FALSE (CCSDS FECF)
CrcConfig crc_xmodem();
CrcConfig crc_32();
CrcConfig crc_32c();

// AX.25 UI frame
// dest(7) src(7) ctrl pid payload FCS(2). Flags and bit stuffing are added
// later by hdlc_encode(). Callsigns are C strings, cut or padded to 6 chars.
// Returns the frame length, 0 if it does not fit.
constexpr size_t ax25_ui_overhead = 18;

size_t ax25_ui_frame(
    const char* dst,
    uint8_t dst_ssid,
    const char* src,
    uint8_t src_ssid,
    const uint8_t* payload,
    size_t payload_len,
    uint8_t* out,
    size_t out_cap);

// HDLC bit stream
// Flags, stuffed frame (LSB first), flags. Then NRZ-I (a 0 toggles the line)
// and, for 9600 Bd style links, the G3RUH scrambler x^17 + x^12 + 1.
// Bits come out packed MSB first, which is how the baseband reads them.
struct HdlcConfig {
    uint16_t pre_flags;
    uint16_t post_flags;
    bool nrzi;
    bool g3ruh;
};

// Returns the bit count, 0 if it does not fit.
size_t hdlc_encode(
    const uint8_t* frame,
    size_t frame_len,
    const HdlcConfig& cfg,
    uint8_t* out,
    size_t out_cap_bytes);

// Morse (CW ID)
// One bit per Morse unit, 1 = key down. Usual timing: dah = 3 units, 3 units
// between letters, 7 between words. Knows A-Z, 0-9 and / - . , ? =
// Everything else is treated as a space. Returns the unit count, 0 if it
// does not fit.
size_t morse_encode(const char* text, size_t text_len, uint8_t* out, size_t out_cap_bytes);

// Reed-Solomon RS(255,223), CCSDS
// CCSDS 131.0-B code: field 0x187, roots alpha^(11j) for j = 112..143.
// dual_basis selects Berlekamp's representation, which is what flies.
// Encodes one 223-byte block into 255 bytes.
size_t rs223_encode(const uint8_t* msg223, uint8_t* out255, bool dual_basis);

// Convolutional r=1/2, k=7 (CCSDS)
// G1 = 171, G2 = 133 (octal), G1 first. CCSDS inverts G2. One bit per byte
// in and out, encoder starts from all zeros. Returns 2 * nbits.
size_t conv12_k7_encode(const uint8_t* bits, size_t nbits, uint8_t* out_bits, bool invert_g2);

}  // namespace ui::external_app::satmodul::satcore

#endif  // SATMODUL_SATCORE_HPP
