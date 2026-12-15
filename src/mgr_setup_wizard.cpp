#include "mgr_setup_wizard_internal.h"

#include "mgr_pc_game.h"

namespace mgr_setup_wizard_detail {

// Below a tenth of a GiB (costume packs, the VR missions) MiB reads better.
std::string GiB(uint64_t bytes) {
  constexpr double kMiB = 1024.0 * 1024.0;
  char text[32];
  if (double(bytes) < kGiB / 10) std::snprintf(text, sizeof(text), "%.1f MiB", double(bytes) / kMiB);
  else std::snprintf(text, sizeof(text), "%.2f GiB", double(bytes) / kGiB);
  return text;
}

// Paths under the home folder read as ~/..., which is shorter and doesn't
// put the account name on screen.
std::string Tilde(const fs::path& path) {
  const char* home = std::getenv("HOME");
  const std::string text = path.string();
  if (home && *home && text.rfind(home, 0) == 0) return "~" + text.substr(std::strlen(home));
  return text;
}

std::string Shorten(const std::string& text, size_t max) {
  return text.size() <= max ? text : text.substr(0, max - 1) + "…";
}

bool SDLCALL SetupWizard::WatchPad(void* self, SDL_Event* event) {
  auto* wizard = static_cast<SetupWizard*>(self);
  if (event->type == SDL_EVENT_GAMEPAD_ADDED) {
    if (SDL_Gamepad* pad = SDL_OpenGamepad(event->gdevice.which)) wizard->pads_.push_back(pad);
  } else if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
    uint32_t bit = kPadAny;
    switch (SDL_GetGamepadTypeForID(event->gbutton.which)) {
      case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: bit |= kPadPlayStation; break;
      default: break;
    }
    switch (event->gbutton.button) {
      case SDL_GAMEPAD_BUTTON_DPAD_UP: bit |= kPadUp; break;
      case SDL_GAMEPAD_BUTTON_DPAD_DOWN: bit |= kPadDown; break;
      case SDL_GAMEPAD_BUTTON_SOUTH: bit |= kPadA; break;
      case SDL_GAMEPAD_BUTTON_EAST: bit |= kPadB; break;
      default: break;
    }
    wizard->pad_edges_.fetch_or(bit);
  }
  return true;
}

void SetupWizard::Go(Screen screen) {
  screen_ = screen;
  // Nothing is picked while installing, so a stray Enter does not cancel.
  focus_ = screen == Screen::kInstall ? kNoFocus : 0;
}

void SetupWizard::Finish(bool installed) {
  if (finished_) return;
  finished_ = true;
  REXLOG_INFO("Setup: {}", installed ? "game files ready" : "closed without installing");
  // Xbox 360 files installed: that game runs from now on, not the Steam PC version.
  if (installed) mgr_pc::SetChosen(data_root_, false);
  auto done = std::move(done_);
  Close();
  done(installed);
}

// The cancel question closed with No: back to nothing highlighted.
void SetupWizard::KeepInstalling() {
  confirm_cancel_ = false;
  focus_ = kNoFocus;
}

void SetupWizard::Act(const std::string& id) {
  if (id == "intro-next") { add_content_ = false; Go(Screen::kGame); }
  else if (id == "add-content") { add_content_ = true; Go(Screen::kDlc); }
  else if (id == "add-files") Pick(false);
  else if (id == "add-folder") Pick(true);
  else if (id == "pc-game") UsePcGame();
  else if (id == "game-next") Go(Screen::kDlc);
  else if (id == "add-dlc") PickDlc();
  else if (id == "change-location")
    PickLocation();
  else if (id == "dlc-next") Go(Screen::kSpace);
  else if (id == "install") StartInstall();
  else if (id == "retry") Go(add_content_ ? Screen::kDlc : Screen::kGame);
  else if (id == "cancel") {
    confirm_cancel_ = true;
    focus_ = 0;
  } else if (id == "keep")
    KeepInstalling();
  else if (id == "stop") {
    cancel_ = true;
    confirm_cancel_ = false;
  } else if (id == "play")
    Finish(true);
  else if (id == "quit") Finish(false);
}

void SetupWizard::Back() {
  switch (screen_) {
    case Screen::kGame: Go(Screen::kIntro); break;
    case Screen::kDlc: Go(add_content_ ? Screen::kIntro : Screen::kGame); break;
    case Screen::kSpace: Go(Screen::kDlc); break;
    case Screen::kInstall:
      confirm_cancel_ = !confirm_cancel_;
      focus_ = confirm_cancel_ ? 0 : kNoFocus;  // the question opens on No
      break;
    default: break;
  }
}

void SetupWizard::Content(ui::Panel& p) {
  switch (screen_) {
    case Screen::kIntro: ContentIntro(p); break;
    case Screen::kGame: ContentGame(p); break;
    case Screen::kDlc: ContentDlc(p); break;
    case Screen::kSpace: ContentSpace(p); break;
    case Screen::kInstall: ContentInstall(p); break;
    case Screen::kFailed: ContentFailed(p); break;
    case Screen::kDone: ContentDone(p); break;
  }
}

void SetupWizard::OnDraw(ImGuiIO& io) {
  if (finished_) return;
  // Install worker finished: move on.
  AdvanceWhenInstallFinished();

  // Input: keyboard and mouse through ImGui, controllers through SDL. Prompts
  // follow whichever was used last.
  const uint32_t pad = pad_edges_.exchange(0);
  const bool mouse_moved = io.MouseDelta.x != 0 || io.MouseDelta.y != 0;
  if (pad) { pad_mode_ = true; pad_playstation_ = pad & kPadPlayStation; }
  else if (mouse_moved || ImGui::IsKeyPressed(ImGuiKey_DownArrow) ||
           ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_Enter))
    pad_mode_ = false;
  const bool confirm = ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter) ||
                       ImGui::IsKeyPressed(ImGuiKey_Space) || (pad & kPadA);
  const bool back = ImGui::IsKeyPressed(ImGuiKey_Escape) || (pad & kPadB);

  ImGui::SetNextWindowPos({0, 0});
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGui::Begin("##mgr-setup", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus |
                   ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  // Lay out in design units, then scale every vertex and clip rect we added.
  const float scale = std::max(1.0f, io.DisplaySize.y / ui::kDesignHeight);
  const ImVec2 size{io.DisplaySize.x / scale, io.DisplaySize.y / scale};
  ui::SetScale(scale);
  const int first_vertex = dl->VtxBuffer.Size;
  const int first_command = dl->CmdBuffer.Size;
  const std::string activated = DrawScreen(dl, size, pad, confirm);
  for (int i = first_vertex; i < dl->VtxBuffer.Size; ++i) {
    dl->VtxBuffer[i].pos.x *= scale;
    dl->VtxBuffer[i].pos.y *= scale;
  }
  for (int i = first_command; i < dl->CmdBuffer.Size; ++i) {
    auto& clip = dl->CmdBuffer[i].ClipRect;
    clip = {clip.x * scale, clip.y * scale, clip.z * scale, clip.w * scale};
  }
  ImGui::End();

  if (back) Back();
  if (!activated.empty()) Act(activated);
  else if (const std::string automatic = AutoConfirm(); !automatic.empty()) Act(automatic);
}

void SetupWizard::OpenScreenForTest() {
  const char* name = std::getenv("MGR_SETUP_SCREEN");
  if (!name) return;
  const std::string_view screen = name;
  if (screen == "game") Go(Screen::kGame);
  else if (screen == "dlc") Go(Screen::kDlc);
  else if (screen == "space") Go(Screen::kSpace);
  else if (screen == "done") Go(Screen::kDone);
  else if (screen == "failed") {
    result_ = {false, false, "Could not write ~/Library/Application Support/MGR-Recompiled/game.partial."};
    Go(Screen::kFailed);
  }
}

// Dev/test: MGR_SETUP_AUTO_CONFIRM=1 takes the default button of the content,
// space and done pages, so a hidden run covers pick -> install -> play.
std::string SetupWizard::AutoConfirm() {
  static const bool enabled = [] {
    const char* value = std::getenv("MGR_SETUP_AUTO_CONFIRM");
    return value && value[0] == '1';
  }();
  if (!enabled || dlc_checking_ > 0) return {};
  if (screen_ == Screen::kDlc) {
    std::lock_guard lock(dlc_mutex_);
    return dlc_.empty() && !title_update_ ? std::string{} : std::string("dlc-next");
  }
  if (screen_ == Screen::kSpace) return "install";
  if (screen_ == Screen::kDone) return "play";
  return {};
}

mgr_setup_ui::PromptKeys SetupWizard::FooterKeys() const {
  using mgr_setup_ui::PromptKeys;
  const std::string style = rex::cvar::GetFlagByName("mgr_prompt_style");
  if (style == "keyboard") return PromptKeys::kKeyboard;
  if (style == "xbox") return PromptKeys::kXbox;
  if (style == "playstation" || style == "ps3") return PromptKeys::kPlayStation;
  if (!pad_mode_) return PromptKeys::kKeyboard;
  return pad_playstation_ ? PromptKeys::kPlayStation : PromptKeys::kXbox;
}

std::string SetupWizard::DrawScreen(ImDrawList* dl, ImVec2 size, uint32_t pad, bool confirm) {
  backdrop_.Draw(dl, size, immediate_);
  const char* header = screen_ == Screen::kInstall ? "INSTALLING"
                       : screen_ == Screen::kDone  ? "COMPLETE"
                                                   : "INSTALLER";
  std::string activated =
      panel_.Draw(dl, size, header, [this](ui::Panel& p) { Content(p); }, focus_, confirm, true);
  const int count = panel_.option_count();
  if (count > 0) {
    if (pad & kPadDown || ImGui::IsKeyPressed(ImGuiKey_DownArrow)) focus_ = (focus_ + 1) % count;
    if (pad & kPadUp || ImGui::IsKeyPressed(ImGuiKey_UpArrow)) focus_ = (focus_ + count - 1) % count;
  }
  const bool with_back = screen_ != Screen::kIntro && screen_ != Screen::kDone &&
                         screen_ != Screen::kFailed;
  ui::Prompts(dl, panel_.FooterAnchor(), FooterKeys(), with_back);
  return activated;
}

}  // namespace mgr_setup_wizard_detail

void MgrShowSetupWizard(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                        const MgrSetupPaths& paths, MgrSetupReason reason,
                        std::function<void(bool)> done) {
  // ImGuiDialog registers itself with the drawer and deletes itself on Close().
  new mgr_setup_wizard_detail::SetupWizard(drawer, immediate, paths, reason, std::move(done));
}
