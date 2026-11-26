#!/usr/bin/env python3
"""Refusal tests for the SatModul TX gate (PLAN A0.2).

Run: python3 tools/test_tx_gate.py  (prints PASS/FAIL per case, exit 1 on any fail)
These run on the PC with no hardware; hackrf_transfer is never invoked.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))

from band_check import check, load_table
from tx import TxRefused, tx_gate

TABLE = load_table()
FAILURES: list[str] = []


def expect_refuse(desc: str, fn) -> None:
    try:
        fn()
    except TxRefused as e:
        print(f"PASS (refused) {desc}: {e}")
        return
    print(f"FAIL {desc}: gate allowed the request")
    FAILURES.append(desc)


def expect_allow(desc: str, fn) -> None:
    try:
        fn()
        print(f"PASS (allowed) {desc}")
    except TxRefused as e:
        print(f"FAIL {desc}: refused: {e}")
        FAILURES.append(desc)


# --- allowed ---
expect_allow("cable 433.92 EU433-LP", lambda: tx_gate(433_920_000, "EU433-LP", "CABLE", table=TABLE))
expect_allow("cable 868.3 EU868", lambda: tx_gate(868_300_000, "EU868", "CABLE", table=TABLE))
expect_allow("bench 433.92 EU433-LP 1 mW", lambda: tx_gate(433_920_000, "EU433-LP", "BENCH", erp_mw=1.0, table=TABLE))
expect_refuse("bench in EU433: disabled, EU433-LP covers it at 1 mW", lambda: tx_gate(434_500_000, "EU433", "BENCH", erp_mw=1.0, duty_pct_1h=5.0, table=TABLE))

# --- band / region refusals ---
expect_refuse("446 MHz outside EU433-LP", lambda: tx_gate(446_000_000, "EU433-LP", "CABLE", table=TABLE))
expect_refuse("unknown region", lambda: tx_gate(433_920_000, "XX000", "CABLE", table=TABLE))
# --- US / Canada (47 CFR 15.249, 15.231(e); RSS-210 B.10, A.1.5) ---
expect_allow("US915 bench 0.4 mW", lambda: tx_gate(915_000_000, "US915", "BENCH", erp_mw=0.4, table=TABLE))
expect_refuse("US915 bench 0.5 mW above 0.45 mW ERP", lambda: tx_gate(915_000_000, "US915", "BENCH", erp_mw=0.5, table=TABLE))
expect_allow("US2400 bench 2440 MHz", lambda: tx_gate(2_440_000_000, "US2400", "BENCH", erp_mw=0.1, table=TABLE))
expect_refuse("US2400 2483.4 MHz with 1 MHz: edge in restricted 2483.5-2500",
              lambda: tx_gate(2_483_400_000, "US2400", "CABLE", bw_hz=1_000_000, table=TABLE))
expect_allow("CA915 bench", lambda: tx_gate(915_000_000, "CA915", "BENCH", erp_mw=0.4, table=TABLE))
expect_allow("US433 0.8 s at 0.003 mW", lambda: tx_gate(433_920_000, "US433", "BENCH", erp_mw=0.003, airtime_s=0.8, table=TABLE))
expect_refuse("US433 0.01 mW above 0.0035 mW ERP", lambda: tx_gate(433_920_000, "US433", "BENCH", erp_mw=0.01, airtime_s=0.5, table=TABLE))
expect_refuse("US433 1.2 s above the 1 s limit", lambda: tx_gate(433_920_000, "US433", "CABLE", airtime_s=1.2, table=TABLE))
expect_refuse("US433 without an airtime", lambda: tx_gate(433_920_000, "US433", "CABLE", table=TABLE))
expect_refuse("CA433 1.5 s above the 1 s limit", lambda: tx_gate(433_920_000, "CA433", "CABLE", airtime_s=1.5, table=TABLE))
last = {"region": "US433", "start_s": 1000.0, "airtime_s": 0.5}
expect_refuse("US433 second TX 5 s later: 10 s gap", lambda: tx_gate(433_920_000, "US433", "CABLE", airtime_s=0.5, last_tx=last, now_s=1005.5, table=TABLE))
expect_refuse("US433 second TX 10 s after the end: gap is 30 x 0.5 = 15 s", lambda: tx_gate(433_920_000, "US433", "CABLE", airtime_s=0.5, last_tx=last, now_s=1010.5, table=TABLE))
expect_allow("US433 second TX 15 s after the end", lambda: tx_gate(433_920_000, "US433", "CABLE", airtime_s=0.5, last_tx=last, now_s=1015.5, table=TABLE))
expect_allow("US433 0.2 s TXs: minimum gap 10 s", lambda: tx_gate(433_920_000, "US433", "CABLE", airtime_s=0.2, last_tx={"region": "US433", "start_s": 1000.0, "airtime_s": 0.2}, now_s=1010.2, table=TABLE))
expect_refuse("US433 0.9 s TX: gap 30 x 0.9 = 27 s", lambda: tx_gate(433_920_000, "US433", "CABLE", airtime_s=0.9, last_tx=last, now_s=1020.0, table=TABLE))
expect_allow("US433 gap does not apply after a TX in another region", lambda: tx_gate(433_920_000, "US433", "CABLE", airtime_s=0.5, last_tx={"region": "EU433-LP", "start_s": 1000.0, "airtime_s": 0.5}, now_s=1001.0, table=TABLE))
expect_refuse("AU915 not verified", lambda: tx_gate(915_000_000, "AU915", "CABLE", table=TABLE))
expect_refuse("JP920 not verified", lambda: tx_gate(922_000_000, "JP920", "CABLE", table=TABLE))

# --- deny list (hard, wins over everything) ---
expect_refuse("406.04 MHz COSPAS-SARSAT", lambda: tx_gate(406_040_000, "EU433-LP", "CABLE", table=TABLE))
expect_refuse("137.5 MHz NOAA downlink", lambda: tx_gate(137_500_000, "EU433-LP", "CABLE", table=TABLE))
expect_refuse("436.5 MHz amateur satellite", lambda: tx_gate(436_500_000, "EU433-LP", "CABLE", table=TABLE))
expect_refuse("1575.42 MHz GNSS L1", lambda: tx_gate(1_575_420_000, "EU433-LP", "CABLE", table=TABLE))
expect_refuse("2225 MHz S-band TT&C", lambda: tx_gate(2_225_000_000, "EU433-LP", "CABLE", table=TABLE))
expect_refuse("denied freq even in CABLE", lambda: tx_gate(406_050_000, "CABLE", "CABLE", table=TABLE))

# --- power / duty / airtime ---
expect_refuse("bench 10 mW above 1 mW cap", lambda: tx_gate(433_920_000, "EU433-LP", "BENCH", erp_mw=10.0, table=TABLE))
expect_refuse("bench 1.5 mW in EU433-LP above the 1 mW cap", lambda: tx_gate(434_500_000, "EU433-LP", "BENCH", erp_mw=1.5, table=TABLE))
expect_refuse("EU868 duty 2% > 1%", lambda: tx_gate(868_300_000, "EU868", "CABLE", duty_pct_1h=2.0, table=TABLE))
expect_refuse("airtime 90 s > 60 s cap", lambda: tx_gate(433_920_000, "EU433-LP", "CABLE", airtime_s=90.0, table=TABLE))

# --- bandwidth class ---
expect_refuse("EU433-NB 100 kHz bandwidth", lambda: tx_gate(434_500_000, "EU433-NB", "CABLE", bw_hz=100_000, table=TABLE))
expect_allow("EU433-NB 20 kHz bandwidth", lambda: tx_gate(434_500_000, "EU433-NB", "CABLE", bw_hz=20_000, table=TABLE))

# --- occupied bandwidth at the band edge and near the deny list ---
expect_refuse("433.055 MHz with 20 kHz: lower edge outside the band",
              lambda: tx_gate(433_055_000, "EU433-LP", "CABLE", bw_hz=20_000, table=TABLE))
expect_allow("433.060 MHz with 20 kHz: edge exactly on the band limit",
             lambda: tx_gate(433_060_000, "EU433-LP", "CABLE", bw_hz=20_000, table=TABLE))
expect_refuse("434.785 MHz with 20 kHz: upper edge outside the band",
              lambda: tx_gate(434_785_000, "EU433-LP", "CABLE", bw_hz=20_000, table=TABLE))
expect_refuse("1227.6 MHz GNSS L2", lambda: tx_gate(1_227_600_000, "CABLE", "CABLE", table=TABLE))
expect_refuse("1176.45 MHz GNSS L5", lambda: tx_gate(1_176_450_000, "CABLE", "CABLE", table=TABLE))

# --- power: no silent default, gain cap, amplifier ---
expect_refuse("bench without a planned ERP", lambda: tx_gate(433_920_000, "EU433-LP", "BENCH", table=TABLE))
expect_refuse("bench in the CABLE region", lambda: tx_gate(433_920_000, "CABLE", "BENCH", erp_mw=0.5, table=TABLE))
from band_check import tx_gain_cap_db

REG = {r["id"]: r for r in TABLE["regions"]}
for rid, want in (("EU433-LP", 37), ("EU868", 37), ("US915", 33), ("US433", 12), ("CABLE", 37)):
    got = tx_gain_cap_db(REG[rid], TABLE["power_cap_mw_erp"])
    print(("PASS" if got == want else "FAIL") + f" gain cap {rid} = {got} dB (want {want})")
    if got != want:
        FAILURES.append(f"gain cap {rid}")
expect_refuse("EU433-LP gain 38 dB above the 37 dB cap", lambda: tx_gate(433_920_000, "EU433-LP", "CABLE", gain_db=38, table=TABLE))
expect_allow("EU433-LP gain 37 dB at the cap", lambda: tx_gate(433_920_000, "EU433-LP", "CABLE", gain_db=37, table=TABLE))
expect_refuse("US433 gain 13 dB above the 12 dB cap", lambda: tx_gate(433_920_000, "US433", "CABLE", gain_db=13, airtime_s=0.5, table=TABLE))
expect_refuse("negative gain", lambda: tx_gate(433_920_000, "EU433-LP", "CABLE", gain_db=-1, table=TABLE))
expect_refuse("bench EU868 without a planned duty cycle",
              lambda: tx_gate(868_300_000, "EU868", "BENCH", erp_mw=1.0, table=TABLE))
expect_allow("bench EU868 duty 0.5 %",
             lambda: tx_gate(868_300_000, "EU868", "BENCH", erp_mw=1.0, duty_pct_1h=0.5, table=TABLE))

# --- command line: amplifier always off, explicit sample count ---
import tempfile

import tx as tx_module

cmd = tx_module.build_command(433_920_000, Path("x.iq"), 30, 1000)
if cmd[cmd.index("-a") + 1] != "0" or "-n" not in cmd or cmd[cmd.index("-x") + 1] != "30":
    print(f"FAIL command line: {cmd}")
    FAILURES.append("command line")
else:
    print("PASS command line: -a 0, -x 30, -n present")

with tempfile.TemporaryDirectory() as td:
    long_iq = Path(td) / "long.iq"
    with open(long_iq, "wb") as f:
        f.truncate(2 * tx_module.SAMPLE_RATE_HZ * 61)  # 61 s, sparse file
    expect_refuse("61 s IQ file: airtime from the file size",
                  lambda: tx_module.tx(433_920_000, "EU433-LP", long_iq))
    expect_refuse("missing IQ file", lambda: tx_module.tx(433_920_000, "EU433-LP", Path(td) / "none.iq"))

# --- low-level check() parity ---
ok, reason = check(406_040_000, "EU433-LP", TABLE, "CABLE")
assert not ok and "DENIED" in reason, reason
ok, reason = check(433_920_000, "EU433-LP", TABLE, "BENCH", erp_mw=1.0)
assert ok, reason

print()
if FAILURES:
    print(f"FAILED: {len(FAILURES)} case(s)")
    sys.exit(1)
print("ALL REFUSAL TESTS PASS")
