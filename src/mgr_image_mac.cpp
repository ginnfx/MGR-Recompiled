#include "mgr_image_mac.h"

#include <ImageIO/ImageIO.h>
#include <rex/filesystem.h>

#include <new>

namespace mgr_image {

namespace fs = std::filesystem;

namespace {
constexpr int kMaxHeight = 16384;
}  // namespace

std::vector<uint8_t> LoadRgba(const fs::path& path, int max_width, int& width, int& height) {
  std::vector<uint8_t> pixels;
  CFURLRef url = CFURLCreateFromFileSystemRepresentation(
      nullptr, reinterpret_cast<const UInt8*>(path.c_str()), CFIndex(path.native().size()), false);
  if (!url) return pixels;
  CGImageSourceRef source = CGImageSourceCreateWithURL(url, nullptr);
  CFRelease(url);
  if (!source) return pixels;
  CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, nullptr);
  CFRelease(source);
  if (!image) return pixels;
  width = int(CGImageGetWidth(image));
  height = int(CGImageGetHeight(image));
  if (width > max_width) {
    height = int(int64_t(height) * max_width / width);
    width = max_width;
  }
  if (width <= 0 || height <= 0 || height > kMaxHeight) {
    CGImageRelease(image);
    return {};
  }
  try {
    pixels.resize(size_t(width) * size_t(height) * 4);
  } catch (const std::bad_alloc&) {
    CGImageRelease(image);
    return {};
  }
  CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
  CGContextRef ctx = CGBitmapContextCreate(pixels.data(), size_t(width), size_t(height), 8,
                                           size_t(width) * 4, space,
                                           uint32_t(kCGImageAlphaPremultipliedLast) | uint32_t(kCGBitmapByteOrder32Big));
  CGColorSpaceRelease(space);
  if (ctx) {
    CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
    CGContextDrawImage(ctx, CGRectMake(0, 0, width, height), image);
    CGContextRelease(ctx);
  } else {
    pixels.clear();
  }
  CGImageRelease(image);
  return pixels;
}

fs::path AssetDir(const fs::path& name) {
  const fs::path exe_dir = rex::filesystem::GetExecutableFolder();
  const fs::path beside = exe_dir / name;
  std::error_code ec;
  if (fs::exists(beside, ec)) return beside;
  return exe_dir.parent_path() / "Resources" / name;
}

}  // namespace mgr_image
