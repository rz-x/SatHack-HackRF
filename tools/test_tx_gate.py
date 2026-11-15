#!/usr/bin/env python3
"""Refusal tests for the SatHack TX gate (PLAN A0.2).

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
expect_allow("bench 434.5 EU433 1 mW (below cap)", lambda: tx_gate(434_500_000, "EU433", "BENCH", erp_mw=1.0, table=TABLE))

# --- band / region refusals ---
expect_refuse("446 MHz outside EU433-LP", lambda: tx_gate(446_000_000, "EU433-LP", "CABLE", table=TABLE))
expect_refuse("unknown region", lambda: tx_gate(433_920_000, "XX000", "CABLE", table=TABLE))
expect_refuse("US433 ships disabled", lambda: tx_gate(433_920_000, "US433", "BENCH", table=TABLE))
expect_refuse("US915 not verified", lambda: tx_gate(915_000_000, "US915", "CABLE", table=TABLE))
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
expect_refuse("bench 1.5 mW in EU433 (cap min(region,1))", lambda: tx_gate(434_500_000, "EU433", "BENCH", erp_mw=1.5, table=TABLE))
expect_refuse("EU868 duty 2% > 1%", lambda: tx_gate(868_300_000, "EU868", "CABLE", duty_pct_1h=2.0, table=TABLE))
expect_refuse("airtime 90 s > 60 s cap", lambda: tx_gate(433_920_000, "EU433-LP", "CABLE", airtime_s=90.0, table=TABLE))

# --- bandwidth class ---
expect_refuse("EU433-NB 100 kHz bandwidth", lambda: tx_gate(434_500_000, "EU433-NB", "CABLE", bw_hz=100_000, table=TABLE))
expect_allow("EU433-NB 20 kHz bandwidth", lambda: tx_gate(434_500_000, "EU433-NB", "CABLE", bw_hz=20_000, table=TABLE))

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
