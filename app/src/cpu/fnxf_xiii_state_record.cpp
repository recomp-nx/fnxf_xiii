// fnxf_xiii (2027-01-01, from FNXF XIII-2): the record of Direct3D's state and the device brought up to date with each other (rex/ppc/split.h).
#include <rex/ppc/split.h>

#include <cstdint>
#include <cstring>

namespace rex::split {
// (rex/ppc/split.h) Both by the 64-byte line; only lines that are the state's alone.
void PayDevice() noexcept {
  g_any_unpaid = false;
  for (uint32_t l = 0; l < kDeviceLines; l += 8) {
    uint64_t some;
    std::memcpy(&some, g_unpaid + l, 8);
    if (!some)
      continue;
    std::memset(g_unpaid + l, 0, 8);
    for (; some; some &= some - 1) {
      const uint32_t at = (l + uint32_t(__builtin_ctzll(some)) / 8) * kDeviceLine;
      std::memcpy(g_device_host + at, g_state + at, kDeviceLine);
    }
  }
}
void TakeDevice() noexcept {
  g_device_touched = false;
  std::memset(g_device_host, 0, 40);  // its own marks for packets nobody makes
  for (uint32_t l = 0; l < kDeviceLines; l += 8) {
    uint64_t some;
    std::memcpy(&some, g_device_marks + l, 8);
    if (!some)
      continue;
    std::memset(g_device_marks + l, 0, 8);
    for (; some; some &= some - 1) {
      const uint32_t line = l + uint32_t(__builtin_ctzll(some)) / 8, at = line * kDeviceLine;
      if (!StateOffset(at) || std::memcmp(g_state + at, g_device_host + at, kDeviceLine) == 0)
        continue;
      std::memcpy(g_state + at, g_device_host + at, kDeviceLine);
      g_state_marks[line] = 1;
      if (at >= 0x780u && at < 0x2780u) {  // float constants: their group's bit (fnxf_xiii_native_device.h)
        const uint32_t group = (at - 0x780u) / kDeviceLine;
        g_state[(group / 64) * 8 + (group & 63) / 8] |= uint8_t(0x80u >> (group & 7));
      }
    }
  }
}
}  // namespace rex::split
