// Gyro aim in Blade Mode (mgr_gyro.cpp).
#pragma once

#include <cstdint>

// Called from XamInputGetState for player one after the SDK filled the guest
// XINPUT_STATE at `state`: adds the gyro angle to the right stick while the
// left trigger (Blade Mode) is held.
void MgrGyroBlend(uint8_t* base, uint32_t state);
