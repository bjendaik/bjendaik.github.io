#pragma once
#include <stdint.h>

// Sunday=bit 0, Saturday=bit 6. A schedule is a specific ON/OFF event.
struct ScheduleEvent {
  bool enabled;
  uint8_t days;
  uint16_t minute;
  bool on;
};
inline bool matchesSchedule(const ScheduleEvent &s, int weekday, int minute) {
  return s.enabled && weekday >= 0 && weekday < 7 &&
    (s.days & (1u << weekday)) && s.minute == minute;
}
inline bool relayOutputLevel(bool on, bool activeLow) { return on != activeLow; }
// Millisecond cooldown uses a monotonic 64-bit clock, independent of NTP.
inline uint32_t relayCooldownMs(uint64_t now, uint64_t lastChange) {
  const uint64_t elapsed=now-lastChange;
  return elapsed>=1000?0:static_cast<uint32_t>(1000-elapsed);
}
inline bool allowedPin(int pin) {
  switch (pin) {
    // Avoid flash, strap, UART, input-only and possible WROVER PSRAM pins.
    case 13: case 14: case 18: case 19: case 21: case 22:
    case 23: case 25: case 26: case 27: case 32: case 33: return true;
    default: return false;
  }
}
inline bool overlap(const ScheduleEvent &a, const ScheduleEvent &b) {
  return a.enabled && b.enabled && a.minute == b.minute && (a.days & b.days);
}
// No catch-up after boot or a forward jump; don't execute a minute twice
// on a backward clock correction.
inline bool advanceMinute(int64_t &highWater, int64_t now) {
  if (highWater < 0) { highWater = now; return false; }
  if (now <= highWater) return false;
  highWater = now;
  return true;
}
