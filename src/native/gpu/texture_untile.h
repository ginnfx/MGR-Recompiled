/**
 * @file    gpu/texture_untile.h
 * @brief   Inline Xenos 2D tile addressing and per-block endian swap for the
 *          texture mirror's untile loop.
 *
 * The runtime has the same functions (texture_util::GetTiledOffset2D,
 * texture_conversion::CopySwapBlock), but they live in librexruntime, so the
 * untile loop paid two calls through dyld stubs for every 8 or 16 byte block.
 * TiledOffset2D is the runtime's formula (Xenia, BSD 3-Clause, after UModel's
 * UnTexture.cpp); tests/texture_untile_test.cpp checks both against the runtime.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <rex/graphics/xenos.h>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace mgrn::gpu::untile {

// Tiles are 32x32 blocks.
constexpr uint32_t kTileWidthHeight = 32;

inline int32_t TiledOffset2D(int32_t x, int32_t y, uint32_t pitch, uint32_t bytes_per_block_log2) {
  pitch = (pitch + kTileWidthHeight - 1) & ~(kTileWidthHeight - 1);
  // Top bits of coordinates.
  const int32_t macro = ((x >> 5) + (y >> 5) * int32_t(pitch >> 5)) << (bytes_per_block_log2 + 7);
  // Lower bits of coordinates (result is 6-bit value).
  const int32_t micro = ((x & 7) + ((y & 0xE) << 2)) << bytes_per_block_log2;
  // Mix micro/macro + add few remaining x/y bits.
  const int32_t offset = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 1) << 4);
  // Mix bits again.
  return ((offset & ~0x1FF) << 3) + ((y & 16) << 7) + ((offset & 0x1C0) << 2) +
         (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (offset & 0x3F);
}

namespace detail {

inline uint16_t Bswap(uint16_t v) { return __builtin_bswap16(v); }
inline uint32_t Bswap(uint32_t v) { return __builtin_bswap32(v); }

template <typename Lane, typename Fn>
inline void SwapLanes(uint8_t* dst, const uint8_t* src, size_t length, Fn swap) {
  for (size_t i = 0; i + sizeof(Lane) <= length; i += sizeof(Lane)) {
    Lane v;
    std::memcpy(&v, src + i, sizeof(v));
    v = swap(v);
    std::memcpy(dst + i, &v, sizeof(v));
  }
}

inline void SwapScalar(rex::graphics::xenos::Endian endian, uint8_t* dst, const uint8_t* src,
                       size_t length) {
  using rex::graphics::xenos::Endian;
  switch (endian) {
    case Endian::k8in16:
      SwapLanes<uint16_t>(dst, src, length, [](uint16_t v) { return Bswap(v); });
      break;
    case Endian::k8in32:
      SwapLanes<uint32_t>(dst, src, length, [](uint32_t v) { return Bswap(v); });
      break;
    case Endian::k16in32:
      SwapLanes<uint32_t>(dst, src, length, [](uint32_t v) { return (v >> 16) | (v << 16); });
      break;
    default: std::memcpy(dst, src, length); break;
  }
}

}  // namespace detail

// Same result as texture_conversion::CopySwapBlock for one block.
inline void SwapBlock(rex::graphics::xenos::Endian endian, uint8_t* dst, const uint8_t* src,
                      size_t length) {
#if defined(__aarch64__)
  using rex::graphics::xenos::Endian;
  if (length == 16) {
    uint8x16_t v = vld1q_u8(src);
    switch (endian) {
      case Endian::k8in16: v = vrev16q_u8(v); break;
      case Endian::k8in32: v = vrev32q_u8(v); break;
      case Endian::k16in32: v = vreinterpretq_u8_u16(vrev32q_u16(vreinterpretq_u16_u8(v))); break;
      default: break;
    }
    vst1q_u8(dst, v);
    return;
  }
  if (length == 8) {
    uint8x8_t v = vld1_u8(src);
    switch (endian) {
      case Endian::k8in16: v = vrev16_u8(v); break;
      case Endian::k8in32: v = vrev32_u8(v); break;
      case Endian::k16in32: v = vreinterpret_u8_u16(vrev32_u16(vreinterpret_u16_u8(v))); break;
      default: break;
    }
    vst1_u8(dst, v);
    return;
  }
#endif
  detail::SwapScalar(endian, dst, src, length);
}

}  // namespace mgrn::gpu::untile
