#!/usr/bin/env python3
"""Firmware size report for pull requests: image, OTA headroom and static RAM per env.

This file is the one place where the size budgets live. The PR workflow
(.github/workflows/firmware-size.yml) builds every release env twice, once from
the pull request and once from its base, measures both with `measure`, and then
`report` compares them against these budgets.

Budgets (from the «one firmware per flavor» survey, 11 Dec 2026)
-----------------------------------------------------------------

| What                                   | Fails the PR when                    | Warns when                         |
|----------------------------------------|--------------------------------------|------------------------------------|
| ESP32/C3/C6 OTA slot (< 3 MiB)         | headroom < 32 KiB                    | headroom < 64 KiB or < 5 % of slot |
| ESP32/C6 large slot (>= 3 MiB, 8 MB)   | headroom < 256 KiB                   | headroom < 512 KiB                 |
| ESP8266 sketch (1 MB max sketch)       | headroom < 64 KiB                    | headroom < 128 KiB                 |
| ESP8266 static RAM (.data+.rodata+.bss)| grows vs the base branch, or goes    | headroom to the limit < 1 KiB      |
|                                        | over limit_bytes in                  | (today it is ~160-208 B, so this   |
|                                        | tools/esp8266_ram_budgets.json       | warning is expected until the      |
|                                        |                                      | flavor split frees RAM)            |

The ESP8266 RAM rule is "must not grow" rather than an absolute headroom
because the images were already ~208 B from the limit when the report was
introduced: an absolute 1 KiB floor would have blocked every PR from day one.
Once the flavor split frees RAM, tighten it here.

Headroom is measured on the real application .bin against the smallest OTA app
partition of the env's partition CSV (tools/check_app_size.py), not on the
"Flash: x%" PlatformIO prints, which leaves out ~100 KB of .eh_frame and
headers. ESP8266 builds have no partition CSV; their slot is the maximum sketch
size PlatformIO reports for the board. Static RAM is the "RAM: used N bytes"
figure PlatformIO prints; on the ESP8266 it is the same .data+.rodata+.bss sum
that tools/check_ram_budget.py enforces.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import check_app_size  # noqa: E402

KIB = 1024
LARGE_SLOT_BYTES = 3 * 1024 * KIB
OTA_FAIL_BELOW = 32 * KIB
OTA_WARN_BELOW = 64 * KIB
OTA_WARN_BELOW_PCT = 5.0
LARGE_FAIL_BELOW = 256 * KIB
LARGE_WARN_BELOW = 512 * KIB
ESP8266_SKETCH_FAIL_BELOW = 64 * KIB
ESP8266_SKETCH_WARN_BELOW = 128 * KIB
ESP8266_RAM_WARN_BELOW = 1 * KIB
ESP8266_RAM_BUDGETS = ROOT / "tools" / "esp8266_ram_budgets.json"
RELEASE_WORKFLOW = ROOT / ".github" / "workflows" / "firmware-ota.yml"
COMMENT_MARKER = "<!-- easyiot-size-report -->"

RAM_LINE = re.compile(r"^RAM:\s.*\(used (\d+) bytes from (\d+) bytes\)", re.MULTILINE)
FLASH_LINE = re.compile(r"^Flash:\s.*\(used (\d+) bytes from (\d+) bytes\)", re.MULTILINE)
MATRIX_LINE = re.compile(r"^\s*-\s*\{\s*env:\s*([\w.-]+)\s*,.*?chip:\s*([\w-]+)", re.MULTILINE)


# --------------------------------------------------------------------- matrix
def release_matrix(workflow: Path = RELEASE_WORKFLOW) -> list[dict[str, str]]:
    """The envs the release workflow builds, so this report never drifts from it."""
    entries = [{"env": env, "chip": chip} for env, chip in MATRIX_LINE.findall(workflow.read_text())]
    if not entries:
        raise SystemExit(f"no matrix entries found in {workflow}")
    names = {entry["env"] for entry in entries}
    # The ESP8266 images carry the tightest budget of all: always report them,
    # even if the release matrix is ever reshuffled.
    for env in ("ESP8266_RELEASE", "ESP8266-HAN_RELEASE"):
        if env not in names:
            entries.append({"env": env, "chip": "esp8266"})
    return entries


# -------------------------------------------------------------------- measure
def measure(env: str, project_dir: Path, build_log: Path) -> dict:
    log = build_log.read_text(errors="replace")
    result: dict = {"env": env}
    image = check_app_size.application_image(project_dir / ".pio" / "build" / env)
    result["image"] = image.stat().st_size
    checked = check_app_size.check(env, image, project_dir)
    if checked is not None:
        result["slot"] = checked[1]
        result["slot_kind"] = "large" if checked[1] >= LARGE_SLOT_BYTES else "ota"
    else:
        flash = FLASH_LINE.findall(log)
        if not flash:
            raise SystemExit(f"{env}: no partition table and no 'Flash:' line in {build_log}")
        result["slot"] = int(flash[-1][1])
        result["slot_kind"] = "esp8266"
    ram = RAM_LINE.findall(log)
    if not ram:
        raise SystemExit(f"{env}: no 'RAM:' line in {build_log}")
    result["ram"] = int(ram[-1][0])
    return result


# --------------------------------------------------------------------- budget
def ram_limit(env: str) -> int | None:
    document = json.loads(ESP8266_RAM_BUDGETS.read_text())
    entry = document.get("environments", {}).get(env)
    return entry["limit_bytes"] if entry else None


def evaluate(head: dict, base: dict | None) -> tuple[list[str], list[str]]:
    """Return (failures, warnings) for one env."""
    failures: list[str] = []
    warnings: list[str] = []
    headroom = head["slot"] - head["image"]
    kind = head["slot_kind"]
    if kind == "large":
        fail_below, warn_below, warn_pct = LARGE_FAIL_BELOW, LARGE_WARN_BELOW, None
    elif kind == "esp8266":
        fail_below, warn_below, warn_pct = ESP8266_SKETCH_FAIL_BELOW, ESP8266_SKETCH_WARN_BELOW, None
    else:
        fail_below, warn_below, warn_pct = OTA_FAIL_BELOW, OTA_WARN_BELOW, OTA_WARN_BELOW_PCT
    if headroom < 0:
        failures.append(f"image is {-headroom:,} B larger than its slot")
    elif headroom < fail_below:
        failures.append(f"slot headroom {kib(headroom)} < {kib(fail_below)}")
    elif headroom < warn_below or (warn_pct and headroom * 100.0 / head["slot"] < warn_pct):
        warnings.append(f"slot headroom {kib(headroom)} ({pct(headroom, head['slot'])})")

    limit = ram_limit(head["env"]) if kind == "esp8266" else None
    if limit is not None:
        ram_headroom = limit - head["ram"]
        if ram_headroom < 0:
            failures.append(f"static RAM {head['ram']:,} B over the {limit:,} B limit")
        if base is not None and head["ram"] > base["ram"]:
            failures.append(f"static RAM grew by {head['ram'] - base['ram']:,} B (must not grow)")
        if 0 <= ram_headroom < ESP8266_RAM_WARN_BELOW:
            warnings.append(f"static RAM headroom only {ram_headroom:,} B")
    return failures, warnings


# --------------------------------------------------------------------- report
def kib(value: int) -> str:
    return f"{value / KIB:,.1f} KiB"


def pct(part: int, whole: int) -> str:
    return f"{part * 100.0 / whole:.1f} %"


def signed(value: int | None) -> str:
    if value is None:
        return "n/a"
    return "0" if value == 0 else f"{value:+,}"


def load_dir(directory: Path) -> dict[str, dict]:
    found: dict[str, dict] = {}
    if directory.is_dir():
        for path in sorted(directory.rglob("*.json")):
            data = json.loads(path.read_text())
            if isinstance(data, dict) and "env" in data:
                found[data["env"]] = data
    return found


def build_report(envs: list[str], head: dict[str, dict], base: dict[str, dict],
                 base_ref: str) -> tuple[str, bool]:
    rows: list[str] = []
    notes: list[str] = []
    failed = False
    for env in envs:
        h = head.get(env)
        b = base.get(env)
        if h is None or "error" in h:
            failed = True
            rows.append(f"| 🔴 | `{env}` | build failed | | | | | |")
            continue
        if b is not None and "error" in b:
            notes.append(f"`{env}`: the base build failed ({b['error']}), so there is no delta.")
            b = None
        failures, warnings = evaluate(h, b)
        headroom = h["slot"] - h["image"]
        ram_cell = f"{h['ram']:,}"
        limit = ram_limit(env) if h["slot_kind"] == "esp8266" else None
        if limit is not None:
            ram_cell += f" / {limit:,} ({limit - h['ram']:,} B free)"
        mark = "🔴" if failures else ("🟡" if warnings else "🟢")
        failed |= bool(failures)
        rows.append(
            f"| {mark} | `{env}` | {h['image']:,} | {signed(h['image'] - b['image'] if b else None)} "
            f"| {kib(headroom)} ({pct(headroom, h['slot'])}) | {ram_cell} "
            f"| {signed(h['ram'] - b['ram'] if b else None)} | {'; '.join(failures + warnings)} |"
        )
    lines = [
        COMMENT_MARKER,
        "### Firmware size report",
        "",
        f"Compared with the base `{base_ref}`. Budgets are documented in `tools/size_report.py`.",
        "",
        "| | env | .bin (B) | Δ .bin | slot headroom | static RAM (B) | Δ RAM | notes |",
        "|---|---|---:|---:|---:|---:|---:|---|",
        *rows,
        "",
        "🟢 within budget · 🟡 warning · 🔴 over budget (fails the check)",
    ]
    if notes:
        lines += ["", *(f"- {note}" for note in notes)]
    return "\n".join(lines) + "\n", failed


# ----------------------------------------------------------------------- main
def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("matrix", help="print the env matrix as JSON for GitHub Actions")

    m = sub.add_parser("measure", help="measure one built env")
    m.add_argument("--env", required=True)
    m.add_argument("--project-dir", type=Path, default=ROOT)
    m.add_argument("--log", type=Path, required=True, help="captured `pio run` output")
    m.add_argument("--out", type=Path, required=True)

    r = sub.add_parser("report", help="compare head and base measurements against the budgets")
    r.add_argument("--head", type=Path, required=True)
    r.add_argument("--base", type=Path, required=True)
    r.add_argument("--base-ref", default="base")
    r.add_argument("--out", type=Path, required=True)

    args = parser.parse_args(argv)
    if args.command == "matrix":
        print(json.dumps({"include": release_matrix()}))
        return 0
    if args.command == "measure":
        try:
            data = measure(args.env, args.project_dir.resolve(), args.log)
        except (check_app_size.SizeError, OSError) as error:
            raise SystemExit(f"{args.env}: {error}")
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(data, indent=2) + "\n")
        print(json.dumps(data))
        return 0
    envs = [entry["env"] for entry in release_matrix()]
    report, failed = build_report(envs, load_dir(args.head), load_dir(args.base), args.base_ref)
    args.out.write_text(report)
    print(report)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
