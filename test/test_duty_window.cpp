#include "radio/duty_window.h"
#include <cassert>
#include <cstdio>
#include <deque>
#include <random>

using axlora::radio::DutyWindow;

// Compare with an exact, per-packet history under continuous load and wrap.
static void testMixedTraffic() {
  struct Packet { uint64_t end; uint32_t airtime; };
  std::deque<Packet> history;
  DutyWindow window;
  std::mt19937 random(7562);
  uint64_t now = UINT32_MAX - 900000;
  uint64_t used = 0;
  unsigned sent = 0, delayed = 0;
  // RR, then 5, 20 and 128 payload bytes on SF7, 62.5 kHz, CR 4/5.
  const uint32_t times[] = {102912, 123392, 164352, 481792};
  for (int i = 0; i < 500000; ++i) {
    now += 50 + random() % 100;
    while (!history.empty() && now - history.front().end >= DutyWindow::WINDOW_MS) {
      used -= history.front().airtime;
      history.pop_front();
    }
    const unsigned kind = random() % 4;
    const uint32_t airtime = times[kind];
    const bool control = kind == 0;
    const uint32_t tick = static_cast<uint32_t>(now);
    assert(window.usage(tick, 95000).usedUs >= used);
    const auto wait = window.waitMs(tick, 95000, airtime, control);
    if (wait) {
      assert(wait <= DutyWindow::WINDOW_MS);
      ++delayed;
      continue;
    }
    assert(used + airtime <= (control ? 342000000 : 324900000));
    now += (airtime + 999) / 1000;
    history.push_back({now, airtime});
    used += airtime;
    window.record(static_cast<uint32_t>(now), airtime, true);
    ++sent;
  }
  assert(sent > 30000 && delayed > 0);
}

int main() {
  testMixedTraffic();
  constexpr uint32_t ppm = 95000;
  constexpr uint32_t hour = DutyWindow::WINDOW_MS;
  DutyWindow w;
  auto initial = w.usage(0, ppm);
  assert(initial.remainingUs == 342000000 && initial.reserveUs == 17100000);
  assert(initial.dataUs() == 324900000 && !initial.usedUs);
  assert(w.waitMs(0, ppm, 0, true) == DutyWindow::NEVER);
  assert(w.waitMs(0, ppm, 324900001, false) == DutyWindow::NEVER);
  assert(w.waitMs(0, ppm, 342000001, true) == DutyWindow::NEVER);
  assert(w.waitMs(0, ppm, 324900000, false) == 0);
  w.record(0, 324900000, true);
  assert(w.waitMs(50, ppm, 1, false) == hour - 50);
  assert(w.waitMs(50, ppm, 17100000, true) == 0);
  w.record(10000, 17100000, true);
  assert(w.usage(10000, ppm).percent() == 9.5);
  assert(w.waitMs(10000, ppm, 1, true) == hour - 10000);
  assert(w.waitMs(10000, ppm, 324900000, false) == hour);
  assert(w.usage(hour, ppm).usedUs == 17100000);
  assert(w.usage(hour + 10000, ppm).packets == 0);

  // The bucket crossing the window edge remains charged to its last TX.
  DutyWindow wrap;
  const uint32_t start = UINT32_MAX - 1000;
  wrap.record(start, 481792, true);
  wrap.record(start + 9999, 102912, false);
  auto u = wrap.usage(start + hour, 10000);
  assert(u.packets == 1 && u.lastUs == 102912 && u.usedUs == 584704);
  assert(wrap.waitMs(start + hour, 150, 1000, true) == 9999);
  assert(wrap.usage(start + hour + 9999, ppm).usedUs == 0);

  // Fill and rotate the entire ring many times, including the oldest partial group.
  DutyWindow ring;
  for (uint32_t t = 0; t < 10 * hour; t += 10000) {
    ring.record(t, 100000, true);
    if (t >= hour) assert(ring.usage(t, ppm).packets == 721);
    ring.record(t + 9999, 200000, true);
    if (t >= hour) assert(ring.usage(t + 9999, ppm).usedUs == 108000000);
  }
  assert(ring.usage(11 * hour, ppm).usedUs == 0);
  assert(ring.usage(11 * hour, 1000000).remainingUs == 3600000000ULL);
  puts("Rolling duty window tests passed");
}
