# SatModul: functional specification

Status: draft 2026-11-15. Companion to `PLAN.md` (phases, checks) and `README.md` (context).

SatModul is a PortaPack Mayhem application that turns a HackRF + PortaPack into a handheld,
low-power **satellite downlink/uplink signal generator** for research and training. It
transmits a user payload through a satellite-realistic chain (payload -> packet -> frame ->
FEC -> scrambler -> line code -> modulation) on licence-free bands or into a cable.

Two audiences, one app:

- **Enthusiast:** pick a profile ("AX.25 9600 G3RUH", "CCSDS TM conv+RS"), type a text,
  press TX.
- **Professional:** open the PHY / LINK / TEST tabs and set every parameter; save the result
  as a new profile.

## 1. Platform facts (checked in mayhem-firmware @ 7756e19, 2026-11-14)

| Fact | Value | Consequence |
| --- | --- | --- |
| App type | External app (`.ppma`), built in-tree, loaded from SD | We keep a fork/branch of mayhem-firmware; `.ppma` matches one firmware version |
| Internal vs external | Set by the build's flash size, not by the app. HackRF One (1 MB flash) = `FLASH_TIER` 0: every app is external. Internal is possible only on PortaRF (2 MB) and HackRF Pro | On HackRF One we are always external; the 32 kB limit applies. Internal builds are a bonus, not a way around the limit |
| App code region (M0) | 32 kB per external app | UI + framing must fit; heavy tables go to the baseband image or SD |
| Own baseband image (M4) | Supported (`m4_app_tag`, e.g. `epirb_tx` -> `PEPT`) | We ship `proc_satmodul` |
| TX baseband rate | 2.28 Msps in `proc_fsk`, `proc_afsk`, `proc_bint_stream_tx` | Same rate; pulse shaping by lookup table, not by FIR per sample |
| Shared bit buffer | `shared_memory.bb_data.data[512]` = 4096 bits | One RS(255,223)+conv frame is 4144 bits: we need a streamed bit FIFO (M0 refills on request) |
| Precedents | `aprs_tx` (AFSK AX.25), `proc_fsk`, `epirb_tx` (OQPSK DSSS), `kiss_tnc`, `subghz_chat` | Every v1 building block has a working example in the tree |
| TX gain cap | `config_tx_gain_max_db` exists in persistent memory | Our own cap goes on top of it |
| Licence | Mayhem is GPL | App code is GPL-3.0-or-later (README proposed MIT: valid only for the PC tools) |

Not verified yet: the size limit of an external baseband image; M4 CPU headroom for
LUT pulse shaping at 2.28 Msps. Both are Phase B0 spikes.

## 2. Signal chain and options

Each stage is optional and independently configurable. A profile is one saved set of values.

```
payload -> [encode] -> [segment] -> [packet L3] -> frame L2 -> [CRC] -> [FEC] ->
[scrambler] -> [sync/preamble] -> line code -> modulator L1 -> [channel knobs] -> RF
```

### 2.1 Payload

| Source | Detail |
| --- | --- |
| Keyboard | Short text, Mayhem `text_prompt`, up to 128 chars |
| Text file | `.TXT` from SD (`/SATMODUL/PAYLOADS/`) |
| Binary / image | Any file from SD; sent raw or Base64 (toggle; Base64 is default for images so that the receiver sees printable text) |
| Pattern | PRBS-9 / PRBS-15, all-zero, all-one, 0x55, counter - for BER and sync tests |
| Hex frame | Complete frame bytes from a `.HEX` file; the app adds only L1 (for crafted frames made on a PC) |

Options: encoding (raw, Base64, hex-ASCII), chunk size (derived from frame length, override
allowed), marker prefix (default `SATMODUL:` + sequence number, makes OTA truth matching
trivial), repeat count, inter-frame gap, beacon period. The app shows frame count and
airtime before TX. Size cap: 64 kB per transmission (at 9600 Bd: about 1 min).

### 2.2 Modulation (L1)

| Modulation | Parameters | Release | Typical users |
| --- | --- | --- | --- |
| 2-FSK / GFSK | baud 300-19200, deviation, BT (off, 0.3, 0.5, 1.0) | v1 | Most cubesats (114 of 182 SigDB classes) |
| AFSK over FM | Bell 202 (1200/2200 Hz), baud 1200, FM deviation | v1 | APRS, older amateur satellites |
| BPSK / DBPSK | baud 400-19200, pulse: rect or RRC (alpha 0.35 / 0.5), differential on/off | v1 | PicSat class, AO-40/FUNcube family |
| GMSK / MSK | baud 1200-19200, BT 0.3 / 0.5, precoder on/off | v2 | AX100, AX5043 radios |
| QPSK / OQPSK | baud 1200-19200, RRC, Gray map, differential on/off | v2 | CCSDS high-rate "twins" at reduced rate |
| PM residual carrier + subcarrier | mod index, subcarrier Hz, BPSK on subcarrier | v3 | Tanusha-3, Queqiao, classic TT&C |
| CW / tone | carrier or Morse ID | v1 | Calibration, callsign ID in amateur mode |

Line code: NRZ-L, NRZ-I (AX.25), NRZ-M/S, Manchester, bit order MSB/LSB first.
Preamble: byte + count (0x55 / 0x7E / 0xAA) or tone of N ms. Tail: N symbols.

Not planned: LoRa (15 SigDB classes, but FlatSat already covers it), DVB-S2, anything
above 19200 Bd in v1-v2. High-rate missions appear as rate-scaled "twins".

### 2.3 Framing (L2), integrity and FEC

| Framing | Configurable fields | Release |
| --- | --- | --- |
| Raw | sync word (0-64 bit), fixed or variable length, length field size/endianness | v1 |
| AX.25 UI (HDLC) | src/dst callsign + SSID, digipeater path, control, PID, flag count, bit stuffing on/off | v1 |
| AX100 mode 5 (ASM + Golay) | ASM, Golay(24,12) length header, RS(255,223) on/off, CCSDS scrambler on/off | v2 |
| AX100 mode 6 (ASM + RS in HDLC-less form) | as above | v2 |
| CCSDS TM / AOS transfer frame | SCID, VCID, frame counters (MC/VC), frame length (128-1115), FECF on/off, OCF on/off, idle fill frames | v2 |
| CCSDS TC + CLTU | SCID, VCID, frame type (AD/BD/BC), sequence number, BCH(63,56) codeblocks, start/tail sequence | v3 |
| CCSDS Space Packet (L3, inside TM/TC) | APID, type, sec. header flag, sequence flags/count, length | v2 |
| SDLS header/trailer (structure only) | SPI, IV / SN length, MAC length; MAC bytes are filler or from the hex payload | v3 |
| AO-40 FEC (FUNcube) | fixed 256-byte frame | v3 |
| USP / FX.25 | per the RFCore implementations (`protocols/usp.py`, `fx25.py`) | v3 |

| Function | Options |
| --- | --- |
| CRC | none, CRC-16/X.25 (AX.25), CRC-16/CCITT-FALSE (CCSDS FECF), CRC-16/XMODEM, CRC-32, CRC-32C; custom: poly, init, xorout, reflect in/out |
| Scrambler | none, G3RUH (x^17 + x^12 + 1), CCSDS randomiser (x^8 + x^7 + x^5 + x^3 + 1), CCITT whitening (PN9, CC11xx) |
| Convolutional | none, r=1/2 k=7 (CCSDS, G2 inverted on/off), punctured 2/3, 3/4, 5/6, 7/8 |
| Reed-Solomon | none, RS(255,223), RS(255,239), interleave depth 1-5, dual-basis on/off, virtual fill |
| Other FEC | Golay(24,12), BCH(63,56) (TC), LDPC AR4JA r=1/2 k=1024 (v3; generator on SD or precomputed frames) |
| Sync | CCSDS ASM `1ACFFC1D`, custom ASM, AX.25 flags, inverted ASM |

### 2.4 Channel knobs (make the bench signal behave like a satellite)

- **Doppler:** LEO pass profile (max offset +-Hz, pass duration; S-curve) or linear ramp.
  A cheap NCO feature that no ISM test transmitter has.
- **Burst pattern:** continuous, single burst, N bursts with gap (PicSat-style two-burst),
  beacon every T seconds.
- **Carrier offset** (static) and **symbol clock offset** (ppm).
- **Level fade:** slow amplitude profile (tumbling satellite), v3.

### 2.5 TEST tab: negative testing for receivers and ground software

This is the part aimed at security research: every receiver parser and FEC decoder is an
attack surface, and it is usually tested only with valid frames.

| Knob | Effect |
| --- | --- |
| CRC: force bad / off-by-one | Does the receiver drop, log or accept the frame? |
| Bit errors | N flips before FEC (decoder must fix) or after (frame must fail); position: random, header, sync word |
| FEC overload | t+1 symbol errors in an RS block (miscorrection check) |
| Length mismatch | Length field larger/smaller than the actual frame |
| Counter anomalies | Repeat, jump, wrap-around of frame/packet sequence counters (replay-detection check) |
| Field sweep | Step SCID / VCID / APID / SSID through a range, one frame per value |
| Sync variants | Inverted ASM, 1-2 bit errors in ASM, short preamble |
| Truncation | Stop the carrier mid-frame |

All of it targets **your own receiver** on the bench. See section 5 for the guard rails.

### 2.6 Truth log

Each transmission appends a record to `/SATMODUL/LOG/` on SD: profile name, every parameter,
frequency, gain, payload SHA-256 (or CRC-32 if SHA does not fit), the first frame in hex,
frame count, active TEST knobs. `tools/truth_import.py` (PC) converts it to the RFCore
truth format, so an OTA capture is judged by `rfcore analyze` against what was really sent.

## 3. Profiles

A profile is a small text file on SD (`/SATMODUL/PROFILES/*.TXT`, key=value, the Mayhem
settings style). Built-in profiles come from SSIFT-SigDB; `tools/sigdb_export.py` (PC)
generates them from the class and mission YAML, so the app and RFCore use the same names.

SigDB today: 628 profiles, 182 classes. By modulation: FSK 114, BPSK 23, LoRa 15, AFSK 13,
QPSK 11, OQPSK 6. Most common framings: AX.25 (14) and AX.25+G3RUH (9), AX100 ASM+Golay
(11), CCSDS concatenated (9), AO-40 FEC family (18), USP (5).

Starter set (names = SigDB ids):

| Profile | Chain | Release |
| --- | --- | --- |
| `class-afsk-1200-ax25` | AFSK Bell 202, AX.25, NRZ-I | v1 |
| `class-fsk-1200-ax25` | FSK 1200, AX.25 | v1 |
| `class-fsk-9600-ax25-g3ruh` | GFSK 9600, AX.25, G3RUH, NRZ-I | v1 |
| `class-bpsk-1200-ax25` | BPSK 1200, AX.25 | v1 |
| `class-bpsk-9600-ax25-g3ruh` | BPSK 9600, AX.25, G3RUH ("PicSat twin") | v1 |
| `class-fsk-9600-ax100-asm-golay` | GMSK 9600, AX100 mode 5 | v2 |
| `class-fsk-9600-ax100-rs` | GMSK 9600, AX100 + RS | v2 |
| `class-fsk-9600-ccsds-rs` | FSK 9600, CCSDS TM + RS | v2 |
| `class-bpsk-9600-ccsds-concatenated` | BPSK 9600, TM, conv 1/2 + RS(255,223) | v2 |
| `ccsds-tm-generic` / `ccsds-aos-generic` | BPSK, user-set frame length and FEC | v2 |
| `class-fsk-9600-usp` | FSK 9600, USP | v3 |
| `class-bpsk-1200-ao40-fec` | BPSK 1200, AO-40 FEC (FUNcube) | v3 |
| `tanusha3-pm-residual-ax25-1200` | PM residual carrier, subcarrier, AX.25 | v3 |
| `queqiao-concatenated-252` (rate-scaled twin) | conv + RS, frame 252 | v3 |
| `artemis1-orion-aos-128-sdls` (rate-scaled twin) | OQPSK, AOS 128, LDPC, SDLS structure | v3 |

Excluded on purpose: `cospas-sarsat-406` (distress beacon format; safety of life),
Inmarsat aero, Orbcomm, UHF milsat profiles (operational third-party systems; RFCore keeps
them receive-only).

A user saves the current settings as `USER-<name>.TXT`. A modified built-in profile shows
as `name*`.

## 4. User interface (240 x 320, touch + encoder)

Tabs: **MAIN | PHY | LINK | DATA | TEST**. An enthusiast needs only MAIN.

```
+--------------------------------+
| SatModul                 [EU433]|   region badge
| Profile: bpsk-9600-ax25-g3ruh >|   list: built-in + USER-*
| Freq:    433.920 MHz   ch 12  >|   only inside the region band
| Mode:    CABLE  (-30 dBm est.)>|   CABLE / BENCH (<= 1 mW ERP)
| Payload: TEXT "hello from..." >|   text / file / image / pattern
|--------------------------------|
| BPSK 9600 | AX.25 | G3RUH | X25|   chain summary, read-only
| 14 frames, 3.2 s, duty 0.9 %   |   airtime + duty cycle vs limit
|--------------------------------|
| [ MAIN ][PHY][LINK][DATA][TEST]|
|                                |
|   ####  spectrum preview ####  |   computed mask, not live RX
|                                |
| [  TX ONCE ] [ BEACON ] [SAVE] |
| frame 3/14  ========--------   |
+--------------------------------+
```

| Tab | Content |
| --- | --- |
| MAIN | Profile, frequency/channel, power, payload source, chain summary, airtime, TX |
| PHY | Modulation, baud, deviation / BT / roll-off, differential, line code, preamble, Doppler, burst pattern, offsets |
| LINK | Framing type and its fields (callsigns or SCID/VCID/APID), frame length, sync word, CRC, scrambler, FEC, interleave, idle fill |
| DATA | Source, file picker, encoding (raw/Base64/hex), chunk size, marker, repeat, gap |
| TEST | Negative-test knobs (2.5), each off by default; an active knob turns the TX button orange and shows `TEST` in the chain summary |

Rules:

- A dependent field hides when its stage is off (no RS depth when RS is off).
- Invalid combinations are refused with a reason line ("frame 1115 needs RS depth 5").
- Every TX start shows frequency, power and airtime for 1 s before key-down; long press skips it.
- First start: region selection screen with the disclaimer (section 5). Stored in app settings.
- Settings persist through Mayhem `app_settings`.

## 5. Bands, power and guard rails

**Policy (decided 2026-11-15): SatModul is a lab tool.** It operates within the law, at low
power, over short range. It is not for open-air or long-distance transmission.

- Main mode: `CABLE` (HackRF -> attenuator -> receiver). No emission.
- Bench mode: a small antenna, receiver on the same bench, in a licence-free band of the
  region. Power cap **1 mW ERP** in every region (below every limit in the table, and
  in `EU433-LP` free of the duty-cycle limit).
- No high-power mode. The region table only selects the **band**; the power always stays at
  the bench cap.

**The limits below are a research summary, not legal advice.** A licence exemption applies
to conformant devices; a HackRF is test equipment without such certification. The safe
default is cable + attenuator. The user is responsible for the emission.

| Region | Band | Limit | Duty cycle | Source / confidence |
| --- | --- | --- | --- | --- |
| EU/CEPT `EU433` | 433.05-434.79 MHz | 10 mW ERP | <= 10 % | ERC 70-03 Annex 1 g1 (Mar 2024 ed.) - checked |
| EU/CEPT `EU433-LP` (default) | 433.05-434.79 MHz | 1 mW ERP | none | ERC 70-03 g2 - checked |
| EU/CEPT `EU433-NB` | 434.04-434.79 MHz | 10 mW ERP, <= 25 kHz | none | ERC 70-03 g3 - checked |
| EU/CEPT `EU868` | 868.0-868.6 MHz | 25 mW ERP | <= 1 % (no LBT in the app) | ERC 70-03 h1.5 - checked |
| EU/CEPT `EU869` | 869.4-869.65 MHz | 500 mW ERP (app cap: 10 mW) | <= 10 % | secondary sources - verify |
| US `US915`, CA `CA915` | 902-928 MHz | 50 mV/m at 3 m (0.75 mW EIRP), any modulation | none | 47 CFR 15.249; RSS-210 Issue 11 B.10 - checked 2026-11-16 |
| US `US2400`, CA `CA2400` | 2400-2483.5 MHz | 50 mV/m at 3 m (0.75 mW EIRP) | none | same - checked 2026-11-16 |
| US `US433`, CA `CA433` | 433.05-434.79 MHz | 4400 uV/m at 3 m (5.8 uW EIRP), bandwidth <= 0.25 % | each TX <= 1 s, then silence >= 30 x TX and >= 10 s | 47 CFR 15.231(e); RSS-210 Issue 11 A.1.5 - checked 2026-11-16 |
| AU/NZ `AU915` | 915-928 MHz | 1 W EIRP for digital modulation / FHSS classes; narrowband class unknown | - | secondary sources - verify (ACMA LIPD) |
| AU/NZ `AU433` | 433.05-434.79 MHz | 25 mW EIRP | - | from memory - verify |
| JP `JP920` | 920.5-923.5 MHz | 1 / 20 / 250 mW classes, carrier sense mandatory | LBT | ARIB STD-T108, secondary sources; the app has no LBT -> cable only |
| IN `IN865` | 865-867 MHz | 1 W ERP | - | secondary source - verify |
| any `CABLE` | region bands | app LOW power | none | lab mode, needs attenuator confirmation |
| `HAM70` (opt-in) | 430-440 MHz minus 435-438 MHz | per licence | - | needs callsign; periodic CW/AX.25 ID; TEST tab and non-plain payloads disabled |

National rules differ inside CEPT (the Recommendation has per-country flags). Phase B0
ends with a verified table and citations; unverified rows ship disabled.

Guard rails in the firmware:

1. **Band lock:** the frequency field accepts only channels inside the selected region band.
   There is no free-tune mode.
2. **Deny list** (hard-coded, wins over any region file): 406.0-406.1 MHz, GNSS L1/L2/L5,
   aeronautical 108-137 MHz, 137-138 MHz, 144-146 MHz, 400.15-403 MHz, 435-438 MHz,
   1525-1660.5 MHz, 2200-2290 MHz.
3. **Power cap:** RF amp always off; TX gain limited so that output stays at or below the
   1 mW ERP bench cap, from a calibration table per band (measured in Phase A0). `CABLE`
   mode uses a lower default. No user setting goes above the cap.
4. **Duty-cycle governor:** a rolling 1 h window per region; the app refuses TX that would
   exceed the limit and shows the wait time.
5. **Airtime cap:** 60 s per transmission, beacon period >= 10 s.
6. **Occupied-bandwidth check:** baud/deviation that would exceed the band or the 25 kHz
   class is refused.

The firmware is open source, so these are safety defaults, not access control. Their job is
to make the legal path the easy path and to stop mistakes.

Out of scope, permanently: real satellite frequencies, free-tune TX, jamming modes, replay
of captured third-party signals, distress-beacon formats.

## 6. Verification model

- `satcore`: the framing/FEC/CRC/scrambler code is a plain C++ library, compiled both into
  the app and on a PC. PC unit tests compare its output **byte for byte** with vectors
  from RFCore (`features/synthetic.py`, `protocols/*`). RFCore decodes what `satcore` encodes.
- The modulator is verified by loopback: HackRF -> attenuator -> RTL-SDR -> SigMF ->
  `rfcore analyze` -> verdict against the truth log (PLAN Track A harness).
- A profile is "supported" only when its OTA capture decodes to the sent payload in 10 of
  10 cable passes.

## 7. Open design questions

1. Fit: `satcore` + UI in 32 kB (always on HackRF One, see section 1). Fallbacks: move
   FEC to the M4 image; split into two apps (AX.25 family / CCSDS family); load RS/LDPC
   tables from SD.
2. LDPC on device or only as precomputed frames from the PC?
3. Upstream: submit to mayhem-firmware (visibility, maintenance by the community) or keep a
   fork (freedom to add guard rails our way)? Upstream marks risky apps `tier 0`.
4. Receive side on the device: a companion "SatModul RX" (AX.25/CCSDS monitor) is attractive
   for a two-PortaPack demo, but it is a second project. Not before v2.
