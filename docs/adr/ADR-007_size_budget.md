# ADR-007: SatModul size and CPU budget (B0.3 / B0.4 spike results)

Date: 2026-11-15. Repo: `satmodul-a0-b0` branch. Toolchain: `portapack-dev`
container, GCC 9.2.1 (arm-none-eabi), Mayhem @ `7756e19`.

## Decision

1. **`satcore` fits the 32 kB external-app region with room for the UI.**
   Measured 5150 B of M0 text for the whole framing library (CRC parametric,
   AX.25 UI encode, RS(255,223) LFSR encoder, conv r=1/2 k=7). That is
   15.8 % of the region, leaving ~26.5 kB for UI v1 + profiles + truth log.
   The B0.2 skeleton app (UI + init) uses 1844 B; scaling by the widget count
   of comparable apps (`aprs_tx`, `kiss_tnc`), UI v1 lands at 8-14 kB.
   **Fallback from SPEC section 7.1 (FEC to M4, split apps) is not needed
   for v1.**
2. **`proc_satmodul` baseband image is small and in family.**
   `PSAT.bin` = 10.2 kB (`.text` 10.1 kB) vs `PFSK.bin` 8.9 kB (proc_fsk) and
   `POSK.bin` 11.2 kB (bintstream). The spike image adds: bit FIFO read
   (shared-memory pattern for the spike; StreamOutput handshake in B1),
   BPSK/GFSK phase-accumulator modulator with an 8-step shaping LUT.
   The unknown "size limit of an external baseband image" is bounded by the
   largest shipped external image (POSK 11.2 kB); our image is below it.
3. **M4 CPU: structurally comparable to proc_fsk.** The hot loop does the
   same work as `proc_fsk` (phase step + 2 table lookups) plus one LUT index
   and two multiplies per sample for shaping - a few more cycles than
   proc_fsk, well below the bintstream path (which also runs a FIFO read per
   sample window). Full load measurement needs hardware (M4 has no cycle
   counter readable without a debugger; the honest check is a run and a
   waterfall/SI observation). **Deferred to A0.3 hardware verification.**
4. **CRC check values verified against the reveng catalogue**
   (X.25/HDLC = 0x906E for "123456789"; CCITT-FALSE 0x29B1; XMODEM 0x31C3;
   CRC-32 0xCBF43926). The AX.25 FCS is transmitted LSB first, complemented
   (`reg ^ 0xFFFF`), matching HDLC.

## Numbers

| Item | Size | Budget | Share |
| --- | --- | --- | --- |
| `satcore` M0 text (CRC+AX.25+RS+conv) | 5150 B | 32768 B | 15.8 % |
| B0.2 app skeleton (UI+init) | 1844 B | 32768 B | 5.6 % |
| `PSAT.bin` (M4 spike image) | 10.2 kB | > POSK 11.2 kB precedent | - |
| `PFSK.bin` (reference) | 8932 B | - | - |
| `POSK.bin` (largest checked) | 11180 B | - | - |

RS(255,223) note: the LFSR encoder computes GF(256) multiplies per symbol
(no 512-byte table, no 64-byte generator table in flash). Cost at TX time is
fine on M0 (one pass per frame); the decoder never runs on the device in v1.

## Consequences

- v1 scope (AX.25 family + BPSK + profiles) stays in one app; no M4 FEC split.
- LDPC (v3) will NOT fit on the M0 (~4-8 kB generator tables); plan the
  SD-tables option (SPEC section 7.2) when v3 starts.
- The M4 CPU load claim stays NOT VERIFIED until the first hardware run;
  it is the only open spike question.

## Files

- `firmware/application/external/satmodul/satcore.{hpp,cpp}` - the library
- `firmware/application/external/satmodul/satcore_host_test.py` - 17/17 PASS
- `firmware/baseband/proc_satmodul.{hpp,cpp}` - the M4 spike image
- `firmware/common/message.hpp` - `SatModulConfigure = 126`
- `firmware/common/spi_image.hpp` - `image_tag_satmodul PSAT`
- `firmware/baseband/CMakeLists.txt` - `DeclareTargets(PSAT satmodul)`

## Revision 2026-11-15 (after the code review)

The first measurement above is superseded. Its tool (`tools/size_budget_b04.py`)
referred to a file that did not exist, so the 5150 B value could not be
reproduced. The RS and convolutional encoders it measured were also wrong
(RS: wrong generator polynomial; conv: wrong taps), and `satcore` was not part
of the app build.

Measured again with the corrected code, full firmware build in `portapack-dev`
(make exit 0, `FLASH_TIER` 0):

| Item | Size | Budget | Share |
| --- | --- | --- | --- |
| `satcore.o`, M0 `-Os` (CRC, AX.25 UI, HDLC + NRZ-I + G3RUH, RS(255,223) with dual basis, conv) | 1242 B | 32768 B | 3.8 % |
| `satmodul` app region (UI + guard + region table + `satcore`) | 7344 B | 32768 B | 22.4 % |
| `satmodul.ppma` (app + `PSAT` image) | 16.9 kB | - | - |
| `PSAT.bin` (FSK / BPSK modulator) | 9.7 kB | - | - |
| Base firmware flash left (HackRF One, 1 MB) | 14156 B | - | - |

Changes to the decisions:

- Decision 1 stays: FEC on the M0 fits with a large margin.
- `PSAT` is now external on every flash tier (it is declared after the last
  tier line in `firmware/baseband/CMakeLists.txt`). The only cost in the base
  firmware is `baseband::set_satmodul_config()`.
- The M4 load stays NOT VERIFIED (needs hardware). The hot loop has no
  division and one table lookup more than `proc_fsk`.

Checks that reproduce these results:

- `python3 tools/size_budget_b04.py` - host test, then the M0 object size
- `python3 firmware/application/external/satmodul/satcore_host_test.py` - 37 checks
- `python3 tools/test_proc_satmodul.py` - 41 checks, modulator on the PC
- `python3 tools/test_fw_guard.py` - firmware guard against the PC gate
- `python3 tools/test_tx_gate.py` - PC gate refusals
