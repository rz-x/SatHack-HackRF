#!/usr/bin/env python3
"""tx.py - the ONLY caller of hackrf_transfer on the PC (PLAN A0.2, ADR-003).

Every TX request goes through tx_gate() first; the gate refuses anything the
band whitelist does not allow. hackrf_transfer itself is executed only when the
gate passes. Tests: tools/test_tx_gate.py.

Fixed safety settings (rfc/RF_SAFETY.md, SPEC section 5):
  - RF amplifier always off (-a 0). No argument turns it on.
  - TX VGA gain limited to TX_VGA_CAP_DB.
  - The airtime comes from the IQ file size, not from a user statement, and
    hackrf_transfer gets an explicit sample count (-n).
  - No pass-through of extra hackrf_transfer arguments.
"""
from __future__ import annotations

import json
import subprocess
import time
from pathlib import Path

from band_check import check, load_table, tx_gain_cap_db

SAMPLE_RATE_HZ = 2_280_000  # same rate as the firmware baseband (proc_satmodul)
AIRTIME_CAP_S = 60.0

# Absolute ceiling; the real cap is per region (band_check.tx_gain_cap_db).
TX_VGA_CAP_DB = 47

# Last transmission (region, start, airtime): for the silent-period rule of
# regions with gap_factor / min_gap_ms (US433, CA433).
STATE_FILE = Path.home() / ".cache" / "satmodul" / "last_tx.json"


class TxRefused(Exception):
    pass


def iq_airtime_s(iq_file: Path, sample_rate_hz: int = SAMPLE_RATE_HZ) -> float:
    """Airtime of an 8-bit IQ file (2 bytes per sample)."""
    return (iq_file.stat().st_size // 2) / sample_rate_hz


def tx_gate(
    freq_hz: float,
    region_id: str,
    mode: str,
    erp_mw: float | None = None,
    bw_hz: float | None = None,
    duty_pct_1h: float | None = None,
    airtime_s: float | None = None,
    gain_db: int = 0,
    table: dict | None = None,
    last_tx: dict | None = None,
    now_s: float | None = None,
) -> dict:
    """Full gate: band check + gain + duty-cycle + airtime caps. Raises TxRefused."""
    table = table or load_table()
    ok, reason = check(freq_hz, region_id, table, mode, erp_mw, bw_hz)
    if not ok:
        raise TxRefused(reason)

    regions = {r["id"]: r for r in table["regions"]}
    region = regions[region_id]

    cap = tx_gain_cap_db(region, table["power_cap_mw_erp"])
    if not 0 <= gain_db <= cap:
        raise TxRefused(f"TX gain {gain_db} dB outside 0..{cap} dB for region {region_id} (RF amp stays off)")

    limit = region.get("duty_pct")
    if limit is not None:
        if mode == "BENCH" and duty_pct_1h is None:
            raise TxRefused(f"region {region_id} has a {limit}% duty-cycle limit; give the planned duty cycle")
        if duty_pct_1h is not None and duty_pct_1h > limit:
            raise TxRefused(f"duty cycle {duty_pct_1h:.2f}%/1h above region limit {limit}%")

    if airtime_s is not None and airtime_s > AIRTIME_CAP_S:
        raise TxRefused(f"airtime {airtime_s:.1f} s above the {AIRTIME_CAP_S:.0f} s cap")

    max_tx_ms = region.get("max_tx_ms")
    if max_tx_ms is not None:
        if airtime_s is None:
            raise TxRefused(f"region {region_id} limits one transmission to {max_tx_ms} ms; give the airtime")
        if airtime_s * 1000 > max_tx_ms:
            raise TxRefused(f"airtime {airtime_s * 1000:.0f} ms above the {max_tx_ms} ms limit of region {region_id}")

    if last_tx is not None and airtime_s is not None:
        wait = gap_wait_s(region, last_tx, airtime_s, now_s)
        if wait > 0:
            raise TxRefused(f"region {region_id} needs a silent period; wait {wait:.1f} s")

    return {
        "freq_hz": freq_hz,
        "region": region_id,
        "mode": mode,
        "gain_db": gain_db,
        "erp_mw": erp_mw,
        "bw_hz": bw_hz,
        "airtime_s": airtime_s,
        "allowed": True,
    }


def gap_wait_s(region: dict, last_tx: dict, airtime_s: float, now_s: float | None = None) -> float:
    """Seconds until the silent period after the last transmission ends (0 = none).

    Silent period = max(gap_factor x airtime, min_gap_ms). The airtime is the
    larger of the last and the planned transmission (conservative reading of
    15.231(e) / RSS-210 A.1.5).
    """
    factor = region.get("gap_factor")
    min_gap_ms = region.get("min_gap_ms")
    if not factor and not min_gap_ms:
        return 0.0
    if last_tx.get("region") != region["id"]:
        return 0.0
    now_s = time.time() if now_s is None else now_s
    longest = max(last_tx["airtime_s"], airtime_s)
    gap = max((factor or 0) * longest, (min_gap_ms or 0) / 1000.0)
    end = last_tx["start_s"] + last_tx["airtime_s"]
    return max(0.0, end + gap - now_s)


def load_last_tx(path: Path = STATE_FILE) -> dict | None:
    try:
        return json.loads(path.read_text())
    except (OSError, ValueError):
        return None


def save_last_tx(region_id: str, start_s: float, airtime_s: float, path: Path = STATE_FILE) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps({"region": region_id, "start_s": start_s, "airtime_s": airtime_s}))


def build_command(freq_hz: float, iq_file: Path, gain_db: int, samples: int) -> list[str]:
    return [
        "hackrf_transfer",
        "-t", str(iq_file),
        "-f", str(int(freq_hz)),
        "-a", "0",  # RF amplifier: always off
        "-x", str(gain_db),
        "-s", str(SAMPLE_RATE_HZ),
        "-n", str(samples),
    ]


def tx(
    freq_hz: float,
    region_id: str,
    iq_file: Path,
    mode: str = "CABLE",
    gain_db: int = 0,
    erp_mw: float | None = None,
    bw_hz: float | None = None,
    duty_pct_1h: float | None = None,
    log_dir: Path | None = None,
) -> int:
    """Gate, then run hackrf_transfer -t. Returns the exit code."""
    if not iq_file.is_file():
        raise TxRefused(f"IQ file '{iq_file}' not found")
    samples = iq_file.stat().st_size // 2
    if samples == 0:
        raise TxRefused(f"IQ file '{iq_file}' is empty")
    airtime_s = iq_airtime_s(iq_file)
    gate = tx_gate(
        freq_hz, region_id, mode,
        erp_mw=erp_mw, bw_hz=bw_hz, duty_pct_1h=duty_pct_1h,
        airtime_s=airtime_s, gain_db=gain_db, last_tx=load_last_tx(),
    )
    cmd = build_command(freq_hz, iq_file, gain_db, samples)
    print("TX gate passed:", json.dumps(gate), "\n$ ", " ".join(cmd))
    if log_dir is not None:
        log_dir.mkdir(parents=True, exist_ok=True)
        (log_dir / f"tx_{int(time.time())}.json").write_text(json.dumps(gate | {"iq": str(iq_file)}))
    save_last_tx(region_id, time.time(), airtime_s)
    return subprocess.run(cmd, check=False).returncode


if __name__ == "__main__":
    import argparse

    ap = argparse.ArgumentParser(description="SatModul gated TX (only path to hackrf_transfer)")
    ap.add_argument("iq_file", type=Path)
    ap.add_argument("--freq", required=True, type=float, help="Hz")
    ap.add_argument("--region", required=True)
    ap.add_argument("--mode", default="CABLE", choices=["CABLE", "BENCH"])
    ap.add_argument("--gain-db", type=int, default=0, help="TX VGA gain; the cap depends on the region")
    ap.add_argument("--erp-mw", type=float, default=None, help="planned ERP; mandatory in BENCH mode")
    ap.add_argument("--bw-hz", type=float, default=None, help="occupied bandwidth")
    ap.add_argument("--duty-pct", type=float, default=None, help="planned duty cycle in 1 h")
    ap.add_argument("--log-dir", type=Path, default=None)
    args = ap.parse_args()
    try:
        raise SystemExit(
            tx(args.freq, args.region, args.iq_file, args.mode, args.gain_db,
               args.erp_mw, args.bw_hz, args.duty_pct, args.log_dir)
        )
    except TxRefused as e:
        print(f"TX REFUSED: {e}")
        raise SystemExit(1)
