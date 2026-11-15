#!/usr/bin/env python3
"""B0.4 size-budget spike: compile satcore for Cortex-M0 and record bytes.

Builds a minimal ELF linking satcore.cpp with arm-none-eabi-gcc (M0 flags
matching the Mayhem external-app region) and prints the per-section sizes.
Run from the repo root. Results land in docs/adr/ADR-007_size_budget.md.
"""
import re
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
APP = REPO / "firmware" / "application" / "external" / "sathack"
DOCKER = ["docker", "run", "--rm", "-v", f"{REPO}:/havoc", "-u", "1000:1000", "portapack-dev"]

CMD = """
cd /havoc && arm-none-eabi-gcc -mcpu=cortex-m0 -mthumb -Os -ffunction-sections -fdata-sections \\
  -c firmware/application/external/sathack/satcore.cpp -o /tmp/satcore.o \\
  -I firmware/application/external/sathack && \\
arm-none-eabi-gcc -mcpu=cortex-m0 -mthumb -Os -ffunction-sections -fdata-sections \\
  -c firmware/application/external/sathack/satcore_host_test.cpp -o /tmp/test.o \\
  -I firmware/application/external/sathack && \\
arm-none-eabi-gcc -mcpu=cortex-m0 -mthumb -nostdlib -Wl,--gc-sections -Wl,--print-memory-usage \\
  /tmp/satcore.o /tmp/test.o -o /tmp/satcore_test.elf -lgcc && \\
arm-none-eabi-size -A /tmp/satcore_test.elf
"""


def main() -> int:
    # host-side functional test first (correctness gate)
    r = subprocess.run(
        ["python3", str(APP / "satcore_host_test.py")],
        capture_output=True, text=True)
    print(r.stdout)
    if r.returncode != 0:
        print(r.stderr)
        print("FUNCTIONAL TEST FAILED - not recording size budget")
        return 1

    # M0 size measurement in the build container
    r2 = subprocess.run(DOCKER + ["bash", "-c", CMD], capture_output=True, text=True)
    print(r2.stdout)
    if r2.returncode != 0:
        print(r2.stderr)
        return 1

    # parse "text" (flash) total
    m = re.search(r"^text\s+(\d+)", r2.stdout, re.M)
    if not m:
        print("could not parse size output")
        return 1
    text = int(m.group(1))
    budget = 32 * 1024
    print(f"\nSATHACK M0 SIZE BUDGET (B0.4)")
    print(f"  satcore text+data: {text} B")
    print(f"  external app budget: {budget} B")
    print(f"  remaining for UI v1 + proc handshake: {budget - text} B")
    print(f"  satcore share: {100 * text / budget:.1f}%")
    return 0


if __name__ == "__main__":
    sys.exit(main())
