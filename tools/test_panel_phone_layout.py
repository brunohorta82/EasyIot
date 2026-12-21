#!/usr/bin/env python3
"""Local panel on a phone (a Galaxy S24 reports 360 CSS px): fields and headers that were cut or squeezed.

Found by rendering every screen at 412, 390 and 360px: the MQTT server and password were cut in their
fields, the server value broke in the middle of the word in the «Estado» card because its .w class
(wide cell) had no rule, and the Funções header squeezed its text next to the «Adicionar» button.
"""

from __future__ import annotations

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parent.parent
CSS = (ROOT / "webpanel" / "css" / "styles.css").read_text(encoding="utf-8")
HTML = (ROOT / "webpanel" / "index.html").read_text(encoding="utf-8")


class PhoneLayout(unittest.TestCase):
    def test_a_wide_cell_has_a_rule(self) -> None:
        for cls in re.findall(r'<div class="w">', HTML):
            self.assertIn(".kv .w{grid-column:1/-1}", CSS)
        self.assertIn(".kv.c3 .w{grid-column:span 2}", CSS)

    def test_mqtt_fields_get_their_own_row_on_a_phone(self) -> None:
        self.assertIn('class="r2 n mq-hp"', HTML)
        self.assertIn('class="r2 mq-up"', HTML)
        self.assertNotIn('style="grid-template-columns:2fr 1fr', HTML)
        media = re.search(r"@media\(max-width:480px\)\{(\.mq-hp\{[^@]*?)\}\n", CSS)
        self.assertTrue(media, "the phone rule for the MQTT rows")
        self.assertIn(".mq-hp{grid-template-columns:1fr", media.group(1))
        self.assertIn(".mq-up{grid-template-columns:1fr", media.group(1))

    def test_the_funcoes_header_wraps_its_button_under_the_text(self) -> None:
        self.assertIn('class="hd hd-act"', HTML)
        media = re.search(r"@media\(max-width:420px\)\{\.hd-act\{([^}]*)\}([^@]*)\}", CSS)
        self.assertTrue(media)
        self.assertIn("flex-wrap:wrap", media.group(1))
        self.assertIn(".hd-act>.btn{width:100%", CSS)

    def test_the_system_title_breaks_in_balanced_lines(self) -> None:
        self.assertIn(".idc h3{text-wrap:balance}", CSS)

    def test_a_plain_hint_in_the_editor_flows_as_text(self) -> None:
        # The water meter hint has <b> inside; a flex .note split it into columns.
        self.assertIn(".lg p.note{display:block}", CSS)

    def test_paired_fields_line_up_when_one_label_wraps(self) -> None:
        self.assertRegex(CSS, r"\.fr \.bd \.row2\{[^}]*align-items:end")

    def test_the_restart_ring_rotates_only_its_own_svg(self) -> None:
        # «.pr svg» also caught the power icon in the middle, which drew as a black disc.
        self.assertIn(".pr>svg{position:absolute", CSS)
        self.assertNotIn(".pr svg{", CSS)
        self.assertIn('<span class="pr-core"><svg class="i"><use href="#i-power"/></svg></span>', HTML)
        self.assertIn(".pr-core{", CSS)


if __name__ == "__main__":
    unittest.main()
