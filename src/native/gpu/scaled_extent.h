/**
 * @file    gpu/scaled_extent.h
 * @brief   Guest extents against scaled host targets, with the one rounding
 *          the targets are made with. Upscaler input scales are not multiples
 *          of 1/8 (balanced at 1.5 is 0.882), so guest * scale is often not a
 *          whole number and float compares against the host size fail.
 */
#pragma once

#include <algorithm>
#include <cmath>

#include <rex/types.h>

namespace mgrn::gpu {

// Host size of a guest extent at 'scale' (round to nearest, at least 1).
inline u32 ScaledExtent(u32 extent, f32 scale) {
  return std::max(1u, u32(f32(extent) * scale + 0.5f));
}

// Guest extent a host size of 'scale' stands for.
inline u32 GuestExtentOf(u32 host, f32 scale) { return u32(std::lround(f32(host) / scale)); }

// A guest span ending at 'guest_end' stays inside a host extent of 'host'.
inline bool GuestSpanFits(u32 guest_end, f32 scale, u32 host) {
  return ScaledExtent(guest_end, scale) <= host;
}

// A guest extent covers a host extent of 'host' exactly.
inline bool GuestSpanMatches(u32 guest, f32 scale, u32 host) {
  return ScaledExtent(guest, scale) == host;
}

}  // namespace mgrn::gpu
