// The main screen's refresh rate, for the FRAME RATE option's Match Display.
#pragma once

#include <cstdint>

// Highest refresh rate of the main screen in Hz (120 on ProMotion), 60 when unknown.
uint32_t MgrDisplayRefreshHz();
