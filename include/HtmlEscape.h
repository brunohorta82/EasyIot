#pragma once
// Escapes text for HTML element content and quoted attributes (single or
// double quotes): & < > " ' become entities, every other byte is copied, so
// UTF-8 names stay intact. Used for every string the captive portal did not
// write itself: scanned SSIDs (a neighbour chooses those) and the stored
// device name. Header-only and templated on the output type so the host test
// (tools/test_html_escape.cpp) runs it against std::string while the firmware
// appends to an Arduino String.
template <typename Out>
void htmlEscapeAppend(Out &out, const char *text)
{
  if (text == nullptr)
    return;
  for (; *text != '\0'; ++text)
  {
    switch (*text)
    {
    case '&':
      out += "&amp;";
      break;
    case '<':
      out += "&lt;";
      break;
    case '>':
      out += "&gt;";
      break;
    case '"':
      out += "&quot;";
      break;
    case '\'':
      out += "&#39;";
      break;
    default:
      out += *text;
    }
  }
}
