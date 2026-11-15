#!/usr/bin/env python3
"""tx.py - the ONLY caller of hackrf_transfer on the PC (PLAN A0.2, ADR-003).

Every TX request goes through tx_gate() first; the gate refuses anything the
band whitelist does not allow. hackrf_transfer itself is executed only when the
gate passes. Tests: tools/test_tx_gate.py.
"""
from __future__ import annotations

import json
import subprocess
import time
from pathlib import Path

from band_check import check, load_table

TRUTH_LOG = Path("/SATHACK/LOG")  # device SD layout; PC runs log to --log-dir


class TxRefused(Exception):
    pass


def tx_gate(
    freq_hz: float,
    region_id: str,
    mode: str,
    erp_mw: float | None = None,
    bw_hz: float | None = None,
    duty_pct_1h: float | None = None,
    airtime_s: float | None = None,
    table: dict | None = None,
) -> dict:
    """Full gate: band check + duty-cycle + airtime caps. Raises TxRefused."""
    table = table or load_table()
    ok, reason = check(freq_hz, region_id, table, mode, erp_mw, bw_hz)
    if not ok:
        raise TxRefused(reason)

    regions = {r["id"]: r for r in table["regions"]}
    region = regions[region_id]

    limit = region.get("duty_pct")
    if duty_pct_1h is not None and limit is not None and duty_pct_1h > limit:
        raise TxRefused(f"duty cycle {duty_pct_1h:.2f}%/1h above region limit {limit}%")

    if airtime_s is not None and airtime_s > 60.0:
        raise TxRefused(f"airtime {airtime_s:.1f} s above the 60 s cap")

    return {"freq_hz": freq_hz, "region": region_id, "mode": mode, "allowed": True}


def tx(
    freq_hz: float,
    region_id: str,
    iq_file: Path,
    mode: str = "CABLE",
    gain_db: int = 0,
    erp_mw: float | None = None,
    airtime_s: float | None = None,
    extra_hackrf_args: list[str] | None = None,
    log_dir: Path | None = None,
) -> int:
    """Gate, then run hackrf_transfer -t. Returns the exit code."""
    gate = tx_gate(freq_hz, region_id, mode, erp_mw=erp_mw, airtime_s=airtime_s)
    cmd = [
        "hackrf_transfer",
        "-t", str(iq_file),
        "-f", str(int(freq_hz)),
        "-a", "1" if gain_db > 0 else "0",
        "-l", str(max(0, min(32, gain_db))),  # lna
        "-x", str(max(0, min(47, gain_db))),  # vga/tx
        "-s", "2000000",
    ] + (extra_hackrf_args or [])
    print("TX gate passed:", json.dumps(gate), "\n$ ", " ".join(cmd))
    if log_dir is not None:
        log_dir.mkdir(parents=True, exist_ok=True)
        (log_dir / f"tx_{int(time.time())}.json").write_text(json.dumps(gate | {"iq": str(iq_file)}))
    return subprocess.run(cmd, check=False).returncode


if __name__ == "__main__":
    import argparse

    ap = argparse.ArgumentParser(description="SatHack gated TX (only path to hackrf_transfer)")
    ap.add_argument("iq_file", type=Path)
    ap.add_argument("--freq", required=True, type=float, help="Hz")
    ap.add_argument("--region", required=True)
    ap.add_argument("--mode", default="CABLE", choices=["CABLE", "BENCH"])
    ap.add_argument("--gain-db", type=int, default=0)
    ap.add_argument("--erp-mw", type=float, default=None)
    ap.add_argument("--airtime-s", type=float, default=None)
    args = ap.parse_args()
    try:
        raise SystemExit(
            tx(args.freq, args.region, args.iq_file, args.mode,
               args.gain_db, args.erp_mw, args.airtime_s)
        )
    except TxRefused as e:
        print(f"TX REFUSED: {e}")
        raise SystemExit(1)
