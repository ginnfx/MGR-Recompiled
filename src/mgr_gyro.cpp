// GYRO AIM: while Blade Mode is held (left trigger) the controller's turn rate moves a virtual
// right stick that is added to the real one. Blade Mode's free-angle cut reads the right stick
// as the blade angle (the mouse does the same through the SDK).
#include "mgr_gyro.h"

#include "mgr_gyro_math.h"

#include <SDL3/SDL.h>
#include <rex/cvar.h>

#include <chrono>
#include <cstring>

REXCVAR_DEFINE_INT32(mgr_gyro_aim, 0, "MGR/Game",
                     "Gyro aim in Blade Mode, strength in percent (0 = off). Needs a controller "
                     "with a gyro (DualSense, Switch Pro)");
REXCVAR_DEFINE_BOOL(mgr_gyro_invert_y, false, "MGR/Game", "Invert the vertical gyro direction");

namespace {
// XINPUT_STATE in guest memory (big-endian): packet, then XINPUT_GAMEPAD.
constexpr uint32_t kTriggerLeftOffset = 6;
constexpr uint32_t kThumbRxOffset = 12;
constexpr uint32_t kThumbRyOffset = 14;
constexpr uint32_t kTriggerThreshold = 30;  // XINPUT_GAMEPAD_TRIGGER_THRESHOLD
constexpr int kRescanCalls = 240;           // look for a gyro pad about every 4 s

struct GyroState {
  SDL_Gamepad* pad = nullptr;
  int calls_since_scan = kRescanCalls;
  std::chrono::steady_clock::time_point last{};
  MgrGyroAim aim;
  MgrGyroBias bias;
};
GyroState gyro;  // only the guest input thread calls MgrGyroBlend

// Opens the gyro pad of player one: the one SDL numbers 0, else one with no number yet (-1). Pads
// numbered 1 or higher belong to other players and are never used.
void FindGyroPad() {
  int count = 0;
  SDL_JoystickID* ids = SDL_GetGamepads(&count);
  for (const int wanted_index : {0, -1}) {
    for (int i = 0; ids && i < count && !gyro.pad; ++i) {
      if (SDL_GetGamepadPlayerIndexForID(ids[i]) != wanted_index) continue;
      SDL_Gamepad* pad = SDL_OpenGamepad(ids[i]);
      if (pad && SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO) &&
          SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, true)) {
        gyro.pad = pad;
      } else if (pad) {
        SDL_CloseGamepad(pad);
      }
    }
  }
  SDL_free(ids);
}

int16_t LoadS16(const uint8_t* at) {
  uint16_t raw;
  std::memcpy(&raw, at, sizeof(raw));
  return int16_t(__builtin_bswap16(raw));
}

void StoreS16(uint8_t* at, int16_t value) {
  const uint16_t raw = __builtin_bswap16(uint16_t(value));
  std::memcpy(at, &raw, sizeof(raw));
}
}  // namespace

void MgrGyroBlend(uint8_t* base, uint32_t state) {
  const int strength = REXCVAR_GET(mgr_gyro_aim);
  if (strength <= 0) {
    gyro.aim = {};
    if (gyro.pad) {  // switched off: stop the sensor and let go of the pad
      SDL_SetGamepadSensorEnabled(gyro.pad, SDL_SENSOR_GYRO, false);
      SDL_CloseGamepad(gyro.pad);
      gyro.pad = nullptr;
      gyro.calls_since_scan = kRescanCalls;
    }
    return;
  }
  if (gyro.pad && !SDL_GamepadConnected(gyro.pad)) {
    SDL_CloseGamepad(gyro.pad);
    gyro.pad = nullptr;
  }
  if (!gyro.pad && ++gyro.calls_since_scan >= kRescanCalls) {
    gyro.calls_since_scan = 0;
    FindGyroPad();
  }
  if (!gyro.pad) return;
  const auto now = std::chrono::steady_clock::now();
  const float seconds = std::chrono::duration<float>(now - gyro.last).count();
  gyro.last = now;
  float rate[3] = {};  // rad/s about x (pitch), y (yaw), z (roll)
  const bool have_rate = SDL_GetGamepadSensorData(gyro.pad, SDL_SENSOR_GYRO, rate, 3);
  const bool blade_mode = base[state + kTriggerLeftOffset] > kTriggerThreshold;
  constexpr float kMaxStep = 0.1f;  // a stall (menu, pause) must not jump the angle
  const float dt = seconds < kMaxStep ? seconds : 0.0f;
  const float turn = have_rate ? MgrGyroCorrectAxis(-rate[1], gyro.bias.x) : 0.0f;
  const float tilt_raw = REXCVAR_GET(mgr_gyro_invert_y) ? -rate[0] : rate[0];
  const float tilt = have_rate ? MgrGyroCorrectAxis(tilt_raw, gyro.bias.y) : 0.0f;
  gyro.aim = MgrGyroStep(gyro.aim, turn, tilt, dt, blade_mode, strength);
  if (!blade_mode) return;
  StoreS16(base + state + kThumbRxOffset, MgrGyroAddAxis(LoadS16(base + state + kThumbRxOffset), gyro.aim.x));
  StoreS16(base + state + kThumbRyOffset, MgrGyroAddAxis(LoadS16(base + state + kThumbRyOffset), gyro.aim.y));
}
