#!/usr/bin/env python3
"""band_check.py - SatHack frequency whitelist gate (PLAN A0.2).

Exit codes:
  0 - the (frequency, region, mode) combination is allowed
  1 - refused (band, power, bandwidth, duty or region problem); reason printed

Every TX path (PC: tx.py; firmware: tx_guard, via the generated C header) checks
against the same data file: rfc/regions.json.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

REGIONS_JSON = Path(__file__).resolve().parent.parent / "rfc" / "regions.json"


def load_table(path: Path = REGIONS_JSON) -> dict:
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def _in_bands(hz: float, bands: list[dict]) -> bool:
    return any(b["lo_hz"] <= hz <= b["hi_hz"] for b in bands)


def _in_deny(hz: float, deny: list[dict]) -> dict | None:
    for d in deny:
        if d["lo_hz"] <= hz <= d["hi_hz"]:
            return d
    return None


def check(
    freq_hz: float,
    region_id: str,
    table: dict,
    mode: str = "CABLE",
    erp_mw: float | None = None,
    bw_hz: float | None = None,
) -> tuple[bool, str]:
    """True + '' when allowed; False + reason when refused."""
    regions = {r["id"]: r for r in table["regions"]}
    if region_id not in regions:
        return False, f"unknown region '{region_id}'"
    region = regions[region_id]

    if not region["verified"]:
        return False, f"region '{region_id}' is not verified (ships disabled until A0.1 verification)"
    if mode == "BENCH" and not region["enabled"]:
        return False, f"region '{region_id}' is disabled for antenna use"
    if mode not in ("CABLE", "BENCH"):
        return False, f"unknown mode '{mode}'"

    deny = _in_deny(freq_hz, table["deny_list"])
    if deny is not None:
        return False, f"frequency {freq_hz/1e6:.6f} MHz is DENIED: {deny['why']}"

    if not _in_bands(freq_hz, region["bands"]):
        return False, f"frequency {freq_hz/1e6:.6f} MHz outside region '{region_id}' bands"

    cap = region["max_erp_mw"]
    if erp_mw is not None:
        # bench cap: never above 1 mW ERP even if the region row allows more
        bench_cap = min(cap, table["power_cap_mw_erp"]) if mode == "BENCH" else cap
        if erp_mw > bench_cap + 1e-9:
            return False, f"ERP {erp_mw} mW above cap {bench_cap} mW (region {region_id}, mode {mode})"
    if bw_hz is not None and region.get("max_bw_hz") and bw_hz > region["max_bw_hz"]:
        return False, f"occupied bandwidth {bw_hz} Hz above class limit {region['max_bw_hz']} Hz"

    if region.get("needs_callsign") and mode == "BENCH":
        return False, f"region '{region_id}' needs a callsign (amateur licence); not checked here"
    return True, ""


def main() -> int:
    ap = argparse.ArgumentParser(description="SatHack band check (exit 0 allowed / 1 refused)")
    ap.add_argument("--freq", required=True, type=float, help="TX frequency in Hz")
    ap.add_argument("--region", required=True, help="region id from rfc/regions.json")
    ap.add_argument("--mode", default="CABLE", choices=["CABLE", "BENCH"])
    ap.add_argument("--erp-mw", type=float, default=None, help="planned ERP in mW")
    ap.add_argument("--bw-hz", type=float, default=None, help="occupied bandwidth in Hz")
    args = ap.parse_args()

    table = load_table()
    ok, reason = check(args.freq, args.region, table, args.mode, args.erp_mw, args.bw_hz)
    if ok:
        print(f"ALLOW {args.freq/1e6:.6f} MHz region={args.region} mode={args.mode}")
        return 0
    print(f"REFUSE: {reason}", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
