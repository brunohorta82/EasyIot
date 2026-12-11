#!/usr/bin/env python3
"""Run every tools/test_*.py on the host and exit non-zero if any of them fails.

Each script runs on its own, the way a developer runs it, so a script that
reports FAILED but still exits 0 (test_cloud_outage_resilience.py did, through
unittest.main(exit=False)) is caught here as well: a run only passes when the
exit code is 0 and unittest did not print a FAILED summary.

Usage: python3 tools/run_host_tests.py [-v] [name-filter ...]
"""

from __future__ import annotations

import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FAILED_SUMMARY = re.compile(r"^FAILED \(", re.MULTILINE)
RAN = re.compile(r"^Ran (\d+) tests?", re.MULTILINE)


def main(argv: list[str]) -> int:
    verbose = "-v" in argv
    filters = [arg for arg in argv if arg != "-v"]
    scripts = sorted((ROOT / "tools").glob("test_*.py"))
    if filters:
        scripts = [s for s in scripts if any(f in s.name for f in filters)]
    if not scripts:
        print("no test scripts matched")
        return 1

    failed: list[str] = []
    total = 0
    for script in scripts:
        started = time.monotonic()
        result = subprocess.run(
            [sys.executable, "-B", str(script)],
            cwd=ROOT,
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        )
        output = result.stdout or ""
        ran = RAN.findall(output)
        count = int(ran[-1]) if ran else 0
        total += count
        bad = result.returncode != 0 or FAILED_SUMMARY.search(output) is not None
        if result.returncode == 0 and FAILED_SUMMARY.search(output):
            output += "\n[run_host_tests] the script printed FAILED but exited 0\n"
        status = "FAIL" if bad else "ok"
        print(f"{status:4} {script.name} ({count} tests, {time.monotonic() - started:.1f}s)", flush=True)
        if bad:
            failed.append(script.name)
        if bad or verbose:
            print(output.rstrip(), flush=True)

    print(f"\n{len(scripts)} scripts, {total} tests, {len(failed)} failed script(s)")
    for name in failed:
        print(f"  - {name}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
