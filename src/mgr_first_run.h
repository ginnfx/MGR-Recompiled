// Graphics defaults for a first launch of the packaged app (no mgr.toml yet),
// sized to the GPU. Measured 2026-12-03 on the base M2 (10 GPU cores), gameplay
// unlocked with VSync off: 720p 68 fps, 1080p 60, 1080p + 2x MSAA 55, 1440p 52.
#pragma once

namespace mgr_first_run {

struct Graphics {
  const char* resolution_scale;  // mgr_resolution_scale
  int msaa;                      // mgr_msaa
};

// GPU cores from which each step up still holds 60 fps.
inline constexpr int kCores1080p = 10;  // base M2 and newer base chips
inline constexpr int kCores1440p = 16;  // Pro chips
inline constexpr int kCoresMsaa = 30;   // Max and Ultra chips

// gpu_cores 0 (unknown) keeps the game's 720p.
constexpr Graphics PickGraphics(int gpu_cores) {
  if (gpu_cores >= kCoresMsaa) return {"2", 4};
  if (gpu_cores >= kCores1440p) return {"2", 0};
  if (gpu_cores >= kCores1080p) return {"1.5", 0};
  return {"1", 0};
}

// The Apple GPU's core count from IOKit, 0 when unknown.
int GpuCoreCount();

}  // namespace mgr_first_run
