// Auto-updates for the packaged app, through Sparkle. Compiled in only when
// CMake gets MGR_SPARKLE_DIR (scripts/package-macos.sh); otherwise a no-op.
// Updates are never installed silently: Sparkle's window shows the release
// notes and installs only when the player clicks Install Update.
#pragma once

#include <functional>
#include <string>

// Called on the main thread with the new version when an update is found
// during play, where Sparkle's window would steal focus. The game shows its own
// notice; the window opens from "Update Available…" in the app menu.
using MgrUpdateNotice = std::function<void(const std::string& version)>;

#if MGR_UPDATER
// Call on the main thread once a window is open (setup or game); later calls do
// nothing. Does nothing unless Info.plist names a feed (SUFeedURL) and a key
// (SUPublicEDKey).
void MgrStartUpdater();
void MgrSetUpdateNotice(MgrUpdateNotice notice);
#else
inline void MgrStartUpdater() {}
inline void MgrSetUpdateNotice(MgrUpdateNotice) {}
#endif
