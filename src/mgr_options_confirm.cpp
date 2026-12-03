#include "mgr_options_confirm.h"

#include <array>
#include <utility>

namespace mgr_options_confirm {
namespace {
constexpr std::array<std::string_view, 5> kConfirmKeys = {"fullscreen", "mgr_frame_rate", "mgr_vsync",
                                                          "mgr_upscaler", "mgr_msaa"};
}  // namespace

bool NeedsConfirm(std::string_view key) {
  for (std::string_view k : kConfirmKeys)
    if (k == key) return true;
  return false;
}

void Confirm::Begin(std::string_view key, std::string_view old_value, Clock::time_point now) {
  if (!change_ || change_->key != key) {
    // A second row changed while one is pending: the first is kept as it is.
    change_ = Change{std::string(key), std::string(old_value)};
  }
  deadline_ = now + std::chrono::seconds(kConfirmSeconds);
}

int Confirm::SecondsLeft(Clock::time_point now) const {
  if (!change_) return 0;
  if (now >= deadline_) return 0;
  const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline_ - now).count();
  return int((left + 999) / 1000);
}

std::optional<Confirm::Change> Confirm::Expired(Clock::time_point now) {
  if (!change_ || now < deadline_) return std::nullopt;
  return Revert();
}

std::optional<Confirm::Change> Confirm::Revert() {
  std::optional<Change> change = std::move(change_);
  change_.reset();
  return change;
}

}  // namespace mgr_options_confirm
