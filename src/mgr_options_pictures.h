// The picture beside each Options row: a zoomed in-game crop of the effect when one
// ships (assets/options, made by tools/assets/make_option_pictures.py), otherwise an
// original text-free diagram drawn at run time. mgr_native_options.cpp swaps it into
// the retail UI sprite's texture.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mgr_pictures {

// The retail sprite's texture is 512x512 and the sprite shows its top-left corner
// 1:1, from screen (700, 118) (traced 2026-11-26 with a grid). The controller drawing
// fills x 35..385, y 5..400; two small atlas pieces for the cursor arrows sit at
// (432..464, 8..14) and (5..20, 460..475) and must not be touched. The region we own
// is (0, 0, kRegionWidth, kRegionHeight); the picture itself is kPictureSize square.
constexpr uint32_t kTextureSize = 512;
constexpr int kRegionWidth = 420;
constexpr int kRegionHeight = 448;
constexpr int kPictureSize = 420;

// A decoded crop, RGBA8. Only kPictureSize squares are used.
struct Photo {
  int width = 0, height = 0;
  std::vector<uint8_t> rgba;
};

// RGBA (straight alpha) kTextureSize^2 image for the row `key` set to `value`
// (the cvar's current value text). With a photo the crop fills the panel; without one
// (or with one of the wrong size) the diagram is drawn. Unknown rows get a neutral panel.
std::vector<uint8_t> RenderOptionPicture(std::string_view key, std::string_view value,
                                         const Photo* photo = nullptr);

// True when `key` has a drawn diagram (rows without one need a photo).
bool HasDiagram(std::string_view key);

// A fully clear kTextureSize^2 image: the sprite draws nothing, frame included.
std::vector<uint8_t> BlankPicture();

// False for rows a picture cannot show (fullscreen, frame rate, mouse, skips...):
// the Options page hides the side picture on them.
bool HasPicture(std::string_view key);

// "<key>_<value>.jpg", or empty when the value cannot be a plain file name.
std::string PhotoFileName(std::string_view key, std::string_view value);

}  // namespace mgr_pictures
