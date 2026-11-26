/*
 * Host test for satcore. Not part of the firmware build.
 * Run: python3 satcore_host_test.py
 *
 * The checks do not reuse satcore code for the reference side: the RS check
 * evaluates the codeword at the generator roots with its own GF math, the
 * HDLC check decodes the bit stream with its own receiver.
 *
 * Copyright (C) 2026 radon. GPL-3.0-or-later.
 */

#include "satcore.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace ui::external_app::satmodul;

static int fails = 0;
static int total = 0;
static void check(const char* name, bool ok) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    total++;
    if (!ok) fails++;
}

// ---- reference GF(256), poly 0x187 ----
static uint8_t rmul(uint8_t a, uint8_t b) {
    unsigned r = 0, aa = a;
    for (int i = 0; i < 8; i++) {
        if (b & (1 << i)) r ^= aa << i;
    }
    for (int i = 15; i >= 8; i--)
        if (r & (1u << i)) r ^= 0x187u << (i - 8);
    return (uint8_t)r;
}
static uint8_t rpow(uint8_t a, int n) {
    uint8_t r = 1;
    while (n--) r = rmul(r, a);
    return r;
}
static int rs_bad_syndromes(const uint8_t* cw) {
    int bad = 0;
    for (int j = 112; j <= 143; j++) {
        const uint8_t root = rpow(2, (11 * j) % 255);
        uint8_t s = 0;
        for (int i = 0; i < 255; i++) s = rmul(s, root) ^ cw[i];  // cw[0] = highest order
        bad += s != 0;
    }
    return bad;
}
// reference dual-basis tables (CCSDS 131.0-B, built from the Tal matrix)
static uint8_t taltab[256], tal1tab[256];
static void build_tal() {
    static const uint8_t tal[8] = {0x8d, 0xef, 0xec, 0x86, 0xfa, 0x99, 0xaf, 0x7b};
    for (int i = 0; i < 256; i++) {
        uint8_t v = 0;
        for (int k = 0; k < 8; k++)
            if (i & (1 << k)) v ^= tal[7 - k];
        taltab[i] = v;
        tal1tab[v] = (uint8_t)i;
    }
}

// ---- reference HDLC receiver ----
struct RxResult {
    bool found;
    std::vector<uint8_t> frame;
};
static RxResult hdlc_receive(const uint8_t* packed, size_t nbits, bool nrzi, bool g3ruh) {
    std::vector<uint8_t> bits;
    uint32_t lfsr = 0;
    uint8_t prev = 0;
    for (size_t i = 0; i < nbits; i++) {
        uint8_t b = (packed[i >> 3] >> (7 - (i & 7))) & 1;
        if (g3ruh) {
            const uint8_t d = (b ^ (lfsr >> 16) ^ (lfsr >> 11)) & 1;
            lfsr = (lfsr << 1) | b;
            b = d;
        }
        if (nrzi) {
            const uint8_t d = (b == prev) ? 1 : 0;
            prev = b;
            b = d;
        }
        bits.push_back(b);
    }
    // find flags, collect the bits between the last opening and first closing flag
    RxResult res{false, {}};
    std::vector<uint8_t> cur;
    uint8_t sr = 0;
    bool in_frame = false;
    int ones = 0;
    for (size_t i = 0; i < bits.size(); i++) {
        sr = (uint8_t)((sr >> 1) | (bits[i] << 7));
        if (sr == 0x7E) {
            if (in_frame && cur.size() >= 7 + 16 * 8) {
                cur.resize(cur.size() - 7);  // drop the flag bits already taken
                if (cur.size() % 8 == 0) {
                    res.found = true;
                    for (size_t k = 0; k < cur.size(); k += 8) {
                        uint8_t v = 0;
                        for (int b = 0; b < 8; b++) v |= cur[k + b] << b;
                        res.frame.push_back(v);
                    }
                    return res;
                }
            }
            in_frame = true;
            cur.clear();
            ones = 0;
            continue;
        }
        if (!in_frame) continue;
        if (ones == 5) {
            ones = bits[i] ? 6 : 0;
            if (!bits[i]) continue;  // stuffed zero
        } else {
            ones = bits[i] ? ones + 1 : 0;
        }
        cur.push_back(bits[i]);
    }
    return res;
}

static void test_hdlc(const char* name, bool nrzi, bool g3ruh) {
    // payload with long runs of ones: forces bit stuffing
    uint8_t payload[40];
    for (int i = 0; i < 40; i++) payload[i] = (i % 3 == 0) ? 0xFF : (uint8_t)(i * 37);
    uint8_t frame[80];
    const size_t flen = satcore::ax25_ui_frame("CQ", 0, "n0call", 7, payload, 40, frame, sizeof(frame));
    uint8_t stream[512];
    memset(stream, 0xA5, sizeof(stream));
    const satcore::HdlcConfig cfg{20, 3, nrzi, g3ruh};
    const size_t nbits = satcore::hdlc_encode(frame, flen, cfg, stream, sizeof(stream));

    char label[96];
    snprintf(label, sizeof(label), "hdlc %s: bits produced", name);
    check(label, nbits > (20 + 3 + flen) * 8);

    const RxResult rx = hdlc_receive(stream, nbits, nrzi, g3ruh);
    snprintf(label, sizeof(label), "hdlc %s: receiver finds the frame", name);
    check(label, rx.found && rx.frame.size() == flen);
    snprintf(label, sizeof(label), "hdlc %s: frame bytes match", name);
    check(label, rx.found && rx.frame.size() == flen && memcmp(rx.frame.data(), frame, flen) == 0);
    if (rx.found && rx.frame.size() >= 2) {
        satcore::Crc c(satcore::crc_x25());
        c.update(rx.frame.data(), rx.frame.size() - 2);
        const uint32_t v = c.value();
        snprintf(label, sizeof(label), "hdlc %s: received FCS is correct", name);
        check(label, rx.frame[rx.frame.size() - 2] == (v & 0xFF) && rx.frame[rx.frame.size() - 1] == (v >> 8));
    }
}

int main() {
    build_tal();

    // --- CRC check values (reveng catalogue, input "123456789") ---
    const uint8_t* digits = (const uint8_t*)"123456789";
    {
        satcore::Crc c(satcore::crc_x25());
        c.update(digits, 9);
        check("crc_x25 = 0x906E", c.value() == 0x906E);
    }
    {
        satcore::Crc c(satcore::crc_ccitt_false());
        c.update(digits, 9);
        check("crc_ccitt_false = 0x29B1", c.value() == 0x29B1);
    }
    {
        satcore::Crc c(satcore::crc_xmodem());
        c.update(digits, 9);
        check("crc_xmodem = 0x31C3", c.value() == 0x31C3);
    }
    {
        satcore::Crc c(satcore::crc_32());
        c.update(digits, 9);
        check("crc_32 = 0xCBF43926", c.value() == 0xCBF43926u);
    }
    {
        satcore::Crc c(satcore::crc_32c());
        c.update(digits, 9);
        check("crc_32c = 0xE3069283", c.value() == 0xE3069283u);
    }

    // --- AX.25 UI frame ---
    {
        uint8_t guarded[64];
        memset(guarded, 0xAA, sizeof(guarded));
        const char* text = "hello";
        const size_t n = satcore::ax25_ui_frame("CQ", 0, "N0CALL", 5, (const uint8_t*)text, 5, guarded, 23);
        check("ax25 length = 18 + payload", n == 23);
        check("ax25 writes nothing after out_cap", guarded[23] == 0xAA);
        check("ax25 refuses a buffer 1 byte too small",
              satcore::ax25_ui_frame("CQ", 0, "N0CALL", 5, (const uint8_t*)text, 5, guarded, 22) == 0);
        check("ax25 dst callsign shifted + space padded",
              guarded[0] == ('C' << 1) && guarded[1] == ('Q' << 1) && guarded[2] == (' ' << 1) && guarded[5] == (' ' << 1));
        check("ax25 dst ssid byte, extension bit clear", guarded[6] == 0x60);
        check("ax25 src ssid byte, extension bit set", guarded[13] == (0x60 | (5 << 1) | 1));
        check("ax25 control UI + PID F0", guarded[14] == 0x03 && guarded[15] == 0xF0);
        // residue: CRC-16/X.25 register over frame + FCS gives the magic value 0x0F47
        satcore::Crc c(satcore::crc_x25());
        c.update(guarded, n);
        check("ax25 FCS residue = 0x0F47", c.value() == 0x0F47);
    }

    // --- HDLC bit stream, decoded by the reference receiver ---
    test_hdlc("plain", false, false);
    test_hdlc("nrzi", true, false);
    test_hdlc("nrzi+g3ruh", true, true);
    {
        uint8_t frame[30] = {0};
        uint8_t small[8];
        const satcore::HdlcConfig cfg{4, 1, true, false};
        check("hdlc refuses a buffer that is too small", satcore::hdlc_encode(frame, 30, cfg, small, sizeof(small)) == 0);
        uint8_t one[3];
        const satcore::HdlcConfig only_flag{1, 0, false, false};
        const uint8_t none = 0;
        check("hdlc flag = 01111110, MSB-first packing",
              satcore::hdlc_encode(&none, 0, only_flag, one, sizeof(one)) == 8 && one[0] == 0x7E);
    }

    // --- Morse ---
    {
        auto as_string = [](const uint8_t* packed, size_t n) {
            std::string r;
            for (size_t i = 0; i < n; i++) r += ((packed[i >> 3] >> (7 - (i & 7))) & 1) ? '1' : '0';
            return r;
        };
        uint8_t m[64];
        size_t n = satcore::morse_encode("sos", 3, m, sizeof(m));
        check("morse SOS", as_string(m, n) == "10101" "000" "11101110111" "000" "10101" "0");
        n = satcore::morse_encode("PARIS ", 6, m, sizeof(m));
        check("morse 'PARIS ' is the standard 50 units", n == 50);
        n = satcore::morse_encode("E E", 3, m, sizeof(m));
        check("morse word gap is 7 units", as_string(m, n) == "1" "0000000" "1" "0");
        n = satcore::morse_encode("  #A", 4, m, sizeof(m));
        check("morse skips leading junk", as_string(m, n) == "10111" "0");
        n = satcore::morse_encode("N0CALL/P", 8, m, sizeof(m));
        check("morse callsign with digit and slash",
              as_string(m, n) == "11101" "000" "1110111011101110111" "000" "11101011101" "000" "10111" "000"
                                 "101110101" "000" "101110101" "000" "1110101011101" "000" "10111011101" "0");
        check("morse empty text gives no bits", satcore::morse_encode("", 0, m, sizeof(m)) == 0);
        uint8_t tiny[2];
        check("morse refuses a buffer that is too small", satcore::morse_encode("OOOO", 4, tiny, sizeof(tiny)) == 0);
    }

    // --- conv r=1/2 k=7: impulse response = the generator polynomials ---
    {
        const uint8_t in[7] = {1, 0, 0, 0, 0, 0, 0};
        const int g1[7] = {1, 1, 1, 1, 0, 0, 1};  // 171 octal
        const int g2[7] = {1, 0, 1, 1, 0, 1, 1};  // 133 octal
        uint8_t out[14];
        bool ok = satcore::conv12_k7_encode(in, 7, out, false) == 14;
        for (int i = 0; i < 7; i++) ok = ok && out[2 * i] == g1[i] && out[2 * i + 1] == g2[i];
        check("conv impulse response = 171/133 octal", ok);
        ok = satcore::conv12_k7_encode(in, 7, out, true) == 14;
        for (int i = 0; i < 7; i++) ok = ok && out[2 * i] == g1[i] && out[2 * i + 1] == (g2[i] ^ 1);
        check("conv G2 inverted (CCSDS)", ok);
        // linearity: random input = XOR of shifted impulse responses
        uint8_t rnd[64], enc[128];
        srand(7);
        for (int i = 0; i < 64; i++) rnd[i] = rand() & 1;
        satcore::conv12_k7_encode(rnd, 64, enc, false);
        ok = true;
        for (int t = 0; t < 64; t++) {
            int a = 0, b = 0;
            for (int d = 0; d < 7 && d <= t; d++) {
                a ^= rnd[t - d] & g1[d];
                b ^= rnd[t - d] & g2[d];
            }
            ok = ok && enc[2 * t] == a && enc[2 * t + 1] == b;
        }
        check("conv random input matches the reference convolution", ok);
    }

    // --- RS(255,223) ---
    {
        uint8_t msg[223], cw[255];
        srand(1);
        for (int i = 0; i < 223; i++) msg[i] = (uint8_t)rand();
        check("rs length 255", satcore::rs223_encode(msg, cw, false) == 255);
        check("rs systematic", memcmp(msg, cw, 223) == 0);
        check("rs conventional: all 32 syndromes are 0", rs_bad_syndromes(cw) == 0);
        cw[100] ^= 0x10;
        check("rs conventional: a corrupted symbol gives non-zero syndromes", rs_bad_syndromes(cw) != 0);

        satcore::rs223_encode(msg, cw, true);
        check("rs dual basis: systematic", memcmp(msg, cw, 223) == 0);
        uint8_t conv[255];
        for (int i = 0; i < 255; i++) conv[i] = tal1tab[cw[i]];
        check("rs dual basis: all 32 syndromes are 0 after Tal^-1", rs_bad_syndromes(conv) == 0);

        uint8_t zero[223] = {0};
        satcore::rs223_encode(zero, cw, true);
        bool all_zero = true;
        for (int i = 0; i < 255; i++) all_zero = all_zero && cw[i] == 0;
        check("rs zero message gives zero parity", all_zero);
    }

    printf("\n%d/%d PASS\n", total - fails, total);
    return fails ? 1 : 0;
}
