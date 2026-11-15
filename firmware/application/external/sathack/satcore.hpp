/*
 * satcore - SatHack framing library (B0.4 size-budget spike).
 * Plain C++ (no Mayhem headers, ADR-004): compiled both into the app and on
 * the PC for unit tests against RFCore vectors (A1.3).
 *
 * This spike measures the M0 flash cost of: CRC engine (table-less),
 * HDLC/AX.25 UI, RS(255,223) and conv r=1/2 k=7.
 *
 * Copyright (C) 2026 radon. GPL-3.0-or-later (ADR-006).
 */

#ifndef SATHACK_SATCORE_HPP
#define SATHACK_SATCORE_HPP

#include <cstdint>
#include <cstddef>

namespace satcore {

// ---------- CRC engine (table-less, parametric) ----------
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
    uint32_t reflect(uint32_t v, uint8_t width) const;
};

// Common profiles
CrcConfig crc_x25();          // CRC-16/X.25 (AX.25)
CrcConfig crc_ccitt_false();  // CRC-16/CCITT-FALSE (CCSDS FECF)
CrcConfig crc_xmodem();
CrcConfig crc_32();
CrcConfig crc_32c();

// ---------- AX.25 UI (HDLC) ----------
// Frame: flags + dest(6)+ssid + src(6)+ssid + ctrl + pid + payload + FCS + flag
// Bit stuffing and NRZ-I happen in the modulator path, not here.
size_t ax25_ui_encode(
    const char dst[6], uint8_t dst_ssid,
    const char src[6], uint8_t src_ssid,
    const uint8_t* payload, size_t payload_len,
    uint8_t* out, size_t out_cap);

// ---------- Reed-Solomon RS(255,223), CCSDS dual basis ----------
// Table-less encoder: LFSR with the CCSDS field generator (0x187) and
// prime alpha = 0x02 in GF(256). One block per call.
size_t rs223_encode(const uint8_t* msg223, uint8_t* out255);

// ---------- Convolutional r=1/2, k=7 (CCSDS, G2 inverted) ----------
// Polynomials G1=0x4D (171o), G2=0x6D (133o), G2 inverted per CCSDS.
size_t conv12_k7_encode(const uint8_t* bits, size_t nbits, uint8_t* out_bits);

}  // namespace satcore

#endif  // SATHACK_SATCORE_HPP
