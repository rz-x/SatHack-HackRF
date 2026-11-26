#!/usr/bin/env python3
"""B0.4 size budget: compile satcore for Cortex-M0 and print its flash cost.

1. Runs the host test (correctness gate).
2. Compiles satcore.cpp with arm-none-eabi-g++ (M0 flags, -Os) in the
   `portapack-dev` container and prints the size of the object file.
The result goes to docs/adr/ADR-007_size_budget.md. Run from any directory.
"""
import re
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
APP_REL = "firmware/application/external/satmodul"
DOCKER = ["docker", "run", "--rm", "-v", f"{REPO}:/havoc", "-u", "1000:1000",
          "--entrypoint", "bash", "portapack-dev", "-c"]

CMD = f"""
set -e
cd /havoc
arm-none-eabi-g++ -std=c++17 -mcpu=cortex-m0 -mthumb -Os -fno-exceptions -fno-rtti \\
  -ffunction-sections -fdata-sections -I {APP_REL} \\
  -c {APP_REL}/satcore.cpp -o /tmp/satcore.o
arm-none-eabi-size /tmp/satcore.o
"""


def main() -> int:
    r = subprocess.run(["python3", str(REPO / APP_REL / "satcore_host_test.py")],
                       capture_output=True, text=True)
    print(r.stdout)
    if r.returncode != 0:
        print(r.stderr)
        print("FUNCTIONAL TEST FAILED - not recording the size budget")
        return 1

    r2 = subprocess.run(DOCKER + [CMD], capture_output=True, text=True)
    print(r2.stdout)
    if r2.returncode != 0:
        print(r2.stderr)
        return 1

    # arm-none-eabi-size (Berkeley format): "text data bss dec hex filename"
    m = re.search(r"^\s*(\d+)\s+(\d+)\s+(\d+)\s+\d+\s+[0-9a-f]+\s+\S*satcore\.o", r2.stdout, re.M)
    if not m:
        print("could not parse the size output")
        return 1
    flash = int(m.group(1)) + int(m.group(2))
    budget = 32 * 1024
    print("SATMODUL M0 SIZE BUDGET (B0.4)")
    print(f"  satcore text+data: {flash} B")
    print(f"  external app budget: {budget} B")
    print(f"  remaining: {budget - flash} B")
    print(f"  satcore share: {100 * flash / budget:.1f}%")
    return 0


if __name__ == "__main__":
    sys.exit(main())
