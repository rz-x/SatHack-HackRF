# SatModul-TX (Satellite Modulation TX)

Software-defined satellite signal simulator ("FlatSat in software") for the HackRF One,
built around the SSIFT toolchain. Replaces a dedicated hardware testbed (e.g. Electronic Cats
FlatSat) with a HackRF + GNU Radio + SSIFT pipeline that transmits satellite-grade physical
layers instead of LoRa.

Status: **prototype** - the PortaPack Mayhem app `satmodul` (AX.25 UI over FSK / BPSK, with the
TX guard) builds and passes its PC tests; not yet verified on hardware. See `PLAN.md` and `SPEC.md`.

## Idea

A hardware training board (FlatSat: RP2040 + 2x LoRa SX1262, ISM 433/915 MHz, ~10 mW)
transmits LoRa - a modulation real satellites do not use for TT&C. A HackRF One
(1 MHz - 6 GHz, TX IQ) plus GNU Radio flowgraphs plus SSIFT generators can emit the
physical layers real satellites use: BPSK / QPSK / OQPSK / GFSK / GMSK / AFSK, with
AX.25, CCSDS (TM/TC, Space Packet, ASM, FEC: conv, RS, LDPC) framing on top.

The same HackRF + RTL-SDR pair then closes the loop: HackRF transmits "the satellite",
RTL-SDR (or a second HackRF) receives "the ground station", and the SSIFT stack
(RFCore -> SigDB -> Console) analyses the recording exactly like a real-world capture.

## What this repo will contain

1. `waveforms/` - parameterised TX flowgraphs (GNU Radio .grc + headless Python):
   BPSK 1200/9600 Bd AX.25 G3RUH, GFSK 9600 Bd, GMSK AX100-like, CCSDS TM conv+RS,
   OQPSK + LDPC (Orion-style), AFSK 1200 Bell 202, plus adversarial cases
   (ambiguous modulation, weak SNR, bursty emission).
2. `scenarios/` - mission scenarios: "PicSat-like twin" (two bursts, BPSK+G3RUH),
   "Queqiao-like twin" (subcarrier), encrypted payload, unknown modulation, noise-only.
3. `rfc/` - the RF compliance and safety notes: ISM-only bands, dummy load, power.
4. `tools/` - glue: SSIFT-side verification (run rfcore analyze on the recording,
   compare against the truth of the scenario), CI-style gate.
5. `docs/` - the plan (see PLAN.md), hardware setup, references.

## Relationship to SSIFT

- SSIFT-DocDev owns methodology; this repo owns the **transmission side** (the SSIFT suite
  is receive-only by design).
- RFCore `rfcore.calibration.synth_sample` already generates synthetic IQ with known truth -
  this repo adds the **over-the-air path** through a real DAC (HackRF), with real
  imperfections (clock error, IQ imbalance, PA nonlinearity, RF noise) that pure
  synthetic files do not have.
- Outputs land in SSIFT-Records as SigMF, analysed by RFCore, reviewed in SSIFT-Console.

## Legal and safety

- Transmit only on licence-free ISM bands (433.05-434.79 MHz EU, 10 mW ERP, duty cycle)
  or into a **50-ohm dummy load / shielded cable loopback**.
- Never transmit on frequencies allocated to real satellite services (no 435-438 MHz
  amateur satellite segment, no X/S/Ka band).
- Indoor labs: dummy load or attenuated direct cable; a 10 mW signal with a whip antenna
  is receivable by neighbours.
- Every TX flowgraph must hard-code a band check (frequency whitelist) before it can key
  down; CI refuses flowgraphs whose centre frequency is not in the whitelist.

## License

TBD (proposal: MIT for code, CC-BY-SA 4.0 for docs - same as Semaeopus).

## Existing and similar projects (checked 2026-11-13)

No ready-made equivalent of this repo exists today (a HackRF-centred satellite signal
simulator with satellite-realistic PHYs and an analysis-side integration). What does exist:

| Project | What it is | What it gives us | What it lacks / how we differ |
| --- | --- | --- | --- |
| [FlatSat / PwnSat](https://github.com/ElectronicCats/FlatSat) (Electronic Cats, $100 board) | Hardware CTF training board: RP2040 + 2x SX1262 **LoRa**, ISM 433/915 MHz, vulnerable firmware, 3-level CTF, Ground Station (Flask) | The scenario idea this repo replaces with software; proof of demand for such testbeds | LoRa is not a satellite TT&C modulation (their own docs admit it); no BPSK/FSK/CCSDS PHY; closed product (hardware is CERN-OHL, but you buy the board) |
| [Semaeopus](https://github.com/haxorthematrix/semaeopus) | Software-only CubeSat TT&C simulator: CCSDS-lite Space Packet over 2-GFSK (CC1101 PHY), 4 security levels (L0-L3), 13 lessons, MIT / CC-BY-SA | Closest software analogue; curriculum structure and security-level ladder worth borrowing; pre-rendered synthetic `.cu8` IQ path | No real-time SDR TX waveform library (HackRF appears only as a jammer in lesson L10); bench hardware is separate (Pico + CC1101); no receive-side analysis integration |
| [gr-satellites](https://github.com/daniestevez/gr-satellites) (Daniel Estevez) | GNU Radio OOT module: telemetry decoders for most amateur satellites (AX.25, CCSDS, AX100/U482C modems, AO-40/FUNcube), with `examples/` loopback flowgraphs (AX.25 AFSK/BPSK TX+RX in one graph) | The framer/modem building blocks we adapt for the TX side; the reference decoder to cross-check SSIFT results against | RX-oriented; no packaged "satellite simulator" with scenarios, impairments or safety gating |
| [SpaceSec24](https://github.com/s21sm/SpaceSec24) | Minimal HackRF TX examples (BPSK / NFM `.grc`) for EPIRB/satellite-style signals | Proof that HackRF TX of these waveform families works from GNU Radio | Two flowgraphs, no framing, no scenario/impairment model, no verification loop |
| WCRC CONTACT 2020 paper ("TT&C design with GNU Radio + HackRF") | Academic loopback: CCSDS framing + GMSK at 437.5 MHz between two HackRFs | Published proof of the full TX->RX path we build on | A paper, not a maintained codebase; no RFCore-style receive analysis |
| [TJREVERB_SDR](https://github.com/bengineer1981/TJREVERB_SDR) | CubeSat ground-station / emulator GNU Radio flowgraphs (TT&C echo server) | Real-mission TX/RX flowgraph patterns (UHD, adaptable to HackRF) | Tied to one mission's hardware; Python 2 era; no safety/band gating |
| [PWNCUBE / PWNSAT-C3](https://github.com/ElectronicCats/PWNCUBE) | Next-gen PwnSat ecosystem: 1U CubeSat hardware, COSMOS C3 integration, SPARTA-mapped attacks | Where the hardware-CTF niche is heading; potential demo complement | Offensive-security focus and dedicated hardware; not an SDR waveform library |

Positioning: SatModul = Semaeopus's scenario depth + gr-satellites's real framer
blocks + a HackRF TX path, verified end-to-end by the SSIFT receive chain - a combination
none of the above ships.

## References

Further reading (same date): Electronic Cats FlatSat product page and PwnSat docs,
gr-satellites examples documentation (gnuradioworld.com mirrors the .grc files),
GNU Radio `hackrf` sink/source via SoapySDR, `hackrf_transfer` CLI for file playback.
