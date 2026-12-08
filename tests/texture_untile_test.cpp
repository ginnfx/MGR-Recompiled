// Checks the inline untile helpers (src/native/gpu/texture_untile.h) against
// the runtime functions they replace in the texture mirror loops.
#include "gpu/texture_untile.h"

#include <rex/graphics/pipeline/texture/conversion.h>
#include <rex/graphics/pipeline/texture/util.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

namespace tu = rex::graphics::texture_util;
namespace tc = rex::graphics::texture_conversion;
using rex::graphics::xenos::Endian;
namespace untile = mgrn::gpu::untile;

int failures = 0;

void Expect(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
  }
}

void TestTiledOffsets() {
  for (uint32_t bpb_log2 = 0; bpb_log2 <= 4; ++bpb_log2) {
    for (uint32_t pitch : {1u, 31u, 32u, 33u, 64u, 160u, 1280u}) {
      for (int32_t y = 0; y < 96; ++y) {
        for (int32_t x = 0; x < int32_t(pitch) + 40; ++x) {
          if (untile::TiledOffset2D(x, y, pitch, bpb_log2) !=
              tu::GetTiledOffset2D(x, y, pitch, bpb_log2)) {
            std::fprintf(stderr, "offset x=%d y=%d pitch=%u bpb_log2=%u\n", x, y, pitch, bpb_log2);
            Expect(false, "TiledOffset2D matches GetTiledOffset2D");
            return;
          }
        }
      }
    }
  }
}

void TestSwapBlocks() {
  std::array<uint8_t, 16> src{};
  for (size_t i = 0; i < src.size(); ++i) src[i] = uint8_t(0x10 + i * 7);
  for (Endian endian : {Endian::kNone, Endian::k8in16, Endian::k8in32, Endian::k16in32}) {
    for (size_t length : {size_t(1), size_t(2), size_t(4), size_t(8), size_t(16)}) {
      if ((endian == Endian::k8in16 && length < 2) ||
          ((endian == Endian::k8in32 || endian == Endian::k16in32) && length < 4)) {
        continue;
      }
      std::array<uint8_t, 16> want{}, got{};
      if (endian == Endian::k16in32) {
        // Reference, not the runtime: the SDK's CopySwapBlock passed a byte
        // length as a 32-bit word count here and wrote 4x the block
        // (patches/rexglue-swap16in32-length.patch), and this test may load
        // the unpatched SDK runtime.
        for (size_t i = 0; i + 4 <= length; i += 4) {
          want[i] = src[i + 2];
          want[i + 1] = src[i + 3];
          want[i + 2] = src[i];
          want[i + 3] = src[i + 1];
        }
      } else {
        tc::CopySwapBlock(endian, want.data(), src.data(), length);
      }
      untile::SwapBlock(endian, got.data(), src.data(), length);
      if (std::memcmp(want.data(), got.data(), length) != 0) {
        std::fprintf(stderr, "endian=%u length=%zu\n", unsigned(endian), length);
        Expect(false, "SwapBlock matches CopySwapBlock");
      }
    }
  }
}

}  // namespace

int main() {
  TestTiledOffsets();
  TestSwapBlocks();
  if (failures) return EXIT_FAILURE;
  std::puts("texture untile: ok");
  return EXIT_SUCCESS;
}
