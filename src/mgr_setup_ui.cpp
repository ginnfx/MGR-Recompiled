#include "mgr_setup_ui.h"

#include <ImageIO/ImageIO.h>
#include <rex/filesystem.h>
#include <rex/ui/immediate_drawer.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace mgr_setup_ui {
namespace {

namespace fs = std::filesystem;

constexpr float kArtLeft = 0.0f;  // the key art fills the screen, as the game's menu backgrounds do
// The blue the game's menus wash their backgrounds with.
constexpr ImU32 kMenuTint = IM_COL32(4, 22, 34, 255);
constexpr ImWchar kGlyphRanges[] = {0x0020, 0x00FF, 0x2010, 0x2027, 0x2190, 0x2193, 0};
// The percentage size only ever draws these, which keeps the atlas (uploaded
// in one piece) inside the renderer's 16 MB upload chunk.
constexpr ImWchar kPercentGlyphs[] = {'%', '%', '0', '9', 0};
constexpr int kMaxBackdropWidth = 1920;

Fonts g_fonts;
float g_scale = 1.0f;

ImU32 WithAlpha(ImU32 color, float alpha) {
  return (color & ~IM_COL32_A_MASK) | (ImU32(std::clamp(alpha, 0.0f, 1.0f) * 255.0f) << IM_COL32_A_SHIFT);
}

ImFont* AddFont(ImFontAtlas* atlas, const char* file, float size,
              const ImWchar* glyphs = kGlyphRanges) {
  const fs::path path = AssetDir() / "fonts" / file;
  if (!fs::exists(path)) return nullptr;
  ImFontConfig cfg;
  cfg.RasterizerDensity = 2.0f;  // sharp on Retina; layout stays in points
  // One atlas sample per glyph pixel: oversampling plus the design-unit scale
  // is what made the old screens look thin and soft.
  cfg.OversampleH = 1;
  cfg.OversampleV = 1;
  cfg.PixelSnapH = true;
  cfg.GlyphRanges = glyphs;
  return atlas->AddFontFromFileTTF(path.c_str(), size, &cfg);
}

// Decodes an image file to RGBA8 with ImageIO.
std::vector<uint8_t> LoadRgba(const fs::path& path, int& width, int& height) {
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
  if (width > kMaxBackdropWidth) {  // one upload, and more than enough behind a panel
    height = int(int64_t(height) * kMaxBackdropWidth / width);
    width = kMaxBackdropWidth;
  }
  pixels.resize(size_t(width) * size_t(height) * 4);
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

void DrawTick(ImDrawList* dl, ImVec2 p, int state) {
  if (state == 1) {
    dl->AddLine({p.x, p.y + 6}, {p.x + 4, p.y + 10}, kIce, 1.6f);
    dl->AddLine({p.x + 4, p.y + 10}, {p.x + 11, p.y + 2}, kIce, 1.6f);
  } else if (state == 2) {
    dl->AddLine({p.x + 1, p.y + 1}, {p.x + 10, p.y + 10}, kRedHot, 1.6f);
    dl->AddLine({p.x + 10, p.y + 1}, {p.x + 1, p.y + 10}, kRedHot, 1.6f);
  } else {
    dl->AddCircleFilled({p.x + 3, p.y + 6}, 1.2f, kAsh);
    dl->AddCircleFilled({p.x + 8, p.y + 6}, 1.2f, kAsh);
  }
}

void KeyCap(ImDrawList* dl, ImVec2& cursor, std::string_view key, ImU32 color, bool round) {
  const auto& f = GetFonts();
  ImFont* font = f.mono_small ? f.mono_small : ImGui::GetFont();
  const float text_w = font->CalcTextSizeA(font->LegacySize, FLT_MAX, 0, key.data(),
                                           key.data() + key.size()).x;
  const float w = round ? 22.0f : std::max(22.0f, text_w + 12.0f);
  const ImVec2 a{cursor.x, cursor.y - 16}, b{cursor.x + w, cursor.y + 6};
  if (round)
    dl->AddCircle({(a.x + b.x) / 2, (a.y + b.y) / 2}, 11.0f, color, 0, 1.2f);
  else
    dl->AddRect(a, b, color, 0, 0, 1.0f);
  Text(dl, font, {a.x + (w - text_w) / 2, a.y + 5}, round ? color : kBone, key);
  cursor.x += w + 7;
}

}  // namespace

const Fonts& GetFonts() { return g_fonts; }

void SetScale(float scale) { g_scale = scale; }

bool MouseIn(ImVec2 a, ImVec2 b) {
  const ImVec2 m = ImGui::GetIO().MousePos;
  const float x = m.x / g_scale, y = m.y / g_scale;
  return x >= a.x && x < b.x && y >= a.y && y < b.y;
}

fs::path AssetDir() {
  const fs::path exe_dir = rex::filesystem::GetExecutableFolder();
  const fs::path beside = exe_dir / "setup";
  if (fs::exists(beside)) return beside;
  return exe_dir.parent_path() / "Resources" / "setup";
}

void LoadFonts(ImFontAtlas* atlas) {
  // One family: medium caps for the bar, rows and prompts (the game's menu lettering),
  // regular for running text.
  g_fonts.big = AddFont(atlas, "IBMPlexSansCondensed-Medium.ttf", 76.0f, kPercentGlyphs);
  g_fonts.bar = AddFont(atlas, "IBMPlexSansCondensed-Medium.ttf", 20.0f);
  g_fonts.row = AddFont(atlas, "IBMPlexSansCondensed-Medium.ttf", 26.0f);
  g_fonts.help = AddFont(atlas, "IBMPlexSansCondensed-Medium.ttf", 24.0f);
  g_fonts.prompt = AddFont(atlas, "IBMPlexSansCondensed-Medium.ttf", 22.0f);
  g_fonts.body = AddFont(atlas, "IBMPlexSansCondensed-Regular.ttf", 19.0f);
  g_fonts.label = AddFont(atlas, "IBMPlexSansCondensed-Medium.ttf", 15.0f);
  g_fonts.mono = AddFont(atlas, "IBMPlexMono-Regular.ttf", 15.0f);
  g_fonts.mono_small = AddFont(atlas, "IBMPlexMono-Regular.ttf", 13.0f);
}

void Backdrop::Draw(ImDrawList* dl, ImVec2 size, rex::ui::ImmediateDrawer* drawer) {
  dl->AddRectFilled({0, 0}, size, kStorm);
  if (!tried_ && drawer) {
    tried_ = true;
    int w = 0, h = 0;
    const auto pixels = LoadRgba(AssetDir() / "background.jpg", w, h);
    if (!pixels.empty()) {
      texture_ = drawer->CreateTexture(uint32_t(w), uint32_t(h),
                                       rex::ui::ImmediateTextureFilter::kLinear, false,
                                       pixels.data());
      width_ = w;
      height_ = h;
      if (!texture_) tried_ = false;  // device not ready yet; retry next frame
    }
  }
  if (texture_) {
    // Cover the area right of kArtLeft, cropping around the subject.
    const ImVec2 a{size.x * kArtLeft, 0}, b = size;
    const float area_aspect = (b.x - a.x) / b.y;
    const float image_aspect = float(width_) / float(height_);
    ImVec2 uv0{0, 0}, uv1{1, 1};
    if (image_aspect > area_aspect) {
      const float span = area_aspect / image_aspect;
      uv0.x = (1 - span) * 0.55f;
      uv1.x = uv0.x + span;
    } else {
      const float span = image_aspect / area_aspect;
      uv0.y = (1 - span) * 0.22f;
      uv1.y = uv0.y + span;
    }
    dl->AddImage(reinterpret_cast<ImTextureID>(texture_.get()), a, b, uv0, uv1,
                 IM_COL32(230, 230, 230, 255));
  }
  // A blue wash over everything, darker behind the list, then scanlines.
  dl->AddRectFilled({0, 0}, size, WithAlpha(kMenuTint, .55f));
  const float x55 = size.x * 0.55f;
  dl->AddRectFilledMultiColor({0, 0}, {x55, size.y}, WithAlpha(kVoid, .70f), WithAlpha(kVoid, 0),
                              WithAlpha(kVoid, 0), WithAlpha(kVoid, .70f));
  dl->AddRectFilledMultiColor({0, size.y * 0.7f}, size, WithAlpha(kVoid, 0), WithAlpha(kVoid, 0),
                              WithAlpha(kVoid, .6f), WithAlpha(kVoid, .6f));
  for (float y = 0; y < size.y; y += 3.0f)
    dl->AddLine({0, y}, {size.x, y}, IM_COL32(0, 0, 0, 40));
}

void Text(ImDrawList* dl, ImFont* font, ImVec2 pos, ImU32 color, std::string_view text) {
  if (!font) font = ImGui::GetFont();
  dl->AddText(font, font->LegacySize, pos, color, text.data(), text.data() + text.size());
}

float SpacedWidth(ImFont* font, std::string_view text, float spacing, float size) {
  if (!font) font = ImGui::GetFont();
  if (size <= 0) size = font->LegacySize;
  const float w = font->CalcTextSizeA(size, FLT_MAX, 0, text.data(), text.data() + text.size()).x;
  return w + spacing * float(text.size());
}

void SpacedText(ImDrawList* dl, ImFont* font, ImVec2 pos, ImU32 color, std::string_view text,
                float spacing, float size) {
  if (!font) font = ImGui::GetFont();
  if (size <= 0) size = font->LegacySize;
  for (size_t i = 0; i < text.size();) {
    // Step one UTF-8 code point at a time.
    size_t n = 1;
    const auto c = static_cast<unsigned char>(text[i]);
    if (c >= 0xF0) n = 4; else if (c >= 0xE0) n = 3; else if (c >= 0xC0) n = 2;
    n = std::min(n, text.size() - i);
    const char* s = text.data() + i;
    dl->AddText(font, size, pos, color, s, s + n);
    pos.x += font->CalcTextSizeA(size, FLT_MAX, 0, s, s + n).x + spacing;
    i += n;
  }
}

void Panel::Begin(ImDrawList* dl, float x, float y, float width, bool measure) {
  dl_ = dl;
  x_ = x;
  y_ = y;
  width_ = width;
  measure_ = measure;
  option_count_ = 0;
  title_.clear();
  help_.clear();
}

// Laid out like the game's own menus (Options, 1280x720 captures scaled by 1.25 to the
// 900-unit design height): a bar on the left with the page title running up it, the
// list to its right, the help line bottom right and the prompts bottom left.
std::string Panel::Draw(ImDrawList* dl, ImVec2 screen, std::string_view fallback_title,
                        const Content& content, int& focus, bool confirm, bool mouse_enabled) {
  const float left = std::min(kMenuLeft, screen.x * 0.08f);
  const float column = left + kBarWidth + kBarGap;
  const float width = std::min(kColumnWidth, screen.x - column - left);
  focus_ = &focus;
  confirm_ = false;
  mouse_enabled_ = false;
  activated_.clear();
  Begin(dl, column, kMenuTop, width, true);
  content(*this);
  const float list_bottom = y_;
  if (option_count_ > 0) focus = std::clamp(focus, 0, option_count_ - 1);

  const std::string title = title_.empty() ? std::string(fallback_title) : title_;
  DrawBar(dl, {left, kMenuTop}, std::max(list_bottom, kMenuTop + kMinBarHeight) - kMenuTop, title);

  confirm_ = confirm;
  mouse_enabled_ = mouse_enabled;
  const float help_top = screen.y - kHelpBottom;
  dl->PushClipRect({column - 8, kMenuTop - 4}, {column + width + 8, help_top - 8}, true);
  Begin(dl, column, kMenuTop, width, false);
  content(*this);
  dl->PopClipRect();
  DrawHelp(dl, {screen.x - left, help_top}, std::min(kHelpWidth, screen.x - 2 * left), help_);
  footer_anchor_ = {left, screen.y - kPromptBottom};
  focus_ = nullptr;
  return activated_;
}

void Panel::DrawBar(ImDrawList* dl, ImVec2 top_left, float height, const std::string& title) {
  ImFont* font = GetFonts().bar;
  std::string upper(title);
  for (auto& c : upper) c = char(std::toupper(static_cast<unsigned char>(c)));
  const float spacing = 4.0f;
  const float size = font ? font->LegacySize : 0.0f;
  const float text_w = font ? SpacedWidth(font, upper, spacing, size) : 0.0f;
  // A long title makes the bar longer; it is drawn level, then turned to read upwards.
  height = std::max(height, text_w + 2 * kBarInset);
  const ImVec2 b{top_left.x + kBarWidth, top_left.y + height};
  dl->AddRectFilled(top_left, b, WithAlpha(kIce, .85f));
  if (!font || upper.empty()) return;
  const ImVec2 centre{top_left.x + kBarWidth / 2, b.y - kBarInset - text_w / 2};
  const int first = dl->VtxBuffer.Size;
  SpacedText(dl, font, {centre.x - text_w / 2, centre.y - size / 2}, kVoid, upper, spacing, size);
  for (int i = first; i < dl->VtxBuffer.Size; ++i) {
    ImVec2& p = dl->VtxBuffer[i].pos;
    const ImVec2 d{p.x - centre.x, p.y - centre.y};
    p = {centre.x + d.y, centre.y - d.x};  // -90 degrees
  }
}

void Panel::DrawHelp(ImDrawList* dl, ImVec2 top_right, float wrap, const std::string& text) {
  ImFont* font = GetFonts().help;
  if (!font || text.empty()) return;
  // Right-aligned lines, like the game's description text.
  float y = top_right.y;
  const char* line = text.c_str();
  const char* end = line + text.size();
  while (line < end) {
    const char* next = font->CalcWordWrapPosition(font->LegacySize, line, end, wrap);
    if (next == line) next = line + 1;
    const float w = font->CalcTextSizeA(font->LegacySize, FLT_MAX, 0, line, next).x;
    dl->AddText(font, font->LegacySize, {top_right.x - w, y}, kBone, line, next);
    y += font->LegacySize + 6;
    line = next;
    while (line < end && (*line == ' ' || *line == '\n')) ++line;
  }
}


void Panel::Heading(std::string_view text) { title_ = text; }

void Panel::Help(std::string_view text) {
  if (!help_.empty()) help_ += '\n';
  help_ += text;
}

void Panel::Paragraph(std::string_view text, ImU32 color, ImFont* font) {
  if (!font) font = GetFonts().body ? GetFonts().body : ImGui::GetFont();
  const float h = font->CalcTextSizeA(font->LegacySize, FLT_MAX, width_, text.data(), text.data() + text.size()).y;
  if (!measure_)
    dl_->AddText(font, font->LegacySize, {x_, y_}, color, text.data(), text.data() + text.size(), width_);
  y_ += h + 12;
}

void Panel::Facts(const std::vector<Fact>& facts) {
  const auto& f = GetFonts();
  for (const auto& fact : facts) {
    ImFont* font = fact.mono ? f.mono : f.body;
    const float h = font->CalcTextSizeA(font->LegacySize, FLT_MAX, width_, fact.value.c_str()).y;
    if (!measure_) {
      SpacedText(dl_, f.label, {x_, y_}, kAsh, fact.label, 2.0f);
      dl_->AddText(font, font->LegacySize, {x_, y_ + f.label->LegacySize + 2}, kBone, fact.value.c_str(), nullptr,
                   width_);
    }
    y_ += f.label->LegacySize + 2 + h + 12;
  }
}

void Panel::Checks(const std::vector<CheckRow>& rows) {
  const auto& f = GetFonts();
  for (const auto& row : rows) {
    if (!measure_) {
      const float dim = row.state == 0 ? 0.5f : 1.0f;
      DrawTick(dl_, {x_, y_ + 8}, row.state);
      Text(dl_, f.body, {x_ + 26, y_ + 2}, WithAlpha(kBone, dim), row.label);
      const float vw = f.mono->CalcTextSizeA(f.mono->LegacySize, FLT_MAX, 0, row.value.c_str()).x;
      Text(dl_, f.mono, {x_ + width_ - vw, y_ + 6}, row.state == 2 ? kRedHot : kAsh, row.value);
    }
    y_ += 34;
  }
  y_ += 6;
}

void Panel::Alert(std::string_view text, ImU32 accent) {
  ImFont* font = GetFonts().body;
  const float wrap = width_ - 24;
  const float h = font->CalcTextSizeA(font->LegacySize, FLT_MAX, wrap, text.data(), text.data() + text.size()).y + 20;
  if (!measure_) {
    dl_->AddRectFilled({x_, y_}, {x_ + width_, y_ + h}, WithAlpha(kVoid, .55f));
    dl_->AddRectFilled({x_, y_}, {x_ + 3, y_ + h}, accent);
    dl_->AddText(font, font->LegacySize, {x_ + 16, y_ + 10}, kBone, text.data(), text.data() + text.size(), wrap);
  }
  y_ += h + 12;
}

void Panel::Progress(float fraction, std::string_view big, std::string_view caption) {
  const auto& f = GetFonts();
  if (!measure_) {
    Text(dl_, f.big, {x_, y_}, kBone, big);
    const float bw = f.big->CalcTextSizeA(f.big->LegacySize, FLT_MAX, 0, big.data(), big.data() + big.size()).x;
    SpacedText(dl_, f.label, {x_ + bw + 14, y_ + f.big->LegacySize * 0.62f}, kAsh, caption, 2.0f);
    const float by = y_ + f.big->LegacySize + 8;
    dl_->AddRectFilled({x_, by}, {x_ + width_, by + 4}, WithAlpha(kBone, .12f));
    dl_->AddRectFilled({x_, by}, {x_ + width_ * std::clamp(fraction, 0.0f, 1.0f), by + 4}, kIce);
  }
  y_ += f.big->LegacySize + 8 + 4 + 18;
}

void Panel::Stats(const std::vector<Fact>& stats) {
  const auto& f = GetFonts();
  const float col = width_ / float(std::max<size_t>(1, stats.size()));
  if (!measure_) {
    for (size_t i = 0; i < stats.size(); ++i) {
      const float sx = x_ + col * float(i);
      SpacedText(dl_, f.label, {sx, y_}, kAsh, stats[i].label, 2);
      Text(dl_, f.mono, {sx, y_ + 18}, kBone, stats[i].value);
    }
  }
  y_ += 44;
}

void Panel::Log(const std::vector<std::pair<std::string, bool>>& lines) {
  const auto& f = GetFonts();
  for (const auto& [text, current] : lines) {
    if (!measure_) {
      if (current) dl_->AddTriangleFilled({x_, y_ + 4}, {x_, y_ + 12}, {x_ + 6, y_ + 8}, kIce);
      else DrawTick(dl_, {x_ - 2, y_ + 1}, 1);
      Text(dl_, f.mono, {x_ + 18, y_}, current ? kBone : kAsh, text);
    }
    y_ += 19;
  }
  y_ += 8;
}

// A row of the game's lists: grey caps, the selected one bright on a light band.
void Panel::Option(std::string id, std::string_view label, std::string_view hint, bool quiet) {
  const auto& f = GetFonts();
  const int index = option_count_++;
  if (!measure_) {
    const ImVec2 a{x_ - 6, y_}, b{x_ + width_, y_ + kRowHeight};
    const bool hovered = mouse_enabled_ && MouseIn(a, b);
    const ImVec2 delta = ImGui::GetIO().MouseDelta;
    if (hovered && delta.x * delta.x + delta.y * delta.y > 0) *focus_ = index;
    const bool focused = *focus_ == index;
    if (focused) dl_->AddRectFilled(a, b, kBand);
    std::string upper(label);
    for (auto& ch : upper) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    const ImU32 color = focused ? kIce : quiet ? WithAlpha(kAsh, .7f) : kAsh;
    SpacedText(dl_, f.row, {x_, y_ + (kRowHeight - f.row->LegacySize) / 2}, color, upper, kRowSpacing);
    if (!hint.empty()) {
      const float hw = SpacedWidth(f.label, hint, 1.0f);
      SpacedText(dl_, f.label, {b.x - 12 - hw, y_ + (kRowHeight - f.label->LegacySize) / 2}, kAsh, hint, 1.0f);
    }
    if ((hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) || (focused && confirm_)) activated_ = std::move(id);
  }
  y_ += kRowHeight;
}

// The game's prompt row, bottom left: an outlined key, then the action in caps.
void Prompts(ImDrawList* dl, ImVec2 left_baseline, bool pad, bool with_back) {
  const auto& f = GetFonts();
  struct Item { std::string_view key; std::string_view label; bool round; };
  std::vector<Item> items = {{pad ? "+" : "↑↓", "SELECT", false}, {pad ? "A" : "ENTER", "CONFIRM", pad}};
  if (with_back) items.push_back({pad ? "B" : "ESC", "BACK", pad});
  ImVec2 cursor = left_baseline;
  for (const auto& item : items) {
    KeyCap(dl, cursor, item.key, kBone, item.round);
    SpacedText(dl, f.prompt, {cursor.x, cursor.y - f.prompt->LegacySize + 4}, kBone, item.label, 1.0f);
    cursor.x += SpacedWidth(f.prompt, item.label, 1.0f) + 22;
  }
}

}  // namespace mgr_setup_ui
