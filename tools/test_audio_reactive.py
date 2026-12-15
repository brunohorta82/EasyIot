#!/usr/bin/env python3
"""Builds and runs the music-reactive host tests (tools/test_audio_reactive.cpp), and pins
the contracts that keep the feature on the SP803E only.

The C++ test runs the analyser (include/AudioReactive.h) on synthetic signals (silence, a
stuck pin, tones, bursts, noise) and the five effects on synthetic frames. The source
contracts below make sure no other board is ever built with -D AUDIO_REACTIVE, that the
effect ids stay additive, and that the existing effect test still passes with the audio
effects compiled in.
"""

from __future__ import annotations

import configparser
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from panel_sources import panel_js

ROOT = Path(__file__).resolve().parent.parent
TEST_SOURCE = ROOT / "tools" / "test_audio_reactive.cpp"
EFFECTS_TEST = ROOT / "tools" / "test_led_effects.cpp"


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


def _read(*parts: str) -> str:
    return ROOT.joinpath(*parts).read_text(encoding="utf-8")


def _build_and_run(source: Path, extra: list[str]) -> subprocess.CompletedProcess:
    compiler = _compiler()
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp) / "t"
        base = [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1", *extra,
                "-I", str(ROOT / "include"), str(source), "-o", str(binary)]
        build = subprocess.run(base[:1] + ["-fsanitize=address,undefined"] + base[1:],
                               capture_output=True, text=True)
        if build.returncode != 0:  # a toolchain without the sanitizers
            build = subprocess.run(base, capture_output=True, text=True)
        if build.returncode != 0:
            raise AssertionError(build.stdout + build.stderr)
        return subprocess.run([str(binary)], capture_output=True, text=True)


class AudioReactiveHostTest(unittest.TestCase):
    def setUp(self) -> None:
        if _compiler() is None:
            self.skipTest("no host C++ compiler")

    def test_analyser_and_effects(self) -> None:
        run = _build_and_run(TEST_SOURCE, ["-DAUDIO_REACTIVE"])
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    def test_every_effect_still_draws_with_the_audio_effects_compiled_in(self) -> None:
        run = _build_and_run(EFFECTS_TEST, ["-DAUDIO_REACTIVE"])
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    def test_effects_without_the_flag_are_the_original_31(self) -> None:
        source = (
            '#include "LedEffects.h"\n'
            "static_assert(led::FX_COUNT == 31, \"other boards keep exactly the 31 effects\");\n"
            "int main() { return 0; }\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "a.cpp"
            src.write_text(source, encoding="utf-8")
            run = _build_and_run(src, [])
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


class AudioReactiveContractsTest(unittest.TestCase):
    def test_flag_is_set_only_in_the_sp803e_env(self) -> None:
        ini = _read("platformio.ini")
        sections = re.split(r"^(?=\[)", ini, flags=re.M)
        with_flag = [s.splitlines()[0] for s in sections if re.search(r"^\s*-D\s+AUDIO_REACTIVE\b", s, re.M)]
        self.assertEqual(with_flag, ["[env:ESP32_SP803E_RELEASE]"])

    def test_no_other_env_inherits_from_the_sp803e(self) -> None:
        parser = configparser.ConfigParser(interpolation=None, strict=False)
        parser.read(ROOT / "platformio.ini")
        for name in parser.sections():
            if name == "env:ESP32_SP803E_RELEASE":
                continue
            extends = parser[name].get("extends", "")
            self.assertNotIn("SP803E", extends, name)

    def test_audio_sources_are_gated(self) -> None:
        for path in ("src/AudioInput.cpp", "include/AudioInput.h"):
            text = _read(*path.split("/"))
            self.assertIn("#ifdef AUDIO_REACTIVE", text, path)
            self.assertTrue(text.rstrip().endswith("#endif"), path)

    def test_audio_effect_ids_are_appended(self) -> None:
        header = _read("include", "LedEffects.h")
        start = header.index("enum Effect : uint8_t")
        enum = header[start:header.index("};", start)]
        self.assertLess(enum.index("FX_TWINKLECAT"), enum.index("FX_VU_BAR"))
        self.assertLess(enum.index("FX_SOUND_WAVE"), enum.index("FX_COUNT"))
        self.assertIn("#ifdef AUDIO_REACTIVE", enum)

    def test_microphone_pin_is_one_adc1_constant(self) -> None:
        header = _read("include", "AudioInput.h")
        self.assertIn("#define SP803E_MIC_PIN", header)
        self.assertIn("static_assert(SP803E_MIC_PIN >= 32 && SP803E_MIC_PIN <= 39", header)
        # ADC1 only: ADC2 belongs to Wi-Fi.
        self.assertNotIn("ADC2", _read("src", "AudioInput.cpp").upper().replace("ADC2 BELONGS", ""))

    def test_settings_are_additive_and_default_to_on_neutral(self) -> None:
        cpp = _read("src", "LedStrip.cpp")
        self.assertIn('st.micOn = (doc["mi"] | 1) ? 1 : 0;', cpp)
        self.assertIn('doc["mg"] | (int)audio::kSensitivityDefault', cpp)
        self.assertIn('doc["mi"] = st.micOn;', cpp)
        self.assertIn('doc["mg"] = st.micGain;', cpp)

    @unittest.skip("HANDOFF 5b: o ecrã deste sabor volta no PR dos sabores do painel v2")

    def test_panel_shows_the_microphone_block_only_with_audio_state(self) -> None:
        js = panel_js()
        self.assertIn('$("led-audio-box").classList.toggle("hide", !s.audio);', js)
        self.assertIn('ledSend({ micGain: +ev.target.value })', js)
        self.assertIn('ledSend({ mic: ev.target.checked }, true)', js)

    def test_sampler_never_runs_without_a_reason(self) -> None:
        cpp = _read("src", "LedStrip.cpp")
        self.assertIn("const bool wanted = st.micOn && st.on && anyAudioEffect();", cpp)


if __name__ == "__main__":
    unittest.main()
