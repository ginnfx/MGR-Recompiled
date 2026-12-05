// Motor speed at a chosen strength in percent (unit tested).
#pragma once

#include <algorithm>
#include <cstdint>

constexpr uint16_t MgrScaleRumble(uint16_t speed, int percent) {
  return uint16_t(uint32_t(speed) * uint32_t(std::clamp(percent, 0, 100)) / 100);
}
