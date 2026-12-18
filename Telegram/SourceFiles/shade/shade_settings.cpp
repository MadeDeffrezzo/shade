/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "shade/shade_settings.h"
#include "shade/shade_performance.h"
#include <atomic>
#include <QtCore/QFileInfo>
#include <crl/crl_on_main.h>

#include "apiwrap.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "main/main_session.h"
#include "settings.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>

namespace Shade {
namespace {

// Account Main::Session::uniqueId() -> user ids.
using UserLists = base::flat_map<uint64, base::flat_set<uint64>>;

constexpr auto Keys = std::array{
	"dialogVideo", "chatVideo", "dialogMotion", "logPictures", "compactLog",
	"pageLog", "backgroundTrim", "pressureTrim", "webSocket", "webAlternates",
	"secureHttp", "rememberRoute", "directWeb", "limitAvatarFps",
	"slideChats", "sendAnimation", "blurWallpaper", "translucent", "compactDialogs",
	"staticScroll", "pauseMedia", "simpleScroll", "minimal", "adaptiveRam", "battery",
	"weakDevice", "lowPreload", "maintenance", "monitorHistory", "adaptiveRoute", "fullText", "sharePhotos",
	"pruneVideoAvatars", "trimUserpics", "lightPhotoPreload",
	"smallVideoThreads", "boundDecodeQueue", "batchRepaints",
	"fastBackgroundTrim", "warnOpenMiniApp" };
static_assert(Keys.size() == int(Feature::Count) && Keys.size() <= 64);
constexpr auto LegacyDefaults = ((1ULL << int(Feature::CompactDialogs)) - 1)
	& ~(1ULL << int(Feature::CompactLog))
	& ~(1ULL << int(Feature::LimitAvatarFps))
	& ~(1ULL << int(Feature::DirectWeb));
constexpr auto DefaultFlags = LegacyDefaults
	| (1ULL << int(Feature::PruneVideoAvatars))
	| (1ULL << int(Feature::TrimUserpics))
	| (1ULL << int(Feature::LightPhotoPreload))
	| (1ULL << int(Feature::SmallVideoThreads))
	| (1ULL << int(Feature::BoundDecodeQueue))
	| (1ULL << int(Feature::BatchRepaints))
	| (1ULL << int(Feature::FastBackgroundTrim))
	| (1ULL << int(Feature::WarnOpenMiniApp));
constexpr auto Numbers = std::array{ "budget", "fps", "revisions", "route", "mediaRoute" };
constexpr auto Maxima = std::array{ 4, 3, 3, 5, 5 };
std::array<std::atomic<int>, int(Option::Count)> Choices = {};
std::atomic<bool> Pressure = false;
std::atomic<uint64> Flags = DefaultFlags;
std::atomic<int> Mode = 1;
std::array<std::atomic<int>, 6> Routes = {};
std::array<std::atomic<int>, 6> Latencies = {};
std::atomic<bool> PendingSave = false;

struct Values {
	base::flat_set<uint64> mutedCallAccounts;
	bool notifyDeleted = true;
	bool notifyEdited = true;
	int deletedGroupLimit = 1000;
	UserLists alwaysNotify;
	UserLists highlightAwaiting;
	UserLists localPins; // Peer ids, not only users.
};

[[nodiscard]] rpl::event_stream<> &UserListsChanges() {
	static auto result = rpl::event_stream<>();
	return result;
}

[[nodiscard]] QString SettingsPath() {
	return cWorkingDir() + u"tdata/shade_settings.json"_q;
}

[[nodiscard]] UserLists LoadUserLists(const QJsonObject &accounts) {
	auto result = UserLists();
	for (auto i = accounts.begin(); i != accounts.end(); ++i) {
		const auto account = i.key().toULongLong();
		if (!account) {
			continue;
		}
		auto users = base::flat_set<uint64>();
		for (const auto value : i.value().toArray()) {
			if (const auto user = value.toString().toULongLong()) {
				users.emplace(user);
			}
		}
		if (!users.empty()) {
			result.emplace(account, std::move(users));
		}
	}
	return result;
}

[[nodiscard]] QJsonObject SaveUserLists(const UserLists &lists) {
	auto result = QJsonObject();
	for (const auto &[account, users] : lists) {
		auto list = QJsonArray();
		for (const auto user : users) {
			list.push_back(QString::number(user));
		}
		result.insert(QString::number(account), list);
	}
	return result;
}

[[nodiscard]] Values Load() {
	auto result = Values();
	auto file = QFile(SettingsPath());
	if (!file.open(QIODevice::ReadOnly)) {
		return result;
	}
	const auto json = QJsonDocument::fromJson(file.readAll()).object();
	auto flags = uint64(0);
	for (auto i = 0; i != int(Keys.size()); ++i) {
		const auto bit = 1ULL << i;
		if (json.value(QString::fromLatin1(Keys[i])).toBool((DefaultFlags & bit) != 0)) {
			flags |= bit;
		}
	}
	for (auto i = 0; i != int(Numbers.size()); ++i) {
		const auto n = json.value(QString::fromLatin1(Numbers[i])).toInt();
		Choices[i].store(std::clamp(n, 0, Maxima[i]));
	}
	Flags.store(flags);
	Mode.store(std::clamp(json.value(u"profile"_q).toInt(1), 0, 2));
	const auto saved = json.value(u"routes"_q).toArray();
	for (auto dc = 1; dc <= 5 && dc <= saved.size(); ++dc) {
		Routes[dc].store(std::clamp(saved.at(dc - 1).toInt(), 0, 4));
	}
	result.notifyDeleted = json.value(u"notifyDeleted"_q).toBool(
		result.notifyDeleted);
	result.notifyEdited = json.value(u"notifyEdited"_q).toBool(
		result.notifyEdited);
	result.deletedGroupLimit = std::max(
		json.value(u"deletedGroupLimit"_q).toInt(result.deletedGroupLimit),
		0);
	for (const auto value : json.value(u"mutedCallAccounts"_q).toArray()) {
		if (const auto id = value.toString().toULongLong()) {
			result.mutedCallAccounts.emplace(id);
		}
	}
	result.alwaysNotify = LoadUserLists(
		json.value(u"alwaysNotify"_q).toObject());
	result.highlightAwaiting = LoadUserLists(
		json.value(u"highlightAwaiting"_q).toObject());
	result.localPins = LoadUserLists(
		json.value(u"localPins"_q).toObject());
	return result;
}

[[nodiscard]] Values &Current() {
	static auto values = Load();
	return values;
}

void Save() {
	const auto &values = Current();
	auto json = QJsonObject();
	const auto flags = Flags.load();
	for (auto i = 0; i != int(Keys.size()); ++i) {
		json.insert(QString::fromLatin1(Keys[i]), (flags & (1ULL << i)) != 0);
	}
	for (auto i = 0; i != int(Numbers.size()); ++i) {
		json.insert(QString::fromLatin1(Numbers[i]), Choices[i].load());
	}
	json.insert(u"profile"_q, Mode.load());
	auto routes = QJsonArray();
	for (auto dc = 1; dc <= 5; ++dc) {
		routes.append((flags & (1ULL << int(Feature::RememberRoute))) ? Routes[dc].load() : 0);
	}
	json.insert(u"routes"_q, routes);
	json.insert(u"notifyDeleted"_q, values.notifyDeleted);
	json.insert(u"notifyEdited"_q, values.notifyEdited);
	json.insert(u"deletedGroupLimit"_q, values.deletedGroupLimit);
	auto muted = QJsonArray();
	for (const auto id : values.mutedCallAccounts) {
		muted.append(QString::number(id));
	}
	json.insert(u"mutedCallAccounts"_q, muted);
	json.insert(u"alwaysNotify"_q, SaveUserLists(values.alwaysNotify));
	json.insert(
		u"highlightAwaiting"_q,
		SaveUserLists(values.highlightAwaiting));
	json.insert(u"localPins"_q, SaveUserLists(values.localPins));

	QDir().mkpath(cWorkingDir() + u"tdata"_q);
	auto file = QSaveFile(SettingsPath());
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(json).toJson());
		file.commit();
	}
}

[[nodiscard]] uint64 AccountKey(not_null<PeerData*> peer) {
	return peer->session().uniqueId();
}

[[nodiscard]] uint64 UserKey(not_null<UserData*> user) {
	return peerToUser(user->id).bare;
}

[[nodiscard]] uint64 PeerKey(not_null<PeerData*> peer) {
	return peer->id.value;
}

[[nodiscard]] bool Contains(
		const UserLists &lists,
		not_null<PeerData*> peer,
		uint64 key) {
	const auto i = lists.find(AccountKey(peer));
	return (i != lists.end()) && i->second.contains(key);
}

[[nodiscard]] bool Contains(
		const UserLists &lists,
		not_null<UserData*> user) {
	return Contains(lists, user, UserKey(user));
}

[[nodiscard]] rpl::producer<bool> ContainsValue(
		const UserLists &lists,
		not_null<UserData*> user) {
	const auto pointer = &lists; // Lives in the static Current().
	return rpl::single(
		rpl::empty
	) | rpl::then(
		UserListsChanges().events()
	) | rpl::map([=] {
		return Contains(*pointer, user);
	}) | rpl::distinct_until_changed();
}

// Returns true if the list was changed.
bool SetContains(
		UserLists &lists,
		not_null<PeerData*> peer,
		uint64 key,
		bool enabled) {
	const auto account = AccountKey(peer);
	auto changed = false;
	if (enabled) {
		changed = lists[account].emplace(key).second;
	} else if (const auto i = lists.find(account); i != lists.end()) {
		changed = i->second.remove(key);
		if (i->second.empty()) {
			lists.erase(i);
		}
	}
	if (changed) {
		Save();
		UserListsChanges().fire({});
	}
	return changed;
}

bool SetContains(UserLists &lists, not_null<UserData*> user, bool enabled) {
	return SetContains(lists, user, UserKey(user), enabled);
}

} // namespace

int Choice(Option key) {
	[[maybe_unused]] const auto &loaded = Current();
	return Choices[int(key)].load();
}

void Choose(Option key, int index) {
	[[maybe_unused]] const auto &loaded = Current();
	Choices[int(key)].store(std::clamp(index, 0, Maxima[int(key)]));
	Save();
}

bool ScrollEffectsEnabled() {
	return Enabled(Feature::StaticScroll)
		|| Enabled(Feature::SimpleScroll)
		|| Enabled(Feature::PauseMedia);
}

void UpdatePressure(bool active) {
	Pressure.store(active);
}

bool SavingResources() {
	return Pressure.load() || Enabled(Feature::WeakDevice) || Profile() == 0;
}

bool Enabled(Feature feature) {
	[[maybe_unused]] const auto &loaded = Current();
	return (Flags.load(std::memory_order_relaxed) & (1ULL << int(feature))) != 0;
}

void SetEnabled(Feature feature, bool value) {
	[[maybe_unused]] const auto &loaded = Current();
	const auto bit = 1ULL << int(feature);
	if (value) {
		Flags.fetch_or(bit);
	} else {
		Flags.fetch_and(~bit);
	}
	if (!value && feature == Feature::RememberRoute) {
		ResetRoutes();
	} else {
		Save();
	}
}

int Profile() {
	[[maybe_unused]] const auto &loaded = Current();
	return Mode.load(std::memory_order_relaxed);
}

void SetProfile(int value) {
	[[maybe_unused]] const auto &loaded = Current();
	Mode.store(std::clamp(value, 0, 2));
	Save();
}

namespace {
struct RouteHealth {
	std::atomic<int> attempts = 0;
	std::atomic<int> successes = 0;
	std::atomic<int> latency = 0;
	std::atomic<crl::time> retry = 0;
};
std::array<std::array<RouteHealth, 5>, 6> Health;
} // namespace

void RouteAttempt(int dc, int route, bool success, int ms) {
	if (dc < 1 || dc > 5 || route < 0 || route > 4) {
		return;
	}
	auto &sample = Health[dc][route];
	if (!success) {
		++sample.attempts;
		sample.retry.store(crl::now() + 30000);
	} else {
		++sample.attempts;
		++sample.successes;
		sample.retry.store(0);
		const auto old = sample.latency.load();
		sample.latency.store(old ? (old * 3 + ms) / 4 : ms);
	}
}

int Recommended(int dc, bool media, int round) {
	const auto forced = Choice(media ? Option::MediaRoute : Option::Route);
	if (forced == 1) {
		return 0;
	}
	const auto adaptive = Enabled(Feature::AdaptiveRoute);
	const auto preferred = PreferredRoute(dc);
	auto best = 0;
	auto score = 10000000;
	for (auto i = 0; i != 4; ++i) {
		const auto route = 1 + ((round + (preferred ? preferred - 1 : 0) + i) % 4);
		if ((forced && route != forced - 1)
			|| (route == 4 && !Enabled(Feature::SecureHttp))
			|| (route != 4 && !Enabled(Feature::WebSocket))
			|| ((route == 2 || route == 3) && !Enabled(Feature::WebAlternates))) {
			continue;
		}
		const auto &item = Health[dc][route];
		const auto measured = item.latency.load();
		const auto cost = (adaptive && !forced)
			? ((item.retry.load() > crl::now()) ? 1000000 : 0)
				+ (measured ? measured : 30000) + i
			: i;
		if (cost < score) {
			score = cost;
			best = route;
		}
	}
	return best;
}

int PreferredRoute(int dc) {
	return (dc > 0 && dc <= 5 && Enabled(Feature::RememberRoute))
		? Routes[dc].load() : 0;
}

void RecordRoute(int dc, int route, int latency) {
	if (dc < 1 || dc > 5 || route < 0 || route > 4) {
		return;
	}
	[[maybe_unused]] const auto &loaded = Current();
	Latencies[dc].store(std::max(1, latency));
	if (Routes[dc].exchange(route) != route
		&& Enabled(Feature::RememberRoute)
		&& !PendingSave.exchange(true)) {
		crl::on_main([] {
			PendingSave.store(false);
			Save();
		});
	}
}

void ResetRoutes() {
	[[maybe_unused]] const auto &loaded = Current();
	for (auto dc = 1; dc <= 5; ++dc) {
		Routes[dc].store(0);
		Latencies[dc].store(0);
		for (auto &sample : Health[dc]) {
			sample.retry.store(0);
			sample.latency.store(0);
			sample.attempts.store(0);
			sample.successes.store(0);
		}
	}
	Save();
}

QString RouteSummary() {
	[[maybe_unused]] const auto &loaded = Current();
	const auto names = std::array{
		u"TCP / HTTP"_q, u"WSS"_q, u"Web K"_q, u"Web A"_q, u"HTTPS"_q };
	auto result = QString();
	for (auto dc = 1; dc <= 5; ++dc) {
		const auto ms = Latencies[dc].load();
		if (ms) {
			result += u"\nDC%1 · %2 · %3 мс"_q.arg(dc).arg(names[Routes[dc].load()]).arg(ms);
		}
	}
	for (auto dc = 1; dc <= 5; ++dc) {
		for (auto i = 0; i != 5; ++i) {
			const auto &sample = Health[dc][i];
			if (const auto count = sample.attempts.load()) {
				result += u"\nDC%1 %2 · %3/%4 · %5 мс"_q.arg(dc).arg(names[i])
					.arg(sample.successes.load()).arg(count).arg(sample.latency.load());
			}
		}
	}
	return result.isEmpty()
		? u"\nНет данных о прямых подключениях"_q
		: result;
}

bool IncomingCallsEnabled(uint64 account) {
	return !Current().mutedCallAccounts.contains(account);
}

void SetIncomingCallsEnabled(uint64 account, bool enabled) {
	if (!account || IncomingCallsEnabled(account) == enabled) {
		return;
	}
	auto &muted = Current().mutedCallAccounts;
	if (enabled) {
		muted.erase(account);
	} else {
		muted.emplace(account);
	}
	Save();
}

bool NotifyDeletedEnabled() {
	return Current().notifyDeleted;
}

void SetNotifyDeletedEnabled(bool enabled) {
	Current().notifyDeleted = enabled;
	Save();
}

bool NotifyEditedEnabled() {
	return Current().notifyEdited;
}

void SetNotifyEditedEnabled(bool enabled) {
	Current().notifyEdited = enabled;
	Save();
}

int DeletedGroupLimit() {
	return Current().deletedGroupLimit;
}

void SetDeletedGroupLimit(int limit) {
	Current().deletedGroupLimit = std::max(limit, 0);
	Save();
}

bool TooLargeToSaveDeleted(not_null<PeerData*> peer) {
	const auto limit = DeletedGroupLimit();
	if (!limit) {
		return false;
	}
	if (const auto channel = peer->asMegagroup()) {
		if (channel->isGigagroup()) {
			return true;
		} else if (!channel->membersCountKnown()) {
			// membersCount() reads 1 while the count is unknown, which
			// would make a huge group look small. Treat it as too large
			// and ask for the full peer once, so the real count arrives.
			// Keyed by account too, the same channel can be in several.
			static auto requested = base::flat_set<std::pair<uint64, PeerId>>();
			const auto key = std::make_pair(
				channel->session().uniqueId(),
				channel->id);
			if (requested.emplace(key).second) {
				channel->session().api().requestFullPeer(channel);
			}
			return true;
		}
		return channel->membersCount() > limit;
	} else if (const auto chat = peer->asChat()) {
		// Legacy groups are small, an unknown count saves.
		return chat->count > limit;
	}
	return false;
}

bool AlwaysNotifyEnabled(not_null<UserData*> user) {
	return Contains(Current().alwaysNotify, user);
}

rpl::producer<bool> AlwaysNotifyValue(not_null<UserData*> user) {
	return ContainsValue(Current().alwaysNotify, user);
}

void SetAlwaysNotifyEnabled(not_null<UserData*> user, bool enabled) {
	SetContains(Current().alwaysNotify, user, enabled);
}

bool HighlightAwaitingEnabled(not_null<UserData*> user) {
	return Contains(Current().highlightAwaiting, user);
}

rpl::producer<bool> HighlightAwaitingValue(not_null<UserData*> user) {
	return ContainsValue(Current().highlightAwaiting, user);
}

void SetHighlightAwaitingEnabled(not_null<UserData*> user, bool enabled) {
	if (SetContains(Current().highlightAwaiting, user, enabled)) {
		// Repaint the chat in the chats list.
		if (const auto history = user->owner().historyLoaded(user.get())) {
			history->updateChatListEntry();
		}
	}
}

bool LocalPinEnabled(not_null<PeerData*> peer) {
	return Contains(Current().localPins, peer, PeerKey(peer));
}

void SetLocalPinEnabled(not_null<PeerData*> peer, bool enabled) {
	SetContains(Current().localPins, peer, PeerKey(peer), enabled);
}

} // namespace Shade
