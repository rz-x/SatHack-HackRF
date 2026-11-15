#!/usr/bin/env python3
"""Host-side functional test for satcore (B0.4): CRC + AX.25 + conv + RS
against known vectors. RFCore A1.3 golden vectors replace these in A1.

Runs with the system g++ (no ARM toolchain needed). Exit 0 = all pass.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
APP = HERE / "satcore.hpp" and HERE  # this file lives inside the sathack dir

# ---------- expected values ----------
# CRC-16/X.25 of "123456789" = 0x9065 (CRC catalog)
# AX.25 UI: LSM firmware / direwolf known frame checked structurally
# conv r=1/2 k=7: single bit 1 with zero history: G1=1, G2=0 (inverted) -> "10"
# RS(255,223): full check needs the dual-basis table; structural check here:
#              output length 255, message part unchanged.

CPP = r"""
#include "satcore.hpp"
#include <cstdio>
#include <cstring>
#include <string>

static int fails = 0;
static void check(const char* name, bool ok) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) fails++;
}

int main() {
    // --- CRC-16/X.25 (HDLC) "123456789" -> 0x906E (reveng catalogue: IBM-SDLC) ---
    satcore::Crc c(satcore::crc_x25());
    c.update((const uint8_t*)"123456789", 9);
    check("crc_x25 check value", c.value() == 0x906E);

    // --- CRC-16/CCITT-FALSE "123456789" -> 0x29B1 ---
    satcore::Crc c2(satcore::crc_ccitt_false());
    c2.update((const uint8_t*)"123456789", 9);
    check("crc_ccitt_false check value", c2.value() == 0x29B1);

    // --- CRC-32 "123456789" -> 0xCBF43926 ---
    satcore::Crc c3(satcore::crc_32());
    c3.update((const uint8_t*)"123456789", 9);
    check("crc_32 check value", c3.value() == 0xCBF43926u);

    // --- CRC-16/XMODEM "123456789" -> 0x31C3 ---
    satcore::Crc c4(satcore::crc_xmodem());
    c4.update((const uint8_t*)"123456789", 9);
    check("crc_xmodem check value", c4.value() == 0x31C3);

    // --- AX.25 UI frame structure ---
    uint8_t frame[300];
    const char* text = "hello from sathack";
    size_t n = satcore::ax25_ui_encode("CQ    ", 0, "N0CALL", 0,
                                       (const uint8_t*)text, 18, frame, sizeof(frame));
    check("ax25 length = 16+18+2+1... flags(1)+addr(14)+ctl(1)+pid(1)+pay(18)+fcs(2)+flag(1)=38", n == 38);
    check("ax25 starts with flag", frame[0] == 0x7E);
    check("ax25 ends with flag", frame[n - 1] == 0x7E);
    check("ax25 control UI", frame[15] == 0x03);
    check("ax25 pid", frame[16] == 0xF0);
    check("ax25 callsign shifted", frame[1] == ('C' << 1));
    // FCS self-check: recompute over the payload region
    satcore::Crc cv(satcore::crc_x25());
    cv.update(&frame[1], n - 4);  // between flags, without FCS
    uint32_t fcs = cv.value();
    check("ax25 fcs lsb first", frame[n - 3] == (uint8_t)(fcs & 0xFF) && frame[n - 2] == (uint8_t)(fcs >> 8));

    // --- conv r=1/2 k=7 ---
    const uint8_t one[1] = {1};
    uint8_t out[4];
    size_t m = satcore::conv12_k7_encode(one, 1, out);
    check("conv 1 bit -> 2 bits", m == 2);
    // input 1, zero history: G1 (171o taps on b6..b1: 1^0^0^0^0)=1, G2 inverted: (1^0^0^0^0)^1 = 0
    check("conv first symbol G1=1", out[0] == 1);
    check("conv second symbol G2inv=0", out[1] == 0);

    // --- RS(255,223) structure ---
    uint8_t msg[223], outp[255];
    for (int i = 0; i < 223; i++) msg[i] = (uint8_t)i;
    size_t rn = satcore::rs223_encode(msg, outp);
    check("rs length 255", rn == 255);
    bool systematic = true;
    for (int i = 0; i < 223; i++) if (outp[i] != (uint8_t)i) { systematic = false; break; }
    check("rs systematic (message unchanged)", systematic);
    bool parity_nonzero = false;
    for (int i = 223; i < 255; i++) if (outp[i]) { parity_nonzero = true; break; }
    check("rs parity not all zero", parity_nonzero);

    printf(fails ? "\n%d FAILURES\n" : "\nALL PASS\n", fails);
    return fails ? 1 : 0;
}
"""


def main() -> int:
    with tempfile.TemporaryDirectory() as td:
        cpp = Path(td) / "test.cpp"
        cpp.write_text(CPP)
        r = subprocess.run(
            ["g++", "-std=c++17", "-Os", f"-I{APP}", str(cpp),
             str(APP / "satcore.cpp"), "-o", str(Path(td) / "test")],
            capture_output=True, text=True)
        if r.returncode != 0:
            print(r.stderr)
            return 1
        r2 = subprocess.run([str(Path(td) / "test")], capture_output=True, text=True)
        print(r2.stdout, end="")
        if r2.stderr:
            print(r2.stderr, end="")
        return r2.returncode


if __name__ == "__main__":
    sys.exit(main())
