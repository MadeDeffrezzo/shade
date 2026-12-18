/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class HistoryItem;

namespace Shade {

// Called when AyuGram saved a message that was deleted or edited. Events
// coming one after another in a chat are shown as a single notification.
void NotifyDeleted(not_null<HistoryItem*> item);
// True while a notification about this deleted message is collected and
// not shown yet: the message must stay in memory until then.
[[nodiscard]] bool HasPendingDeleted(not_null<HistoryItem*> item);

void NotifyEdited(
	not_null<HistoryItem*> item,
	const QString &was,
	const QString &now);

} // namespace Shade
