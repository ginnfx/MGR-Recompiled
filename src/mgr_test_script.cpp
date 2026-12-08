// Diagnostic test driver. MGR_TEST_SCRIPT=<file> holds one event per line,
// keyed to the guest present count (frame 1 = first VdSwap):
//
//   <frame> press <BUTTON[+BUTTON...]> [hold_frames=4]
//   <frame> stick <lx> <ly> [hold_frames=4]       left stick, -32768..32767 (live too)
//   <frame> rstick <rx> <ry> [hold_frames=4]      right stick, Blade Mode cuts (live too)
//   <frame> key <SDL scancode name> [hold_frames=4] keyboard, e.g. Return, Down
//   <frame> capture <name>                         <name>-<frame>.ppm in MGR_CAPTURE_DIR
//                                                  (the image presented before <frame>)
//   <frame> mark <text>                            "[mgr-test] frame N mark text"
//   <frame> set <cvar> <value>                     as the options menu would
//   <frame> save                                   the options menu's Save
//   <frame> focus <0|1>                             window focus lost / gained
//   <frame> quit                                   after pending captures
//
// <frame> may be "start+every*count" to repeat an event. '#' starts a comment.
// Buttons: A B X Y START BACK LB RB LS RS UP DOWN LEFT RIGHT, and LT RT (full pull).
// Scripted input is merged into player 1's XamInputGetState result, which is
// reported as connected while the script runs. Keys go through SDL to the
// keyboard driver.
//
// Live commands: every kCommandPollFrames the first line of <script>.commands
// is read as "<id> <action...>" (any action above, without a frame) and runs
// once per new, larger id, for driving menus step by step.

#include "mgr_gyro.h"
#include "mgr_mash_math.h"
#include "mgr_test_script.h"

#include <rex/cvar.h>
#include <rex/ppc/context.h>
#include <rex/ppc/func.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>
#include <SDL3/SDL.h>

#include <dlfcn.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

REXCVAR_DEFINE_INT32(mgr_hold_to_mash, 0, "MGR/Accessibility",
                     "Accessibility: a held face button repeats as presses every N ms (down N ms, up N ms) "
                     "so button-mashing prompts can be answered by holding. 0 = off, 30..200 sensible");
REXCVAR_DEFINE_INT32(mgr_hold_to_mash_buttons, kMashDefaultMask, "MGR/Accessibility",
                     "XINPUT button bits mgr_hold_to_mash repeats: A 4096, B 8192, X 16384, Y 32768 "
                     "(default A+B = 12288)");

namespace {

enum class Action {
  kPress,
  kStick,
  kRightStick,
  kKey,
  kCapture,
  kMark,
  kSet,
  kSave,
  kQuit,
  kMem,
  kFocus
};

struct Event {
  uint64_t frame;
  Action action;
  uint32_t buttons = 0;
  int16_t lx = 0, ly = 0;
  uint32_t hold = 4;
  std::string text;
  SDL_Scancode scancode = SDL_SCANCODE_UNKNOWN;
};

constexpr uint32_t kDefaultHold = 4;
constexpr auto kQuitCaptureTimeout = std::chrono::seconds(10);
constexpr uint64_t kCommandPollFrames = 15;
// Triggers are analog bytes, not XInput button bits; these pseudo-bits ask for a
// full pull (Blade Mode is LT).
constexpr uint32_t kTriggerLeft = 0x10000;
constexpr uint32_t kTriggerRight = 0x20000;
constexpr uint8_t kTriggerFullPull = 255;

struct ButtonName {
  const char* name;
  uint32_t bit;
};
constexpr ButtonName kButtons[] = {
    {"UP", 0x0001},  {"DOWN", 0x0002}, {"LEFT", 0x0004}, {"RIGHT", 0x0008},
    {"START", 0x0010}, {"BACK", 0x0020}, {"LS", 0x0040},  {"RS", 0x0080},
    {"LB", 0x0100},  {"RB", 0x0200},   {"A", 0x1000},    {"B", 0x2000},
    {"X", 0x4000},   {"Y", 0x8000},   {"LT", kTriggerLeft}, {"RT", kTriggerRight},
};

bool ParseButtons(const std::string& spec, uint32_t& out) {
  out = 0;
  std::stringstream parts(spec);
  std::string part;
  while (std::getline(parts, part, '+')) {
    bool found = false;
    for (const ButtonName& b : kButtons) {
      if (part == b.name) {
        out |= b.bit;
        found = true;
      }
    }
    if (!found) return false;
  }
  return out != 0;
}

bool ParseAction(std::istringstream& in, Event& e) {
  std::string verb;
  in >> verb;
  if (verb == "press") {
    std::string buttons;
    in >> buttons;
    e.action = Action::kPress;
    if (!ParseButtons(buttons, e.buttons)) return false;
    if (!(in >> e.hold)) e.hold = kDefaultHold;
    return true;
  }
  if (verb == "key") {
    std::string name;
    in >> name;
    e.action = Action::kKey;
    e.scancode = SDL_GetScancodeFromName(name.c_str());
    if (!(in >> e.hold)) e.hold = kDefaultHold;
    return e.scancode != SDL_SCANCODE_UNKNOWN;
  }
  if (verb == "stick" || verb == "rstick") {
    int lx, ly;
    if (!(in >> lx >> ly) || lx < -32768 || lx > 32767 || ly < -32768 || ly > 32767) return false;
    e.action = verb == "rstick" ? Action::kRightStick : Action::kStick;
    e.lx = int16_t(lx);
    e.ly = int16_t(ly);
    if (!(in >> e.hold)) e.hold = kDefaultHold;
    return true;
  }
  if (verb == "focus") {
    int gained = 0;
    if (!(in >> gained)) return false;
    e.action = Action::kFocus;
    e.hold = gained != 0;
    return true;
  }
  if (verb == "capture" || verb == "mark") {
    e.action = verb == "capture" ? Action::kCapture : Action::kMark;
    std::getline(in >> std::ws, e.text);
    return !e.text.empty();
  }
  if (verb == "set") {
    e.action = Action::kSet;
    std::getline(in >> std::ws, e.text);
    return e.text.find(' ') != std::string::npos;
  }
  if (verb == "save") {
    e.action = Action::kSave;
    return true;
  }
  if (verb == "quit") {
    e.action = Action::kQuit;
    return true;
  }
  if (verb == "mem") {
    e.action = Action::kMem;
    return true;
  }
  return false;
}

// "start", or "start+every*count".
bool ParseFrames(const std::string& spec, std::vector<uint64_t>& out) {
  unsigned long long start = 0, every = 0, count = 1;
  char tail = 0;
  if (std::sscanf(spec.c_str(), "%llu+%llu*%llu%c", &start, &every, &count, &tail) == 3) {
    if (every == 0 || count == 0) return false;
  } else if (std::sscanf(spec.c_str(), "%llu%c", &start, &tail) != 1) {
    return false;
  }
  constexpr unsigned long long kMaxFrameEvents = 100000;
  if (count > kMaxFrameEvents) return false;
  for (unsigned long long i = 0; i < count; ++i) out.push_back(start + i * every);
  return true;
}

std::vector<Event> LoadScript(const char* path) {
  std::vector<Event> events;
  std::ifstream file(path);
  if (!file) {
    std::fprintf(stderr, "[mgr-test] FATAL: cannot open MGR_TEST_SCRIPT %s\n", path);
    std::abort();
  }
  std::string line;
  for (int line_number = 1; std::getline(file, line); ++line_number) {
    line = line.substr(0, line.find('#'));
    std::istringstream in(line);
    std::string frames_spec;
    if (!(in >> frames_spec)) continue;
    std::vector<uint64_t> frames;
    Event e{};
    if (!ParseFrames(frames_spec, frames) || !ParseAction(in, e)) {
      std::fprintf(stderr, "[mgr-test] FATAL: %s:%d: cannot parse '%s'\n", path, line_number,
                   line.c_str());
      std::abort();
    }
    for (uint64_t frame : frames) {
      Event copy = e;
      copy.frame = frame;
      events.push_back(std::move(copy));
    }
  }
  const bool captures = std::any_of(events.begin(), events.end(),
                                    [](const Event& e) { return e.action == Action::kCapture; });
  if (captures && !std::getenv("MGR_CAPTURE_DIR")) {
    std::fprintf(stderr, "[mgr-test] FATAL: %s has capture events but MGR_CAPTURE_DIR is unset\n",
                 path);
    std::abort();
  }
  std::fprintf(stderr, "[mgr-test] loaded %zu events from %s\n", events.size(), path);
  return events;
}

struct Script {
  std::vector<Event> events;
  std::atomic<uint64_t> frame{0};
  std::mutex capture_mutex;
  std::deque<std::string> captures;
  std::atomic<uint32_t> captures_in_flight{0};
  std::mutex save_mutex;
  std::function<void()> save_handler;
  std::atomic<SDL_WindowID> window{0};
  // Live commands. The guest present thread owns these, except that the input
  // thread reads the press override through the atomics.
  std::string commands_path;
  uint64_t command_id = 0;
  std::vector<Event> live_keys;
  std::atomic<uint32_t> live_buttons{0};
  std::atomic<uint64_t> live_buttons_until{0};
  std::atomic<uint32_t> live_stick{0};  // lx in the low 16 bits, ly in the high 16 bits
  std::atomic<uint64_t> live_stick_until{0};
  std::atomic<uint32_t> live_right_stick{0};  // same packing as live_stick
  std::atomic<uint64_t> live_right_stick_until{0};
  bool focus_sent = false;

  Script() {
    const char* path = std::getenv("MGR_TEST_SCRIPT");
    if (!path || !*path) return;
    events = LoadScript(path);
    commands_path = std::string(path) + ".commands";
  }
  bool active() const { return !events.empty(); }
};

Script& GetScript() {
  static Script script;
  return script;
}

void WaitForCapturesThenExit(Script& s) {
  const auto deadline = std::chrono::steady_clock::now() + kQuitCaptureTimeout;
  while (s.captures_in_flight.load() != 0 && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  std::fprintf(stderr, "[mgr-test] frame %llu quit\n", (unsigned long long)s.frame.load());
  std::fflush(nullptr);
  _exit(0);
}

PPCFunc* ResolveSdk(const char* name) {
  auto* fn = reinterpret_cast<PPCFunc*>(dlsym(RTLD_NEXT, name));
  if (!fn) {
    std::fprintf(stderr, "[mgr-test] FATAL: SDK %s not found: %s\n", name, dlerror());
    std::abort();
  }
  return fn;
}

struct GamepadOverride {
  uint32_t buttons = 0;
  bool has_stick = false;
  int16_t lx = 0, ly = 0;
  bool has_right_stick = false;
  int16_t rx = 0, ry = 0;
};

// Live stick values pack x in the low 16 bits and y in the high 16 bits.
uint32_t PackStick(int16_t x, int16_t y) {
  return uint32_t(uint16_t(x)) | uint32_t(uint16_t(y)) << 16;
}

void UnpackStick(uint32_t packed, int16_t& x, int16_t& y) {
  x = int16_t(packed & 0xFFFF);
  y = int16_t(packed >> 16);
}

GamepadOverride ScriptedGamepad(const Script& s, uint64_t frame) {
  GamepadOverride out;
  if (frame < s.live_buttons_until.load()) out.buttons = s.live_buttons.load();
  if (frame < s.live_stick_until.load()) {
    out.has_stick = true;
    UnpackStick(s.live_stick.load(), out.lx, out.ly);
  }
  if (frame < s.live_right_stick_until.load()) {
    out.has_right_stick = true;
    UnpackStick(s.live_right_stick.load(), out.rx, out.ry);
  }
  for (const Event& e : s.events) {
    if (frame < e.frame || frame >= e.frame + e.hold) continue;
    if (e.action == Action::kPress) out.buttons |= e.buttons;
    if (e.action == Action::kRightStick) {
      out.has_right_stick = true;
      out.rx = e.lx;
      out.ry = e.ly;
    }
    if (e.action == Action::kStick) {
      out.has_stick = true;
      out.lx = e.lx;
      out.ly = e.ly;
    }
  }
  return out;
}

void StoreGuestU16(uint8_t* base, uint32_t address, uint16_t value) {
  const uint16_t be = __builtin_bswap16(value);
  std::memcpy(base + address, &be, sizeof(be));
}

uint16_t LoadGuestU16(const uint8_t* base, uint32_t address) {
  uint16_t value;
  std::memcpy(&value, base + address, sizeof(value));
  return __builtin_bswap16(value);
}

constexpr uint32_t kMashLogEvery = 10;

// Applies mgr_hold_to_mash to the buttons word of the guest XINPUT_STATE at `buttons_at`.
void ApplyHoldToMash(uint8_t* base, uint32_t buttons_at) {
  const int half_period_ms = REXCVAR_GET(mgr_hold_to_mash);
  if (half_period_ms <= 0) return;
  const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now().time_since_epoch())
                             .count();
  const uint16_t mask = uint16_t(REXCVAR_GET(mgr_hold_to_mash_buttons));
  const uint16_t mashed =
      MgrMashButtons(LoadGuestU16(base, buttons_at), mask, now_ms, half_period_ms);
  StoreGuestU16(base, buttons_at, mashed);
  static std::atomic<uint16_t> previous{0};
  static std::atomic<uint32_t> presses{0};
  const uint16_t was = previous.exchange(mashed);
  if ((mashed & mask) && !(was & mask)) {
    const uint32_t count = presses.fetch_add(1) + 1;
    if (count % kMashLogEvery == 0) std::fprintf(stderr, "[mgr-mash] %u presses sent\n", count);
  }
}

constexpr uint32_t kXInputErrorSuccess = 0;
// X_INPUT_STATE: be32 packet_number, then X_INPUT_GAMEPAD.
constexpr uint32_t kStatePacketOffset = 0;
constexpr uint32_t kStateButtonsOffset = 4;
constexpr uint32_t kStateTriggerLeftOffset = 6;  // XINPUT_GAMEPAD bLeftTrigger
constexpr uint32_t kStateTriggerRightOffset = 7;
constexpr uint32_t kStateThumbLxOffset = 8;
constexpr uint32_t kStateThumbLyOffset = 10;
constexpr uint32_t kStateThumbRxOffset = 12;
constexpr uint32_t kStateThumbRyOffset = 14;
constexpr uint32_t kStateSize = 16;

}  // namespace

bool MgrTestScriptActive() { return GetScript().active(); }

namespace {

// Key down at e.frame, key up hold frames later. The hidden window never gets
// real focus, so the keyboard driver is told it has it before the first key.
void PushKeyEdges(Script& s, const Event& e, uint64_t frame) {
  if (frame != e.frame && frame != e.frame + e.hold) return;
  if (!s.focus_sent) {
    SDL_Event focus{};
    focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    focus.window.windowID = s.window.load();
    const bool pushed = SDL_PushEvent(&focus);
    s.focus_sent = true;
    std::fprintf(stderr, "[mgr-test] frame %llu keyboard focus to window %u: %s\n",
                 (unsigned long long)frame, unsigned(focus.window.windowID),
                 pushed ? "pushed" : SDL_GetError());
  }
  const bool down = frame == e.frame;
  SDL_Event key{};
  key.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
  key.key.windowID = s.window.load();
  key.key.scancode = e.scancode;
  key.key.key = SDL_GetKeyFromScancode(e.scancode, SDL_KMOD_NONE, false);
  key.key.down = down;
  SDL_PushEvent(&key);
}

// Used and free MiB of the guest heaps the game allocates from (virtual 4K/64K pages,
// physical 4K/64K/16M pages).
void LogGuestMemory(uint64_t frame) {
  auto* memory = REX_KERNEL_MEMORY();
  if (!memory) return;
  std::string line;
  const struct { bool physical; uint32_t page; const char* name; } heaps[] = {
      {false, 0x1000, "v4k"}, {false, 0x10000, "v64k"},
      {true, 0x1000, "p4k"}, {true, 0x10000, "p64k"}, {true, 0x1000000, "p16m"}};
  for (const auto& h : heaps) {
    const auto* heap = memory->LookupHeapByType(h.physical, h.page);
    if (!heap) continue;
    const double mib = heap->page_size() / (1024.0 * 1024.0);
    const uint32_t total = heap->total_page_count(), free_pages = heap->unreserved_page_count();
    char part[96];
    std::snprintf(part, sizeof(part), " %s@%08x used=%.0f free=%.0f", h.name, heap->heap_base(),
                  (total - free_pages) * mib, free_pages * mib);
    line += part;
  }
  std::fprintf(stderr, "[mgr-test] frame %llu mem MiB%s\n", (unsigned long long)frame, line.c_str());
}

// Mark, capture, set, save, mem and quit at this frame. Input actions are handled
// by the callers.
void RunEvent(Script& s, const Event& e, uint64_t frame, bool& quit) {
  if (e.action == Action::kMark) {
    std::fprintf(stderr, "[mgr-test] frame %llu mark %s\n", (unsigned long long)frame,
                 e.text.c_str());
  } else if (e.action == Action::kCapture) {
    std::lock_guard lock(s.capture_mutex);
    s.captures.push_back(e.text + "-" + std::to_string(frame));
    s.captures_in_flight.fetch_add(1);
  } else if (e.action == Action::kSet) {
    const size_t space = e.text.find(' ');
    const std::string name = e.text.substr(0, space), value = e.text.substr(space + 1);
    const bool applied = rex::cvar::SetFlagByName(name, value);
    std::fprintf(stderr, "[mgr-test] frame %llu set %s = %s%s\n", (unsigned long long)frame,
                 name.c_str(), value.c_str(), applied ? "" : " (rejected)");
  } else if (e.action == Action::kSave) {
    std::lock_guard lock(s.save_mutex);
    std::fprintf(stderr, "[mgr-test] frame %llu save%s\n", (unsigned long long)frame,
                 s.save_handler ? "" : " (no handler)");
    if (s.save_handler) s.save_handler();
  } else if (e.action == Action::kMem) {
    LogGuestMemory(frame);
  } else if (e.action == Action::kFocus) {
    SDL_Event event{};
    event.type = e.hold ? SDL_EVENT_WINDOW_FOCUS_GAINED : SDL_EVENT_WINDOW_FOCUS_LOST;
    event.window.windowID = s.window.load();
    SDL_PushEvent(&event);
    std::fprintf(stderr, "[mgr-test] frame %llu focus %d\n", (unsigned long long)frame,
                 int(e.hold));
  } else if (e.action == Action::kQuit) {
    quit = true;
  }
}

void PollCommand(Script& s, uint64_t frame, bool& quit) {
  std::ifstream file(s.commands_path);
  std::string line;
  if (!std::getline(file, line)) return;
  std::istringstream in(line);
  uint64_t id = 0;
  Event e{};
  if (!(in >> id) || id <= s.command_id) return;
  s.command_id = id;
  if (!ParseAction(in, e)) {
    std::fprintf(stderr, "[mgr-test] command %llu: cannot parse '%s'\n", (unsigned long long)id,
                 line.c_str());
    return;
  }
  std::fprintf(stderr, "[mgr-test] frame %llu command %llu\n", (unsigned long long)frame,
               (unsigned long long)id);
  e.frame = frame;
  if (e.action == Action::kPress) {
    s.live_buttons.store(e.buttons);
    s.live_buttons_until.store(frame + e.hold);
  } else if (e.action == Action::kStick) {
    s.live_stick.store(PackStick(e.lx, e.ly));
    s.live_stick_until.store(frame + e.hold);
  } else if (e.action == Action::kRightStick) {
    s.live_right_stick.store(PackStick(e.lx, e.ly));
    s.live_right_stick_until.store(frame + e.hold);
  } else if (e.action == Action::kKey) {
    s.live_keys.push_back(std::move(e));
  } else {
    RunEvent(s, e, frame, quit);
  }
}

}  // namespace

void MgrTestScriptAttachWindow() {
  MgrTestHideWindowIfRequested();
  int count = 0;
  SDL_Window** windows = SDL_GetWindows(&count);
  if (count > 0) GetScript().window.store(SDL_GetWindowID(windows[0]));
  SDL_free(windows);
}

void MgrTestScriptOnPresent() {
  Script& s = GetScript();
  if (!s.active()) return;
  const uint64_t frame = s.frame.fetch_add(1) + 1;
  bool quit = false;
  if (frame % kCommandPollFrames == 0) PollCommand(s, frame, quit);
  for (const Event& e : s.live_keys) PushKeyEdges(s, e, frame);
  std::erase_if(s.live_keys, [frame](const Event& e) { return e.frame + e.hold <= frame; });
  for (const Event& e : s.events) {
    if (e.action == Action::kKey) PushKeyEdges(s, e, frame);
    if (e.frame == frame) RunEvent(s, e, frame, quit);
  }
  if (quit) WaitForCapturesThenExit(s);
}

bool MgrTestScriptTakeCapture(std::string& name) {
  Script& s = GetScript();
  std::lock_guard lock(s.capture_mutex);
  if (s.captures.empty()) return false;
  name = std::move(s.captures.front());
  s.captures.pop_front();
  return true;
}

void MgrTestScriptCaptureDone() { GetScript().captures_in_flight.fetch_sub(1); }

void MgrTestScriptSetSaveHandler(std::function<void()> handler) {
  Script& s = GetScript();
  std::lock_guard lock(s.save_mutex);
  s.save_handler = std::move(handler);
}

extern "C" REX_FUNC(__imp__XamInputGetState) {
  static PPCFunc* const sdk_get_state = ResolveSdk("__imp__XamInputGetState");
  const uint32_t user_index = ctx.r3.u32;
  const uint32_t state = ctx.r5.u32;
  sdk_get_state(ctx, base);
  Script& s = GetScript();
  const bool player_one = (user_index & 0xFF) == 0 || (user_index & 0xFF) == 0xFF;
  if (player_one && state && ctx.r3.u32 == kXInputErrorSuccess) {
    MgrGyroBlend(base, state);
  }
  const bool mash = player_one && state;
  if (!s.active() || !state || !player_one) {
    if (mash && ctx.r3.u32 == kXInputErrorSuccess)
      ApplyHoldToMash(base, state + kStateButtonsOffset);
    return;
  }
  if (ctx.r3.u32 != kXInputErrorSuccess) std::memset(base + state, 0, kStateSize);
  const uint64_t frame = s.frame.load(std::memory_order_relaxed);
  const GamepadOverride pad = ScriptedGamepad(s, frame);
  // A new packet number every frame tells the game to re-read the state.
  const uint32_t packet = __builtin_bswap32(uint32_t(frame));
  std::memcpy(base + state + kStatePacketOffset, &packet, sizeof(packet));
  StoreGuestU16(base, state + kStateButtonsOffset,
                LoadGuestU16(base, state + kStateButtonsOffset) | uint16_t(pad.buttons));
  if (pad.buttons & kTriggerLeft) base[state + kStateTriggerLeftOffset] = kTriggerFullPull;
  if (pad.buttons & kTriggerRight) base[state + kStateTriggerRightOffset] = kTriggerFullPull;
  if (pad.has_stick) {
    StoreGuestU16(base, state + kStateThumbLxOffset, uint16_t(pad.lx));
    StoreGuestU16(base, state + kStateThumbLyOffset, uint16_t(pad.ly));
  }
  if (pad.has_right_stick) {
    StoreGuestU16(base, state + kStateThumbRxOffset, uint16_t(pad.rx));
    StoreGuestU16(base, state + kStateThumbRyOffset, uint16_t(pad.ry));
  }
  ApplyHoldToMash(base, state + kStateButtonsOffset);
  ctx.r3.u64 = kXInputErrorSuccess;
}
