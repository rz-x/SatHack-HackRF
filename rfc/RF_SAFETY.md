# RF Safety and Legal Base

Status: draft A0.1 (2026-11-15). Companion to `PLAN.md` (Track A, phase A0) and `SPEC.md`
section 5 (region table). Working language: English.

SatModul is a **lab tool**. The safe path is the default path: transmit into a cable or a
dummy load, never into the air, unless the operator deliberately selects bench mode and
stays inside the region table.

## 1. Cable-first policy

1. **Default mode is `CABLE`** (HackRF -> 60-70 dB fixed attenuation -> receiver). No
   intentional emission leaves the enclosure; the only radiated path is incidental leakage.
2. The app may never transmit with an antenna attached while in `CABLE` mode: the UI warns,
   and the mode is part of the truth log so a mismatch is visible on review.
3. Antenna mode (`BENCH`) is an explicit, per-session choice with a 1 s confirmation
   screen (frequency, estimated ERP, airtime - SPEC section 4).
4. Dummy load before antenna: first TX of any new profile or gain setting happens into a
   50 ohm dummy load, checked with the RTL-SDR at 1 m distance for leakage.

### Attenuator budget (cable loopback)

- HackRF One max output at 433 MHz with max TX gain is of the order of +5..+10 dBm
  (measured per band in A0.5; the table there is authoritative).
- RTL-SDR max input before damage is about +10 dBm at the input (front-end saturates far
  earlier); the safe bench target at the RX input is **-40..-20 dBm**.
- Budget: TX out (+10 dBm worst case) -> **60 dB total fixed attenuation** (e.g. 30 + 20 +
  10 dB pads) -> RX input (-50..-20 dBm). Cable loss adds a few dB of margin.
- Start the calibration sweeps (A0.5) at minimum TX gain and increase in 6 dB steps while
  the receiver sees the signal cleanly; never "try max gain into the dongle".

## 2. Antenna policy (bench mode)

- Bench antenna only: the small supplied whip or a shorter one, receiver on the same
  bench, room-scale path (1-3 m).
- Power cap 1 mW ERP in every region - below every row of the region table
  (`SPEC.md` section 5), and free of the duty-cycle limit in `EU433-LP`.
- No high-gain antennas, no outdoor antennas, no amplifiers, no transmission to a
  distant building, car or drone. If the signal is readable across the street, the setup
  is wrong.
- No transmission on real satellite frequencies - ever. The deny list
  (`SPEC.md` section 5, guard rail 2) hard-codes the satellite and protected bands; the
  `HAM70` opt-in excludes 435-438 MHz and requires a callsign + periodic ID.

## 3. Region table - verification status and citations

**The limits below are a research summary, not legal advice.** A licence exemption in the
cited rules applies to conformant (certified) short-range devices; a HackRF is test
equipment without such certification, so operating it radiated is a grey area everywhere.
The safe default is cable. The user is responsible for the emission.

Verification per row (plan A0.1: every row verified against the current edition of the
source, or the row ships disabled in the firmware):

| Region | Band / limit | Source to verify | Status |
| --- | --- | --- | --- |
| EU433 | 433.05-434.79 MHz, 10 mW ERP, duty <= 10 % | ERC Recommendation 70-03, Annex 1, item g1 (current edition, CEPT) | CHECKED against the March 2024 edition |
| EU433-LP | same band, 1 mW ERP, no duty limit | ERC 70-03 Annex 1, item g2 | CHECKED against the March 2024 edition |
| EU433-NB | 434.04-434.79 MHz, 10 mW ERP, <= 25 kHz | ERC 70-03 Annex 1, item g3 | CHECKED against the March 2024 edition |
| EU868 | 868.0-868.6 MHz, 25 mW ERP, duty <= 1 % | ERC 70-03 Annex 1, item h1.5 | CHECKED against the March 2024 edition |
| EU869 | 869.4-869.65 MHz, 500 mW ERP (app cap 10 mW) | ERC 70-03 Annex 1, item h3 (sub-band 869.4-869.65) | SECONDARY SOURCES - verify before enabling |
| US915 | 902-928 MHz, 50 mV/m at 3 m (= 0.75 mW EIRP), any modulation | 47 CFR 15.249(a) | CHECKED 2026-11-16 (LII copy of the CFR; ecfr.gov blocks scripted access) |
| US2400 | 2400-2483.5 MHz, 50 mV/m at 3 m | 47 CFR 15.249(a) | CHECKED 2026-11-16 |
| US433 | 433.05-434.79 MHz, 4400 uV/m at 3 m (= 5.8 uW EIRP); each TX <= 1 s, silence >= 30 x TX and >= 10 s; bandwidth <= 0.25 % | 47 CFR 15.231(e), (c) | CHECKED 2026-11-16 |
| CA915 | 902-928 MHz, 50 mV/m at 3 m | ISED RSS-210 Issue 11 (2024-06-25), B.10, table B2 | CHECKED 2026-11-16 against the ISED PDF |
| CA2400 | 2400-2483.5 MHz, 50 mV/m at 3 m | RSS-210 Issue 11, B.10, table B2 | CHECKED 2026-11-16 |
| CA433 | 433.05-434.79 MHz, same numbers as US433 | RSS-210 Issue 11, A.1.4, A.1.5, table A2 | CHECKED 2026-11-16 |
| AU915 | 915-928 MHz, digital modulation classes | ACMA LIPD class licence (current) | SECONDARY SOURCES - verify before enabling |
| AU433 | 433.05-434.79 MHz, 25 mW EIRP | ACMA LIPD class licence | FROM MEMORY - verify before enabling |
| JP920 | 920.5-923.5 MHz, 1/20/250 mW, carrier sense mandatory | ARIB STD-T108 | SECONDARY SOURCES; app has no LBT -> cable only, ships disabled |
| IN865 | 865-867 MHz, 1 W ERP | WPC / GSR india notification | SECONDARY SOURCES - verify before enabling |
| HAM70 | 430-440 minus 435-438 MHz, per amateur licence | national amateur licence conditions | OPT-IN, needs callsign + ID; TEST tab disabled |
| CABLE | region bands, app LOW power into attenuator | n/a (no emission) | always available |

Notes:

- ERC 70-03 is re-issued with amendments; verify the **current** edition at
  <https://www.ecodocdb.cept.org> (document ERC/REC 70-03), not a cached copy.
- 47 CFR parts are checked at <https://www.ecfr.gov> (parts 15.231, 15.249). Canada:
  RSS-210 at <https://ised-isde.canada.ca> (current: Issue 11).
- US / Canada limits are field strengths, not powers. Conversion used in the table:
  EIRP = (E x 3 m)^2 / 30, so 50 mV/m is 0.75 mW EIRP (0.45 mW ERP) and 4400 uV/m is
  5.8 uW EIRP. Both are far below the 1 mW bench cap, so in these regions the cap that
  counts is the region row, and only a measured output-power table (A0.5) can show that
  a given gain setting meets it. Until then: cable, or TX gain 0 with a small antenna.
- 433 MHz in the US and Canada is not a general data band. 15.231(a) / RSS-210 A.1.2 allow
  control signals only; "any type of operation" needs paragraph (e) / A.1.5, which is what
  the `US433` / `CA433` rows implement (1 s bursts, long silence, lower field strength).
- The US 15.247 / RSS-247 rules (up to 1 W) need frequency hopping or >= 500 kHz digital
  modulation. None of our waveforms qualify, so they are not in the table.
- National tables inside CEPT differ (per-country implementations of 70-03); the Polish
  implementation for 433/868 (UKE / rozporzadzenie DSA-WB) allows the CEPT limits without
  individual notification. Verify the current Polish regulation before bench work in PL.
- National rules may forbid operation where the device lacks certification even when the
  band and power fit - the risk statement below covers this.

**Risk statement (cite in the app's first-start screen):** the HackRF is not a certified
short-range device. Radiated operation is at the operator's own responsibility; SatModul
caps power at 1 mW ERP and locks bands to make the legal path the easy path, but cannot
make the device conformant.

## 4. Duty cycle and airtime

- The firmware enforces a rolling 1 h duty-cycle window per region and an airtime cap of
  60 s per transmission with a beacon period >= 10 s (SPEC section 5, guard rails 4-5).
- Bench discipline: prefer `TX ONCE` over `BEACON` while profiling; run beacons only for
  a defined test with a defined stop.

## 5. Failure reporting

Any unintended emission (wrong band, wrong gain, missing attenuator) is written to the
lab log (`docs/lab/`) with the cause - the truth log plus the operator note. Near misses
feed the guard-rail tests (`tx_guard` unit tests, phase B1.4).
