/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class History;

namespace Dialogs {
class Entry;
} // namespace Dialogs

namespace Shade {

// Chats pinned only in Shade when Telegram does not allow more pins.
// They are shown below the pinned chats and above all the others.
[[nodiscard]] bool IsLocalPinned(not_null<const Dialogs::Entry*> entry);
void SetLocalPinned(not_null<History*> history, bool pinned);

// Sort key in the chats list for a locally pinned chat.
[[nodiscard]] uint64 LocalPinnedSortKey(TimeId date);

} // namespace Shade
