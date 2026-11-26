# SatModul: development plan

Owner: radon. Working language: English (code + docs). Created 2026-11-13, revised 2026-11-15
(rev. 3: product = PortaPack Mayhem app; functional detail in `SPEC.md`).
Task conventions same as SSIFT plans: `[ ]` TODO, `[~]` WIP, `[x]` DONE with repo@sha and date.
Every phase ends with a verification step; a task is DONE only when its check ran for real.

## Goal

**SatModul**: a PortaPack Mayhem application that makes a HackRF a handheld, low-power
satellite signal generator for security research and training. The user picks a profile or
sets every PHY/link parameter, picks a payload (typed text, text file, image/binary), and
the device transmits a satellite-realistic signal on a licence-free band (433 / 868 / 915 MHz
by region) or into a cable. `SPEC.md` defines modulations, framings, options, profiles, the
UI and the band guard rails.

The SSIFT suite is the reference and the judge: RFCore generators give the test vectors,
RFCore decodes what SatModul transmits, and the gaps found over the air feed SSIFT
(R3 auto mode, R4, R5).

### Success metrics

1. **Bit-exact:** `satcore` (C++) output equals the RFCore generator output for every
   supported framing (unit tests on the PC).
2. **OTA:** every "supported" profile decodes to the sent payload in 10 of 10 cable passes
   (HackRF/PortaPack -> attenuator -> RTL-SDR -> `rfcore analyze` vs the device truth log).
3. **Usability:** a new user transmits a typed text with a built-in profile in under 1 min
   without the manual; an expert reaches every parameter in at most 2 screens.

## Non-goals

- No jamming, no replay of captured third-party signals, no crypto attacks.
- No real satellite frequencies, no free-tune TX, no distress-beacon formats, no external PA.
- No new demodulators here: the receive side stays in SSIFT-RFCore; bugs found here become
  SSIFT tasks, not local forks.
- No second source of protocol truth: framing definitions and profile names come from
  RFCore / SigDB. `satcore` is a port, checked against RFCore vectors.
- No on-device receiver in v1-v2 (see SPEC section 7).

## Architecture decisions (2026-11-15)

- **ADR-001 Two tracks.** Track A = PC reference harness (short, Python, reuses RFCore).
  Track B = the Mayhem app (the product). A is the test bench for B and runs first.
- **ADR-002 Default RF mode = cable loopback** through 60-70 dB of fixed attenuators.
  Antenna mode is an explicit choice, limited by the region table.
- **ADR-003 One TX gate per track.** PC: `tools/tx.py` is the only caller of
  `hackrf_transfer -t`. Firmware: one `tx_guard` module (band lock, deny list, power cap,
  duty-cycle governor) that every key-down passes through.
- **ADR-004 `satcore` is host-compilable C++** (no Mayhem headers): built into the app and
  into PC unit tests. This is how firmware logic gets tested without hardware.
- **ADR-005 Own baseband image `proc_satmodul`** with a streamed bit FIFO (the 512-byte
  shared buffer is smaller than one RS+conv frame) and LUT pulse shaping at 2.28 Msps.
- **ADR-006 Licence:** firmware code GPL-3.0-or-later (Mayhem is GPL); PC tools MIT;
  docs CC-BY-SA 4.0.

## Track A - PC reference harness

### Phase A0 - Lab, legal base, hardware pair `[ ]`

- [~] A0.1 `rfc/RF_SAFETY.md`: cable-first policy, attenuator budget, antenna policy.
      Verify and cite every row of the region table in SPEC section 5 (ERC 70-03 current
      edition + UKE regulation for PL; 47 CFR 15.249 / 15.231; ACMA LIPD; ARIB STD-T108).
      State the risk: HackRF is not a certified short-range device.
      (2026-11-15: file written; region table `rfc/regions.json`; ERC 70-03 rows checked
      against Mar 2024 ed., US/AU/JP/IN rows still `verified: false` - ship disabled.)
- [x] A0.2 `tools/band_check.py` + `tools/tx.py` (ADR-003) with refusal tests; the region
      table lives in one data file that A0.2 and the firmware build both read.
      (2026-11-15: `rfc/regions.json` + gate + `tools/test_tx_gate.py` 21/21 PASS;
      `band_check.py --freq 436500000` refuses with exit 1.)
- [ ] A0.3 Hardware: HackRF + PortaPack model and Mayhem version recorded; `hackrf_info`;
      install `rtl-sdr` tools; `rtl_test`. (2026-11-15: no board connected, `rtl_sdr` missing.)
- [ ] A0.4 `tools/rx_record.py`: RTL-SDR -> SigMF with metadata (profile, payload hash,
      gain, attenuator, mode).
- [ ] A0.5 Pair calibration: CW through the cable; carrier offset and drift over 10 min;
      output power vs TX gain at 433 / 868 / 915 MHz (this table sets the firmware power caps).
      Check: calibration table and tool outputs in docs/lab/; refusal tests pass.

### Phase A1 - Loop skeleton and golden vectors `[ ]`

- [ ] A1.1 `tools/iq_to_hackrf.py`: RFCore SigMF -> 2 Msps, shifted off DC, `cs8`.
- [ ] A1.2 `tools/run_scenario.py`: RFCore scenario -> TX -> RX -> `rfcore analyze` ->
      verdict vs truth (JSON). First scenario `gfsk_ax25`, then `afsk_ax25`, BPSK+G3RUH.
- [ ] A1.3 `tools/make_vectors.py`: for each framing, dump RFCore stage outputs (payload,
      frame bytes, after CRC, after FEC, after scrambler, final bit stream) as JSON test
      vectors for `satcore`.
- [ ] A1.4 `tools/truth_import.py`: device truth log -> RFCore truth format; the runner
      accepts "TX = PortaPack" as a source.
      Check: 3 scenarios pass 10 of 10 in cable mode from the PC; vectors committed.

## Track B - Mayhem application

### Phase B0 - Toolchain and feasibility spikes `[ ]`

- [~] B0.1 Fork mayhem-firmware (pin the commit), build with the project's Docker toolchain,
      flash, run an unmodified external app from SD.
      (2026-11-15: fork `rz-x/SatHack-HackRF` (to be renamed `SatModul-TX`) `next`@`7756e19`; Docker image
      `portapack-dev` built from `dockerfile`; full build OK - `build-pp/firmware/
      portapack-mayhem-firmware.bin` 1 MB + 306 `.ppma`, make exit 0. FLASH + flash:
      NOT RUN - no board connected. Submodule `hackrf` needed `git submodule update
      --init`.)
- [~] B0.2 Hello-TX: skeleton external app `satmodul` (+ `tier.txt` = 0, `external.cmake`,
      regenerated `.ld`) that sends fixed bits through the existing `proc_fsk`.
      (2026-11-15: app compiles - `satmodul.ppma` 10.5 kB, region 1844 B / 32 kB (5.6%),
      fixed 16-B frame 0x55*4 + 0x2DD4 + "SATMODUL-B0", freq hard-locked 433.920 MHz,
      RF amp off, gain 0. OTA decode by RFCore: NOT VERIFIED - no hardware.)
- [x] B0.3 Spike `proc_satmodul`: streamed bit FIFO M0 -> M4; BPSK with RRC lookup table at
      2.28 Msps; measure M4 load and the baseband image size limit.
      (2026-11-15: `proc_satmodul.{hpp,cpp}` builds as image PSAT 10.2 kB (below the
      POSK 11.2 kB precedent); 8-step shaping LUT; spike pulls bits from the shared
      pattern - StreamOutput handshake deferred to B1. M4 load: NOT VERIFIED, needs
      hardware, ADR-007.)
- [x] B0.4 Size budget: compile CRC + AX.25 + RS(255,223) + conv for Cortex-M0, record
      bytes; decide M0 vs M4 placement of FEC (SPEC section 7, question 1).
      (2026-11-15: `satcore` 5150 B M0 text = 15.8 % of 32 kB; host tests 17/17 PASS
      with reveng-catalogue check values; decision: FEC stays on M0 for v1, LDPC on SD
      in v3 - docs/adr/ADR-007_size_budget.md.)
      Check: HackRF transmits AX.25 GFSK 9600 from the skeleton app; RFCore decodes it;
      spike numbers recorded in docs/adr/.

### Phase B1 - `satcore` v1 + app v1 (AX.25 family) `[ ]`

- Review 2026-11-15 (second agent): the B0 code had defects that the B0 tests did not
  find. Corrected and covered by tests: conv r=1/2 k=7 taps, RS(255,223) generator and
  dual basis, 1-byte overflow in the AX.25 encoder, missing 2.28 Msps setting in the app,
  BPSK that did not modulate, division by zero in `proc_satmodul`, RF amp switched on by
  `tools/tx.py`. Present state: `satmodul` sends AX.25 UI frames (text payload) as FSK 1200,
  FSK 9600 G3RUH, BPSK 1200, BPSK 9600 G3RUH through `PSAT`; firmware `tx_guard.hpp` reads
  the region table generated from `rfc/regions.json`. Full firmware build: make exit 0.
  Hardware: NOT VERIFIED. Numbers: docs/adr/ADR-007 (revision).
  Done early from B1: B1.1 (no A1.3 vectors yet), part of B1.2 (FSK, BPSK; half-cosine
  shaping, not Gaussian / RRC; no AFSK, CW), part of B1.4 (band lock, deny list, airtime
  cap, duty account that restarts with the app; gain fixed at 0 dB, no calibration table).
- [ ] B1.1 `satcore`: bit buffer, CRC engine (table-less, parametric), HDLC + AX.25 UI,
      NRZ-I, G3RUH; PC unit tests against A1.3 vectors.
- [ ] B1.2 `proc_satmodul` v1: 2-FSK/GFSK (BT table), AFSK over FM, BPSK/DBPSK (rect, RRC),
      CW; preamble, tail, burst patterns.
- [ ] B1.3 UI v1: MAIN, PHY, LINK, DATA tabs (SPEC section 4); payload from keyboard, text
      file, binary + Base64, patterns; airtime and frame-count display.
- [ ] B1.4 `tx_guard`: region select on first start, band lock, deny list, power cap from
      A0.5, duty-cycle governor, airtime cap. Unit tests in the host build.
- [ ] B1.5 Profiles on SD + the 5 v1 built-ins; `tools/sigdb_export.py`; save/load `USER-*`.
- [ ] B1.6 Truth log on SD.
      Check: the 5 v1 profiles pass metric 2; guard-rail tests pass; a 20 kB image sent as
      Base64 over GFSK 9600 is recovered bit-exact by RFCore.

### Phase B2 - CCSDS and AX100 (v2) `[ ]`

- [ ] B2.1 `satcore`: CCSDS TM/AOS frame, Space Packet, ASM, randomiser, FECF,
      RS(255,223) with interleave 1-5 and dual basis, conv r=1/2 k=7 + puncturing,
      Golay(24,12), AX100 modes 5/6.
- [ ] B2.2 `proc_satmodul`: GMSK/MSK, QPSK/OQPSK.
- [ ] B2.3 LINK tab: CCSDS and AX100 field sets, validity rules.
- [ ] B2.4 Channel knobs: Doppler pass profile, carrier and clock offset.
      Check: the v2 profiles pass metric 2; Doppler +-10 kHz pass decoded by RFCore or
      filed as an SSIFT gap.

### Phase B3 - Research features (v3) `[ ]`

- [ ] B3.1 TEST tab (SPEC 2.5): CRC faults, bit errors pre/post FEC, FEC overload, length
      mismatch, counter anomalies, field sweep, sync variants, truncation.
- [ ] B3.2 CCSDS TC + CLTU (BCH), SDLS header/trailer structure, hex-frame payload source.
- [ ] B3.3 PM residual carrier + subcarrier; AO-40 FEC; USP; LDPC (decision from SPEC 7.2).
- [ ] B3.4 Mission twins: Tanusha-3, Queqiao-like, Orion-like (rate-scaled).
      Check: each TEST knob produces the expected RFCore verdict (e.g. "CRC fail",
      "RS uncorrectable"); unexpected acceptances are filed as SSIFT findings.

### Phase B4 - Release and demo `[ ]`

- [ ] B4.1 User guide: quick start (enthusiast), parameter reference (professional),
      lab recipes ("test your ground station parser"), legal page per region.
- [ ] B4.2 Release: `.ppma` + profile pack + matching Mayhem version; decide upstream PR
      vs fork (SPEC 7.3).
- [ ] B4.3 Demo for the interested company (ties into R5): PortaPack "satellite" on the
      bench, SSIFT Console shows SIG-DYN -> SNAP -> SIG-STA -> LLM panel live.
- [ ] B4.4 OTA regression suite: all supported profiles x 2 bands, one command.
      Check: suite table committed; a person outside the project completes the quick start.

## Risks / open questions

- **32 kB app limit** and unknown baseband image limit: the main feasibility risk (B0.3, B0.4).
  The limit cannot be avoided by choosing "internal": on HackRF One (1 MB flash) the build
  makes every app external.
- **M4 CPU at 2.28 Msps:** LUT shaping should fit (existing processors do comparable work),
  not measured yet.
- **Legal:** lab-only policy (SPEC section 5): cable by default, bench antenna at <= 1 mW
  ERP, licence-free band of the region, no high-power mode. Remaining risk: uncertified
  transmitter; Japan needs LBT (cable only). Unverified region rows ship disabled.
- **Misuse perception:** a "satellite hacking" TX app attracts attention. Guard rails,
  the deny list and the excluded profiles are part of the product, and the docs say why.
- **Carrier offset** of uncalibrated HackRF + RTL-SDR (10-30 kHz expected at 433 MHz,
  double at 868/915) vs the +-2 kHz RFCore calibration range: likely first SSIFT finding.
- **Firmware churn:** `.ppma` is tied to one Mayhem version; pin and re-test per release.
- **Scope:** v1 alone is a useful tool. Do not start B2 before B1 passes its check.
- Repo naming: decided 2026-11-16 - project SatModul, repository `SatModul-TX`, app shown as "Satellite Modulation TX" (menu: `SatModul TX`, Mayhem allows 15 characters).

## References

`SPEC.md` (functional specification), `README.md` (context, similar projects; its
`waveforms/` layout and MIT note predate rev. 3 - update in A0). ADRs live in docs/adr/.
Mayhem sources read for this plan: `firmware/application/external/readme.md`,
`baseband/proc_fsk.cpp`, `proc_epirb_tx.cpp`, `proc_bint_stream_tx.hpp`,
`common/portapack_shared_memory.hpp` @ 7756e19.
