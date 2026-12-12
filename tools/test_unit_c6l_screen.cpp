// Host test of include/UnitC6LScreen.h: the text the Unit C6L's display shows
// and the pixels it draws. Run by tools/test_unit_c6l_screen.py; with an
// argument it prints the composed screen as ASCII art instead.
#include <stdio.h>
#include <string.h>
#include "UnitC6LScreen.h"

using namespace unitc6l::screen;

static int failures = 0;

static void expectText(const char *what, const char *got, const char *want)
{
  if (strcmp(got, want) != 0)
  {
    printf("FAIL %s: got \"%s\", want \"%s\"\n", what, got, want);
    failures++;
  }
}

static void expect(const char *what, bool ok)
{
  if (!ok)
  {
    printf("FAIL %s\n", what);
    failures++;
  }
}

static Input input(bool wifi, int rssi, bool reading, double liters, double flow)
{
  Input in;
  in.wifiConnected = wifi;
  in.rssi = rssi;
  in.hasReading = reading;
  in.liters = liters;
  in.flow = flow;
  return in;
}

static void dump(const Input &in)
{
  Frame frame;
  const Text text = compose(in);
  render(text, frame);
  printf("[%s] [%s] [%s] bars=%u\n", text.wifi, text.liters, text.flow, text.bars);
  printf("+----------------------------------------------------------------+\n");
  for (int y = 0; y < HEIGHT; y++)
  {
    putchar('|');
    for (int x = 0; x < WIDTH; x++)
      putchar(frame.get(x, y) ? '#' : ' ');
    puts("|");
  }
  printf("+----------------------------------------------------------------+\n");
}

int main(int argc, char **)
{
  if (argc > 1)
  {
    dump(input(true, -67, true, 438940.0, 12.5));
    dump(input(false, 0, false, 0.0, 0.0));
    return 0;
  }

  // Wi-Fi line.
  expectText("connected", compose(input(true, -67, true, 1, 0)).wifi, "-67 dBm");
  expectText("not connected", compose(input(false, -67, true, 1, 0)).wifi, "sem Wi-Fi");
  expectText("rssi clamp", compose(input(true, -250, true, 1, 0)).wifi, "-199 dBm");
  expect("bars 4", rssiBars(-50) == 4);
  expect("bars 3", rssiBars(-65) == 3);
  expect("bars 2", rssiBars(-70) == 2);
  expect("bars 1", rssiBars(-85) == 1);
  expect("bars 0", rssiBars(-90) == 0);
  expect("no bars without wifi", compose(input(false, -40, true, 1, 0)).bars == 0);

  // Counter.
  expectText("liters", compose(input(true, -60, true, 438940.7, 0)).liters, "438940 L");
  expectText("liters max", compose(input(true, -60, true, 1e12, 0)).liters, "99999999 L");
  expectText("liters negative", compose(input(true, -60, true, -3, 0)).liters, "0 L");
  expectText("no reading", compose(input(true, -60, false, 438940, 12)).liters, NO_READING);
  expectText("no flow without reading", compose(input(true, -60, false, 438940, 12)).flow, "");
  expectText("idle", compose(input(true, -60, true, 5, 0)).flow, "");
  expectText("flow", compose(input(true, -60, true, 5, 12.46)).flow, "12.5 L/min");
  expectText("flow big", compose(input(true, -60, true, 5, 150.2)).flow, "150 L/min");
  expectText("flow huge", compose(input(true, -60, true, 5, 1e6)).flow, "9999 L/min");

  // Every line fits the 64 px panel.
  const Text widest = compose(input(true, -199, true, 99999999, 99.9));
  expect("wifi fits", 14 + 6 * (int)strlen(widest.wifi) <= WIDTH);
  expect("liters fits", 6 * (int)strlen(widest.liters) <= WIDTH);
  expect("flow fits", 6 * (int)strlen(widest.flow) <= WIDTH);

  // Every character compose() produces has a glyph (only the space is blank).
  const char *alphabet = "0123456789-./LdBmsemWiFn";
  for (const char *c = alphabet; *c; c++)
  {
    const uint8_t *g = glyph(*c);
    expect("glyph present", g[0] | g[1] | g[2] | g[3] | g[4]);
  }

  // Pixels: text lands where render() puts it and nowhere off-panel.
  Frame frame;
  render(compose(input(true, -67, true, 438940, 12.5)), frame);
  bool top = false, middle = false, bottom = false;
  for (int x = 0; x < WIDTH; x++)
  {
    for (int y = 0; y < 8; y++)
      top |= frame.get(x, y);
    for (int y = 14; y < 28; y++)
      middle |= frame.get(x, y);
    for (int y = 36; y < 43; y++)
      bottom |= frame.get(x, y);
  }
  expect("three lines drawn", top && middle && bottom);
  frame.set(64, 0);
  frame.set(0, 48);
  frame.set(-1, -1);
  expect("buffer is 384 bytes", sizeof(frame.buffer) == 384);

  render(compose(input(false, 0, false, 0, 0)), frame);
  int dash = 0;
  for (int x = 0; x < WIDTH; x++)
    dash += frame.get(x, 14 + 6) ? 1 : 0;
  expect("dash drawn", dash == 11);

  // Dimmer: bright on change and while water runs, dim after a quiet minute.
  Dimmer dimmer;
  Text idle = compose(input(true, -60, true, 100, 0));
  expect("bright at start", dimmer.update(idle, 1000));
  expect("still bright", dimmer.update(idle, 1000 + Dimmer::QUIET_MS - 1));
  expect("dim when quiet", !dimmer.update(idle, 1000 + Dimmer::QUIET_MS));
  Text running = compose(input(true, -60, true, 101, 6));
  expect("bright when the count moves", dimmer.update(running, 200000));
  expect("bright while water runs", dimmer.update(running, 400000));
  Text stopped = compose(input(true, -60, true, 101, 0));
  expect("dims a minute after the flow stops", !dimmer.update(stopped, 400000 + Dimmer::QUIET_MS));
  expect("bright when wifi drops", dimmer.update(compose(input(false, 0, true, 101, 0)), 500000));

  if (failures == 0)
    puts("OK");
  return failures == 0 ? 0 : 1;
}
