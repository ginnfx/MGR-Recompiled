// Image files decoded with ImageIO (macOS).
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace mgr_image {

// RGBA8 (premultiplied alpha) pixels of a JPEG or PNG, scaled down to at most
// max_width wide. Empty when the file is missing or cannot be decoded.
std::vector<uint8_t> LoadRgba(const std::filesystem::path& path, int max_width, int& width, int& height);

// The folder of bundled art `name` (beside the executable in a build, in
// Contents/Resources in the app).
std::filesystem::path AssetDir(const std::filesystem::path& name);

}  // namespace mgr_image
