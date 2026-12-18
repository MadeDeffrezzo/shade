/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Shade {

// Fills ApiId / ApiHash from the keys saved on a previous launch,
// or asks the user for them on the first one. Returns false when
// the user closed the window without entering valid keys.
[[nodiscard]] bool EnsureApiKeys();

// When Telegram rejects the keys (API_ID_INVALID and alike) forgets them
// and restarts, so the keys window opens again. Returns false for any
// other error type.
bool HandleApiKeysError(const QString &type);

} // namespace Shade
