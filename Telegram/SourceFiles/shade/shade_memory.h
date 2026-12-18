/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Shade {

// While every window is hidden or minimized, unloads the decoded media of
// messages and gives the free memory back to the system. Everything that
// was unloaded is loaded again when it is drawn.
void StartMemoryTrimmer(rpl::lifetime &lifetime);

// True when no window of the app is on the screen.
[[nodiscard]] bool AllWindowsHidden();

// Fires on the main thread when every window is hidden and memory should be
// given back: drop caches that are rebuilt on the next paint. Do not destroy
// anything that is painted right now or referenced by a raw pointer.
[[nodiscard]] rpl::producer<> TrimRequests();

// The current "all windows hidden" state, with changes. Use it to slow down
// work that is only visible on the screen (animations, typing indicators).
[[nodiscard]] bool InBackground();
[[nodiscard]] rpl::producer<bool> InBackgroundValue();

// Checks the windows again and updates InBackground(). Call it, queued, after
// a window was shown, hidden, minimized or restored.
void UpdateBackgroundState();

} // namespace Shade
