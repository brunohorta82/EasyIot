#!/usr/bin/env python3
"""
Cross-platform webpanel asset builder.

Python equivalent of html_converter.sh for Windows/macOS/Linux.
"""

from __future__ import annotations

import argparse
import gzip
import hashlib
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Iterable, List


ROOT = Path(__file__).resolve().parent.parent
WEB = ROOT / "webpanel"
INC = ROOT / "include"

JS_SRC = WEB / "js" / "index.js"
CSS_SRC = WEB / "css" / "styles.css"
HTML_SRC = WEB / "index.html"

JS_TMP = WEB / "js" / "index.tmp.js"
HTML_TMP = WEB / "index.tmp.html"
HTML_MIN = WEB / "index.min.html"
JS_MIN = WEB / "js" / "index.min.js"
CSS_MIN = WEB / "css" / "styles.min.css"

CAPTIVE_SRC = WEB / "captive" / "portal.html"
CAPTIVE_MIN = WEB / "captive" / "portal.min.html"
# The captive portal travels uncompressed (the firmware fills its tokens while
# streaming it), but its gzip size is what the design budget counts: a phone on
# the setup network should get the page in one breath.
CAPTIVE_GZIP_BUDGET = 8192

HTML_GZ = WEB / "index.min.html.gz"
JS_GZ = WEB / "js" / "index.min.js.gz"
CSS_GZ = WEB / "css" / "styles.min.css.gz"

# Screens the panel loads on demand (index.js loadScript()): served from their
# own routes so the first paint only carries the core. (source, symbol, header)
LAZY_JS = (
    (WEB / "js" / "pins.js", "pins_js", "PinsJs.h"),
    (WEB / "js" / "wizard.js", "wizard_js", "WizardJs.h"),
    (WEB / "js" / "flavor-base.js", "flavor_base_js", "FlavorBaseJs.h"),
    (WEB / "js" / "flavor-led.js", "flavor_led_js", "FlavorLedJs.h"),
    (WEB / "js" / "flavor-heat.js", "flavor_heat_js", "FlavorHeatJs.h"),
    (WEB / "js" / "flavor-irrigation.js", "flavor_irrigation_js", "FlavorIrrigationJs.h"),
    (WEB / "js" / "flavor-deye.js", "flavor_deye_js", "FlavorDeyeJs.h"),
    (WEB / "js" / "flavor-motor.js", "flavor_motor_js", "FlavorMotorJs.h"),
    (WEB / "js" / "flavor-ac.js", "flavor_ac_js", "FlavorAcJs.h"),
)


def _strip_inline_comment(line: str) -> str:
    for mark in (";", "#"):
        idx = line.find(mark)
        if idx != -1:
            line = line[:idx]
    return line.rstrip()


def _read_extra_version(lines: Iterable[str]) -> str:
    in_extra = False
    for raw in lines:
        line = raw.strip()
        if line == "[extra]":
            in_extra = True
            continue
        if line.startswith("["):
            in_extra = False
        if not in_extra:
            continue
        clean = _strip_inline_comment(raw).strip()
        m = re.match(r"^version\s*=\s*(.+)$", clean)
        if m:
            return m.group(1).strip()
    return ""


# The minifiers are pinned in package.json and installed into the project, not
# globally: their exact output is embedded in the firmware image, so "whatever
# version this machine happens to have" is not good enough. A global install is
# still honoured, for anyone who already had one.
NODE_BIN = ROOT / "node_modules" / ".bin"

# html-minifier (kangax) is unmaintained and carries an unfixable ReDoS advisory;
# html-minifier-terser is the maintained fork and takes the same arguments. The
# old name is still accepted so an existing setup keeps working.
CMD_ALIASES = {
    "html-minifier": ("html-minifier-terser", "html-minifier"),
}


def _candidate_names(cmd: str) -> Iterable[str]:
    return CMD_ALIASES.get(cmd, (cmd,))


def _resolve_cmd(cmd: str) -> str:
    for name in _candidate_names(cmd):
        # Windows installs .cmd shims rather than extensionless executables.
        for suffix in ("", ".cmd", ".CMD"):
            local = NODE_BIN / f"{name}{suffix}"
            if local.exists():
                return str(local)
        found = shutil.which(name)
        if found is not None:
            return found
    return cmd


def _require_cmd(cmd: str) -> None:
    for name in _candidate_names(cmd):
        for suffix in ("", ".cmd", ".CMD"):
            if (NODE_BIN / f"{name}{suffix}").exists():
                return
        if shutil.which(name) is not None:
            return
    print(f"Missing build tool: {cmd}", file=sys.stderr)
    print("The web panel minifiers are project dependencies. Install them with:", file=sys.stderr)
    print("    npm ci", file=sys.stderr)
    sys.exit(1)


def _run(cmd: List[str]) -> None:
    subprocess.run([_resolve_cmd(cmd[0]), *cmd[1:]], cwd=ROOT, check=True)


def _gzip_deterministic(src: Path, dst: Path) -> None:
    data = src.read_bytes()
    # Deterministic gzip stream (no timestamp/filename metadata).
    # Match legacy `gzip -n` behavior as closely as possible:
    # - compression level 6 (default)
    # - OS field set to Unix (0x03) to keep output stable vs previous assets.
    gz = gzip.compress(data, compresslevel=6, mtime=0)
    if len(gz) > 9:
        gz = gz[:9] + b"\x03" + gz[10:]
    dst.write_bytes(gz)


def asset_etag(data: bytes) -> str:
    """Strong ETag of an embedded asset: a short hash of the exact gzip bytes.

    The firmware sends it with Cache-Control: no-cache, so a browser revalidates
    every load and gets a 304 with no body while the asset is unchanged; any
    change to the bytes (a new firmware) changes the tag and the browser fetches
    the new copy. Quoted, as the header carries it.
    """
    return '"' + hashlib.sha1(data).hexdigest()[:12] + '"'


def _to_header_bytes(name: str, data: bytes) -> str:
    lines: List[str] = []
    lines.append("#include <Arduino.h>")
    lines.append(f"const uint8_t {name}[] PROGMEM = {{")

    for pos in range(0, len(data), 12):
        chunk = data[pos : pos + 12]
        line = "  " + ", ".join(f"0x{b:02x}" for b in chunk)
        if pos + len(chunk) < len(data):
            line += ","
        lines.append(line)

    lines.append("};")
    lines.append(f"unsigned int {name}_len = {len(data)};")
    etag = asset_etag(data).replace('"', '\\"')
    lines.append(f'const char {name}_etag[] PROGMEM = "{etag}";')
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description="Build/minify webpanel assets and generate PROGMEM headers.")
    parser.parse_args()

    for cmd in ("html-minifier", "uglifyjs", "uglifycss"):
        _require_cmd(cmd)

    print("== Building webpanel assets ==")
    print("")
    print(f"ROOT: {ROOT}")
    print("")

    pio_lines = (ROOT / "platformio.ini").read_text(encoding="utf-8").splitlines()
    asset_version = _read_extra_version(pio_lines)
    if not asset_version:
        print("Could not read [extra] version from platformio.ini", file=sys.stderr)
        return 1

    print(f"ASSET_VERSION: {asset_version}")
    print("")

    # 1) Prepare JS temp: drop first line, inject baseUrl.
    js_lines = JS_SRC.read_text(encoding="utf-8").splitlines(keepends=True)
    JS_TMP.write_text("let baseUrl = \"\";\n" + "".join(js_lines[1:]), encoding="utf-8")

    # 1b) Inject cache-busting version in HTML.
    html_text = HTML_SRC.read_text(encoding="utf-8")
    HTML_TMP.write_text(html_text.replace("__ASSET_VERSION__", asset_version), encoding="utf-8")

    # 2) Minify assets.
    _run(["html-minifier", "--collapse-whitespace", str(HTML_TMP), "-o", str(HTML_MIN)])
    _run(["uglifyjs", "--compress", "--mangle", "-o", str(JS_MIN), str(JS_TMP)])
    with CSS_MIN.open("w", encoding="utf-8", newline="\n") as css_out:
        subprocess.run([_resolve_cmd("uglifycss"), str(CSS_SRC)], cwd=ROOT, check=True, text=True, stdout=css_out)

    # 3) Gzip (deterministic).
    _gzip_deterministic(HTML_MIN, HTML_GZ)
    _gzip_deterministic(JS_MIN, JS_GZ)
    _gzip_deterministic(CSS_MIN, CSS_GZ)

    # 4) Convert to PROGMEM headers.
    (INC / "IndexHtml.h").write_text(_to_header_bytes("index_html", HTML_GZ.read_bytes()), encoding="utf-8")
    (INC / "IndexJs.h").write_text(_to_header_bytes("index_js", JS_GZ.read_bytes()), encoding="utf-8")
    (INC / "StylesMinCss.h").write_text(_to_header_bytes("styles_min_css", CSS_GZ.read_bytes()), encoding="utf-8")
    sizes = [("index.html", HTML_GZ.stat().st_size), ("js/index.js", JS_GZ.stat().st_size), ("css/styles.css", CSS_GZ.stat().st_size)]

    # 4a) The lazy screens: minified and gzipped the same way, one header each.
    for src, symbol, header in LAZY_JS:
        minified = src.with_suffix(".min.js")
        packed = src.with_suffix(".min.js.gz")
        _run(["uglifyjs", "--compress", "--mangle", "-o", str(minified), str(src)])
        _gzip_deterministic(minified, packed)
        (INC / header).write_text(_to_header_bytes(symbol, packed.read_bytes()), encoding="utf-8")
        sizes.append(("js/" + src.name, packed.stat().st_size))
        minified.unlink()
        packed.unlink()
    for name, size in sizes:
        print(f"{name}: {size} B gzip")
    print(f"first load (html + core js + css): {sum(s for n, s in sizes[:3])} B gzip")

    # 4b) Captive portal v2: minified, embedded raw (CaptiveTemplate.h streams
    #     it and fills the {XX} tokens).
    _run(["html-minifier", "--collapse-whitespace", "--remove-comments", "--minify-css", "true",
          "--minify-js", "true", str(CAPTIVE_SRC), "-o", str(CAPTIVE_MIN)])
    captive = CAPTIVE_MIN.read_bytes()
    captive_gz = len(gzip.compress(captive, compresslevel=9, mtime=0))
    print(f"captive portal: {len(captive)} B raw, {captive_gz} B gzip -9 (budget {CAPTIVE_GZIP_BUDGET})")
    if captive_gz > CAPTIVE_GZIP_BUDGET:
        print("captive portal over its gzip budget", file=sys.stderr)
        return 1
    (INC / "CaptivePortalHtml.h").write_text(_to_header_bytes("captive_portal_html", captive), encoding="utf-8")
    CAPTIVE_MIN.unlink()

    # 5) Cleanup temporary/minified artifacts.
    for f in (JS_TMP, HTML_TMP, HTML_MIN, JS_MIN, CSS_MIN, HTML_GZ, JS_GZ, CSS_GZ):
        if f.exists():
            f.unlink()

    print("== Done. Generated: include/IndexHtml.h include/IndexJs.h include/StylesMinCss.h include/PinsJs.h include/WizardJs.h include/Flavor*Js.h ==")
    print("")
    return 0


if __name__ == "__main__":
    sys.exit(main())
