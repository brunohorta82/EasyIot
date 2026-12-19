#!/usr/bin/env python3
"""Source-contract tests for captive-portal credential submission."""

from __future__ import annotations

from pathlib import Path
import ast
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
CAPTIVE_HEADER = ROOT / "include" / "CaptivePortal.h"
PORTAL_HTML = ROOT / "webpanel" / "captive" / "portal.html"
WEB_SERVER = ROOT / "src" / "WebServer.cpp"
CONFIG = ROOT / "src" / "ConfigOnofre.cpp"


class CaptivePortalTests(unittest.TestCase):
    def test_page_is_streamed_from_the_v2_template(self) -> None:
        """The v2 page (~21 KB) is never assembled in RAM: a chunked response
        copies it from flash a window at a time (CaptiveTemplate.h)."""
        server = WEB_SERVER.read_text(encoding="utf-8")
        self.assertNotIn("beginResponseStream", server.split("class CaptiveRequestHandler", 1)[1].split("};", 1)[0])
        self.assertIn("request->beginChunkedResponse(", server)
        self.assertIn("captive::TemplateStream<String>", server)
        self.assertIn('#include "CaptivePortalHtml.h"', server)
        html = PORTAL_HTML.read_text(encoding="utf-8")
        self.assertIn("ONOFRE", html)

    def test_han_image_records_its_only_template(self) -> None:
        """The HAN form has no template field, so setup must never ask for one.

        templateSelect() builds the meter but leaves templateId at NO_TEMPLATE;
        with that, every save from the HAN form was refused (400, empty page).
        The v2 page hides the choice whenever a template is recorded.
        """
        server = WEB_SERVER.read_text(encoding="utf-8")
        self.assertIn('page->set("TH", config.templateId == Template::NO_TEMPLATE && setupAsksTemplate() ? String() : String(F(" hid")));', server)
        html = PORTAL_HTML.read_text(encoding="utf-8")
        self.assertIn('class="f{TH}" id="ft"', html)
        # Never required: a hidden required select blocks the submit.
        self.assertNotRegex(html, r"<select[^>]*name=\"t\"[^>]*required")

        config = CONFIG.read_text(encoding="utf-8")
        blocks = [
            part.split("#endif", 1)[0]
            for part in config.split("#ifdef HAN_MODE")[1:]
        ]
        default_block = next(b for b in blocks if "HAN_MODULE" in b and "loadTemplate" in b and "Default" not in b and "templateId == " not in b)
        self.assertNotIn("templateSelect(Template::HAN_MODULE)", default_block)
        stored_block = next(b for b in blocks if "templateId == Template::NO_TEMPLATE" in b)
        self.assertIn("templateId = Template::HAN_MODULE", stored_block)
        self.assertIn("loadTemplate(Template::HAN_MODULE)", stored_block)

    def test_all_captive_forms_submit_credentials_with_post(self) -> None:
        source = PORTAL_HTML.read_text(encoding="utf-8")
        methods = re.findall(r'<form[^>]*method="([^"]+)" action="/"', source)

        self.assertEqual(methods, ["post"])
        self.assertNotIn('method="get"', source)

    def test_configuration_mutation_requires_post(self) -> None:
        source = WEB_SERVER.read_text(encoding="utf-8")

        self.assertIn(
            "const bool isSubmission = request->method() == HTTP_POST;", source
        )
        self.assertIn("bool isRequestHandlerTrivial()", source)
        self.assertIn("bool isRequestHandlerTrivial() const", source)
        self.assertIn("return false;", source)
        self.assertIn(
            'request->getParam("s", true)',
            source,
        )
        self.assertIn('request->getParam("i", true)', source)
        self.assertIn('request->getParam("p", true)', source)
        self.assertIn('request->getParam("t", true)', source)
        self.assertNotIn('request->arg("s")', source)
        self.assertNotIn('request->arg("p")', source)
        self.assertIn(
            'if (!isSubmission && request->hasArg("sc"))',
            source,
        )

    def test_captive_response_is_not_cached_and_invalid_post_fails(self) -> None:
        source = WEB_SERVER.read_text(encoding="utf-8")

        self.assertIn('response->addHeader("Cache-Control", "no-store");', source)
        self.assertIn("code = 400;", source)
        self.assertIn("response->setCode(code);", source)
        self.assertIn('page->set("RS", String(F("<style>#invalid{display:block}', source)

    def test_wifi_repair_preserves_an_existing_template(self) -> None:
        source = WEB_SERVER.read_text(encoding="utf-8")

        self.assertIn(
            "if (config.templateId == Template::NO_TEMPLATE && setupAsksTemplate())",
            source,
        )
        self.assertIn("invalidTemplate = templateParam == nullptr;", source)
        self.assertIn("templateValue != String(templateId)", source)
        self.assertIn("!isCaptiveTemplateAllowed(templateId)", source)
        self.assertIn("!config.loadTemplate(templateId)", source)

    def test_captive_template_whitelist_excludes_han_only_choice(self) -> None:
        source = WEB_SERVER.read_text(encoding="utf-8")
        helper = re.search(
            r"bool isCaptiveTemplateAllowed\(int templateId\)\s*\{(.*?)\n\}",
            source,
            re.DOTALL,
        )
        self.assertIsNotNone(helper)
        body = helper.group(1)
        for template in (
            "NO_TEMPLATE",
            "DUAL_LIGHT",
            "DUAL_SWITCH",
            "COVER",
            "GARAGE",
            "GARDEN",
        ):
            self.assertIn(f"case Template::{template}:", body)
        self.assertNotIn("case Template::HAN_MODULE:", body)


class TemplatesByImage(unittest.TestCase):
    """Setup offers a template only where templateSelect() can build it, and an
    image that can build none (OnOfre AC) does not ask for one: offered anyway,
    the board joined the Wi-Fi, refused the template and rolled setup back."""

    def test_each_template_behind_the_module_that_builds_it(self) -> None:
        source = WEB_SERVER.read_text(encoding="utf-8")
        helper = source.split("bool isCaptiveTemplateAllowed(int templateId)", 1)[1].split("\n}\n", 1)[0]
        for guard, cases in (
            ("#ifdef WITH_ACTUATORS", ("DUAL_LIGHT", "DUAL_SWITCH", "COVER", "GARAGE")),
            ("#if defined(WITH_ACTUATORS) && defined(WITH_GARDEN_VALVES)", ("GARDEN",)),
            ("#ifdef WITH_WATER_METER", ("WATER_METER",)),
            ("#ifdef WITH_TOFSENSE", ("TOF_DISTANCE",)),
        ):
            block = helper.split(guard, 1)[1].split("#endif", 1)[0]
            for case in cases:
                self.assertIn(f"case Template::{case}:", block, case)

    def test_no_template_asked_where_none_can_be_built(self) -> None:
        source = WEB_SERVER.read_text(encoding="utf-8")
        self.assertIn("bool setupAsksTemplate()", source)
        portal = (WEB_SERVER.parent / "SetupPortal.cpp").read_text(encoding="utf-8")
        self.assertEqual(portal.count("Template::NO_TEMPLATE && setupAsksTemplate()"), 2)

if __name__ == "__main__":
    unittest.main(verbosity=2)
