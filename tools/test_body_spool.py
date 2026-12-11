#!/usr/bin/env python3
"""The full save and the restore on an ESP8266 with ten features (9.251).

On 9.250 the bench ESP8266 with ten virtual switches could not save its whole
configuration from the panel (400 with no body) nor restore a backup (400, or
an "abort oom" restart), and a save that failed for memory (507) left it
answering "busy" to everything until someone rebooted it.

Two parts:

* tools/test_body_spool.cpp, built with the host compiler against
  include/BodySpool.h: an unauthorized attempt keeps nothing, one body at a time
  owns the file, an abandoned one lets go, and a gap, an overrun or a short
  write is never parsed.
* Source contracts for the firmware wiring the C++ test cannot run: the two
  handlers, the restart after a failed save, the memory freed before the write,
  the streamed restore transaction and the ArduinoJson pool size.
"""

from __future__ import annotations

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

from test_config_updates import block_after
import firmware_source

ROOT = Path(__file__).resolve().parent.parent


def _read(*parts: str) -> str:
    return firmware_source.read(ROOT.joinpath(*parts))


def _compiler() -> str | None:
    for name in ("g++", "c++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


class BodySpoolHostTest(unittest.TestCase):
    def test_spool(self) -> None:
        compiler = _compiler()
        if compiler is None:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_body_spool"
            subprocess.run(
                [compiler, "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1",
                 "-I", str(ROOT / "include"), str(ROOT / "tools" / "test_body_spool.cpp"),
                 "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class SpooledHandlerWiring(unittest.TestCase):
    def setUp(self) -> None:
        self.server = _read("src", "WebServer.cpp")
        self.config = _read("src", "ConfigOnofre.cpp")
        self.handler = block_after(
            self.server, r"class\s+SpooledJsonHandler\s*:\s*public\s+AsyncWebHandler"
        )

    def test_config_and_restore_use_the_spooled_handler(self) -> None:
        self.assertIn('new SpooledJsonHandler("/config", kConfigBodyPath,', self.server)
        self.assertIn('"/restore", kRestoreBodyPath,', self.server)
        self.assertNotIn('AsyncCallbackJsonWebHandler("/config"', self.server)
        self.assertNotRegex(self.server, r'AsyncCallbackJsonWebHandler\(\s*"/restore"')
        # Both file names live in flash: the ESP8266 has no static RAM to spare.
        self.assertIn('const char kConfigBodyPath[] PROGMEM = "/config.body";', self.server)
        self.assertIn('const char kRestoreBodyPath[] PROGMEM = "/restore.body";', self.server)

    def test_the_handler_builds_against_both_library_generations(self) -> None:
        # The archived fork (ESP8266) declares these non-const, ESP32Async 3.x
        # (the C6 builds) const: with only one of them the other generation's
        # server never routes a request here.
        for line in (
            "bool canHandle(AsyncWebServerRequest *request) { return accepts(request); }",
            "bool canHandle(AsyncWebServerRequest *request) const { return accepts(request); }",
            "bool isRequestHandlerTrivial() { return false; }",
            "bool isRequestHandlerTrivial() const { return false; }",
        ):
            self.assertIn(line, self.handler)
        accepts = block_after(self.handler, r"bool\s+accepts\s*\(")
        self.assertIn("method == HTTP_POST || method == HTTP_PUT || method == HTTP_PATCH", accepts)
        self.assertNotIn("JSON_MIMETYPE", accepts)  # the old library's name only

    def test_the_body_is_kept_only_for_an_authorized_request(self) -> None:
        body = block_after(self.handler, r"void\s+handleBody\s*\(")
        self.assertIn("spool.claim(request, authorizeRequest(request, false),", body)
        self.assertIn('LittleFS.open(file, "w")', body)
        self.assertIn("if (!spool.next(request, index, len))", body)
        self.assertIn("request->_tempFile.write(data, len) == len", body)
        # Nothing of the body in RAM: no buffer for it anywhere in the handler.
        self.assertNotIn("malloc", self.handler)
        self.assertNotIn("_tempObject", self.handler)

    def test_the_body_is_parsed_from_the_file_and_the_file_removed(self) -> None:
        request = block_after(self.handler, r"void\s+handleRequest\s*\(")
        self.assertIn("spool.finish(request, authorizeRequest(request, false),", request)
        # A refusal: the challenge, busy, or the status; the file goes.
        refused = block_after(request, r"if\s*\(\s*verdict\s*!=\s*bodyspool::Verdict::PARSE\s*\)")
        self.assertIn("LittleFS.remove(file);", refused)
        self.assertIn("authorizeRequest(request); // answers with the digest challenge", refused)
        self.assertIn("sendFeatureBusy(request);", refused)
        self.assertIn("return;", refused)
        # Parsed from flash, the file removed and the spool released before
        # the configuration code runs, and only then.
        parsed = request[request.index("JsonDocument document;"):]
        order = [
            'LittleFS.open(file, "r")',
            "deserializeJson(document, body)",
            "document.shrinkToFit();",
            "LittleFS.remove(file);",
            "spool.release(request);",
            "sendOutOfMemory(request,",
            "request->send(400);",
            "onJson(request, document.as<JsonVariant>());",
        ]
        positions = [parsed.index(item) for item in order]
        self.assertEqual(positions, sorted(positions))

    def test_a_failed_save_restarts_whatever_the_reply_holds(self) -> None:
        start = self.server.index("/*SAVE CONFIG*/")
        end = self.server.index("/*CREATE NEW FEATURE*/", start)
        save = self.server[start:end]
        self.assertIn(
            "const bool saveFailed = result == ConfigUpdateResult::PERSISTENCE_FAILED;", save)
        self.assertIn(
            'const bool restartRequired = saveFailed || (root["restartRequired"] | false);', save)
        # Queued at once, after the reply is sent, not only on disconnect.
        after_send = save[save.index("request->send(response);"):]
        failed = block_after(after_send, r"if\s*\(\s*saveFailed\s*\)")
        self.assertIn('config.requestRestart("pedido no painel local");', failed)

    def test_update_frees_the_pin_plans_before_it_writes(self) -> None:
        update = block_after(self.config, r"ConfigUpdateResult\s+ConfigOnofre::update\s*\(")
        write = update.index("if (!persist(&forget))")
        for freed in ("std::vector<FeaturePinPlan>().swap(pinPlans);",
                      "std::vector<PinClaim>().swap(oldClaims);",
                      "std::vector<PinClaim>().swap(newClaims);"):
            self.assertLess(update.index(freed), write, freed)
        # And nothing after the swap still reads a plan.
        self.assertNotIn("pinPlans", update[update.index("swap(pinPlans)") + 20:])

    def test_claims_point_at_the_plan_id_instead_of_copying_it(self) -> None:
        claim = block_after(self.config, r"struct\s+PinClaim")
        self.assertIn("const String *id = nullptr;", claim)
        self.assertNotRegex(claim, r"\bString\s+id\s*;")

    def test_the_restore_transaction_is_streamed_not_built_whole(self) -> None:
        restore = block_after(
            self.config, r"ConfigUpdateResult\s+ConfigOnofre::stageRestore\s*\("
        )
        self.assertIn(
            "AtomicJsonWriter writer(configFilenames::restore, configFilenames::restoreTemporary);",
            restore)
        self.assertNotIn("persistJsonAtomically(", restore)
        self.assertNotIn('restoredConfig["features"]', restore)
        self.assertIn("plans.reserve(featuresValue.as<JsonArrayConst>().size());", restore)
        # The head is the whole document minus the two closing braces the
        # features and the irrigation go inside; the tail puts them back.
        self.assertIn("head.remove(head.length() - 2);", restore)
        self.assertIn('writer.text(",\\"features\\":[")', restore)
        self.assertIn('PSTR(",\\"irrigation\\":")', restore)
        self.assertIn('!writer.text("]}") || !writer.text(irrigationKey) ||', restore)
        self.assertIn('!writer.value(irrigationDocument) || !writer.text("}") || !writer.commit()',
                      restore)
        # Every feature, kept or not, is one writer.value() of its own.
        self.assertIn("!writer.value(feature)", restore)
        self.assertIn("!writer.value(item)", restore)
        # The plans go before the irrigation is built.
        self.assertLess(restore.index("std::vector<FeaturePinPlan>().swap(plans);"),
                        restore.index("JsonDocument irrigationDocument;"))

    def test_a_config_reply_is_sent_without_its_document(self) -> None:
        # GET /config and GET /backup: the document is emptied as soon as its
        # text is written, on every path. With a kept feature on top of ten,
        # holding both left an ESP8266 under 3 KB to send the reply with, and
        # the library sent it corrupted (no status line, or a missing piece).
        serialize = block_after(
            self.server, r"ConfigPayload\s+serializeConfigPayload\s*\(\s*JsonDocument\s*&document"
        )
        self.assertNotIn("const JsonDocument", self.server[
            self.server.index("ConfigPayload serializeConfigPayload("):
            self.server.index("ConfigPayload serializeConfigPayload(") + 80])
        self.assertEqual(serialize.count("document.clear();"), 3)
        written = serialize.index("serializeJson(document, payload);")
        self.assertLess(written, serialize.index("document.clear();", written))
        self.assertLess(serialize.index("document.clear();", written),
                        serialize.index("if (written == expected)"))

    def test_esp8266_documents_grow_in_small_pools(self) -> None:
        ini = _read("platformio.ini")
        section = ini[ini.index("[ESP8266]"):ini.index("[env:ESP8266_RELEASE]")]
        self.assertRegex(section, r"-D ARDUINOJSON_POOL_CAPACITY=32\b")


if __name__ == "__main__":
    unittest.main()
