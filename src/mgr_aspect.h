// The aspect ratio in use (mgr_aspect_ratio, mgr_aspect_math.h).
#pragma once

#include <cstdint>

// Re-reads mgr_aspect_ratio and, for AUTOMATIC, the main display's shape. Called
// once per present, from the render thread only.
void MgrAspectRefresh();
// Width over height of the picture the game is composed and presented at.
double MgrAspect();
