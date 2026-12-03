// Checks for the controller remap (vendor/rexglue-sdk/include/rex/input/pad_remap.h,
// added by patches/rexglue-pad-remap.patch).
#include <rex/input/pad_remap.h>

#include <cassert>
#include <cstdio>

using namespace rex::input;

namespace {
constexpr uint16_t kA = 0x1000, kB = 0x2000, kRB = 0x0200, kDpadUp = 0x0001;

PadRemap With(PadInput game, PadInput physical, PadRemap remap = kPadIdentity) {
  remap[static_cast<size_t>(game)] = physical;
  return remap;
}
}  // namespace

int main() {
  assert(ParsePadInput("a") == PadInput::A && ParsePadInput("Start") == PadInput::Start);
  assert(ParsePadInput("LT") == PadInput::LT && !ParsePadInput("") && !ParsePadInput("AB"));

  // Default: the state passes through untouched.
  const PadState pressed{static_cast<uint16_t>(kA | kDpadUp), 10, 200};
  const PadState same = ApplyPadRemap(pressed, kPadIdentity);
  assert(same.buttons == pressed.buttons && same.left_trigger == 10 && same.right_trigger == 200);

  // Swapping A and B; the d-pad is never moved.
  const PadRemap swap = With(PadInput::B, PadInput::A, With(PadInput::A, PadInput::B));
  assert(ApplyPadRemap(pressed, swap).buttons == (kB | kDpadUp));

  // A trigger moved to a button presses it only past the threshold.
  const PadRemap rt_on_rb = With(PadInput::RB, PadInput::RT);
  assert(ApplyPadRemap({0, 0, 200}, rt_on_rb).buttons & kRB);
  assert(!(ApplyPadRemap({0, 0, kPadTriggerThreshold}, rt_on_rb).buttons & kRB));

  // A button moved to a trigger pulls it fully; the trigger left without a
  // source reads 0.
  const PadState rb{kRB, 0, 0};
  const PadState moved = ApplyPadRemap(rb, With(PadInput::LT, PadInput::RB));
  assert(moved.left_trigger == 0xFF && (moved.buttons & kRB));
  assert(ApplyPadRemap({0, 0, 200}, With(PadInput::RT, PadInput::A)).right_trigger == 0);

  // Two game buttons may read the same physical one.
  const PadState both = ApplyPadRemap({kA, 0, 0}, With(PadInput::B, PadInput::A));
  assert(both.buttons == (kA | kB));

  std::puts("pad_remap: ok");
  return 0;
}
