/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "shade/shade_notifications.h"

#include "shade/shade_settings.h"
#include "base/call_delayed.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "window/notifications_manager.h"

namespace Shade {
namespace {

// Deleting many messages comes in several updates, so they are collected.
constexpr auto kCollectDelay = crl::time(1500);
constexpr auto kQuoteLength = 120;

enum class Event {
	Deleted,
	Edited,
};

struct Key {
	uint64 sessionId = 0;
	PeerId peerId = 0;
	Event event = Event::Deleted;

	friend inline auto operator<=>(const Key&, const Key&) = default;
};

struct Pending {
	FullMsgId lastId;
	base::flat_set<MsgId> ids;
	QString was;
	QString now;
};

[[nodiscard]] base::flat_map<Key, Pending> &Collected() {
	static auto result = base::flat_map<Key, Pending>();
	return result;
}

[[nodiscard]] bool Allowed(not_null<HistoryItem*> item) {
	const auto history = item->history();
	const auto peer = history->peer;
	if (!Core::App().settings().desktopNotify()
		|| item->out()
		|| item->isService()
		|| peer->isSelf()
		|| peer->isBroadcast()
		|| history->muted()) {
		return false;
	} else if (const auto topic = item->topic()) {
		return !topic->muted();
	}
	return true;
}

[[nodiscard]] QString Quote(QString text) {
	text = text.simplified();
	if (text.isEmpty()) {
		return u"[медиа]"_q;
	} else if (text.size() > kQuoteLength) {
		text = text.left(kQuoteLength - 1) + QChar(0x2026);
	}
	return QChar(0x00AB) + text + QChar(0x00BB);
}

[[nodiscard]] QString ComposeText(
		Event event,
		const Pending &pending,
		bool hideText) {
	const auto count = int(pending.ids.size());
	if (event == Event::Deleted) {
		return (count > 1)
			? u"🗑 Удалено сообщений: %1"_q.arg(count)
			: hideText
			? u"🗑 Сообщение удалено"_q
			: (u"🗑 Удалено: "_q + Quote(pending.was));
	}
	return (count > 1)
		? u"✏️ Изменено сообщений: %1"_q.arg(count)
		: hideText
		? u"✏️ Сообщение изменено"_q
		: (u"✏️ Было: "_q
			+ Quote(pending.was)
			+ u"\nСтало: "_q
			+ Quote(pending.now));
}

void Flush(not_null<Main::Session*> session, Key key) {
	auto &collected = Collected();
	const auto i = collected.find(key);
	if (i == end(collected)) {
		return;
	}
	const auto pending = std::move(i->second);
	collected.erase(i);

	const auto item = session->data().message(pending.lastId);
	if (!item || !Allowed(item)) {
		return;
	}
	auto &manager = Core::App().notifications().manager();
	const auto options = manager.getNotificationOptions(
		item,
		Data::ItemNotificationType::Message);
	if (options.hideNameAndPhoto) {
		return;
	}
	manager.showNotification({
		.item = item,
		.shadeText = ComposeText(
			key.event,
			pending,
			options.hideMessageText),
	});
}

void Collect(
		not_null<HistoryItem*> item,
		Event event,
		const QString &was,
		const QString &now) {
	const auto session = &item->history()->session();
	const auto key = Key{
		.sessionId = session->uniqueId(),
		.peerId = item->history()->peer->id,
		.event = event,
	};
	auto &collected = Collected();
	auto i = collected.find(key);
	const auto first = (i == end(collected));
	if (first) {
		i = collected.emplace(key, Pending()).first;
	}
	auto &pending = i->second;
	pending.lastId = item->fullId();
	pending.ids.emplace(item->id);
	if (pending.ids.size() == 1) {
		pending.was = (event == Event::Deleted) ? item->notificationText().text : was;
		pending.now = now;
	} else {
		// A grouped notification only shows the count.
		pending.was.clear();
		pending.now.clear();
	}
	if (first) {
		// A session-scoped callback can be cancelled by logout. Make sure
		// its pending entry is removed even if a different account is active.
		const auto weak = base::make_weak(session);
		base::call_delayed(kCollectDelay, [weak, key] {
			if (const auto strong = weak.get()) {
				Flush(strong, key);
			} else {
				Collected().remove(key);
			}
		});
	}
}

} // namespace

bool HasPendingDeleted(not_null<HistoryItem*> item) {
	const auto &pending = Collected();
	if (pending.empty()) {
		return false;
	}
	const auto history = item->history();
	const auto i = pending.find(Key{ history->session().uniqueId(), history->peer->id, Event::Deleted });
	return i != pending.end() && i->second.lastId == item->fullId();
}

void NotifyDeleted(not_null<HistoryItem*> item) {
	if (NotifyDeletedEnabled() && Allowed(item)) {
		Collect(item, Event::Deleted, {}, {});
	}
}

void NotifyEdited(
		not_null<HistoryItem*> item,
		const QString &was,
		const QString &now) {
	if (NotifyEditedEnabled() && Allowed(item)) {
		Collect(item, Event::Edited, was, now);
	}
}

} // namespace Shade
