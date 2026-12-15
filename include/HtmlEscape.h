#pragma once
// Escapes text for HTML element content and quoted attributes (single or
// double quotes): & < > " ' become entities, every other byte is copied, so
// UTF-8 names stay intact. Used for every string the captive portal did not
// write itself: scanned SSIDs (a neighbour chooses those) and the stored
// device name. Header-only and templated on the output type so the host test
// (tools/test_html_escape.cpp) runs it against std::string while the firmware
// appends to an Arduino String.
// The entities are appended a character at a time on purpose: string literals
// live in RAM on the ESP8266, whose static RAM must not grow.
template <typename Out>
void htmlEscapeEntity(Out &out, char a, char b, char c = 0, char d = 0)
{
  out += '&';
  out += a;
  out += b;
  if (c != 0)
    out += c;
  if (d != 0)
    out += d;
  out += ';';
}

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
      htmlEscapeEntity(out, 'a', 'm', 'p');
      break;
    case '<':
      htmlEscapeEntity(out, 'l', 't');
      break;
    case '>':
      htmlEscapeEntity(out, 'g', 't');
      break;
    case '"':
      htmlEscapeEntity(out, 'q', 'u', 'o', 't');
      break;
    case '\'':
      htmlEscapeEntity(out, '#', '3', '9');
      break;
    default:
      out += *text;
    }
  }
}
