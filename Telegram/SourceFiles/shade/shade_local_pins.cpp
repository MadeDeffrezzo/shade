/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "shade/shade_local_pins.h"

#include "dialogs/dialogs_entry.h"
#include "history/history.h"
#include "shade/shade_settings.h"

namespace Shade {

bool IsLocalPinned(not_null<const Dialogs::Entry*> entry) {
	const auto history = entry->asHistory();
	return history && LocalPinEnabled(history->peer);
}

void SetLocalPinned(not_null<History*> history, bool pinned) {
	if (LocalPinEnabled(history->peer) == pinned) {
		return;
	}
	SetLocalPinEnabled(history->peer, pinned);
	history->updateChatListSortPosition();
	history->updateChatListEntry();
}

uint64 LocalPinnedSortKey(TimeId date) {
	// Pinned chats use keys from 0xFFFFFFFF00000000 and up, chats sorted
	// by date (even "unread on top") stay below this one until 2038.
	return 0xFFFFFFFE00000000ULL | uint64(uint32(date));
}

} // namespace Shade
