// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/filters/filters_cache_controller.h"

#include "ayu/data/ayu_database.h"
#include "ayu/features/filters/filters_controller.h"
#include "data/data_groups.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "main/main_session.h"
#include <array>
#include <map>
#include <set>
#include "history/history.h"
#include "history/history_item.h"
#include "rpl/event_stream.h"

#include <memory>
#include <mutex>
#include <unordered_set>

namespace FiltersCacheController {

std::mutex rebuildMutex;
std::mutex cacheMutex;
std::mutex filteredMessagesMutex;

rpl::event_stream<> filtersUpdateStream;

void fireUpdate() {
	filtersUpdateStream.fire({});
}

rpl::producer<> updates() {
	return filtersUpdateStream.events();
}

std::shared_ptr<const Cache> cache;

static std::pair<uint64, uint64> FilterKey(not_null<PeerData*> peer) {
	return { peer->session().uniqueId(), peer->id.value };
}

using DialogKey = std::pair<uint64, uint64>;
std::map<DialogKey, std::unordered_set<int64>> filteredMessages;

// Most regex checks do not match. Bound this derived cache across accounts.
// A collision only forces another check; the full identity is always compared.
struct Miss {
	DialogKey dialog;
	int64 message = 0;
	friend bool operator==(const Miss&, const Miss&) = default;
};
constexpr auto kMissSlots = 8192;
std::array<std::optional<Miss>, kMissSlots> misses;

auto &MissSlot(const Miss &key) {
	const auto hash = (key.dialog.first * 31 + key.dialog.second) * 131
		+ uint64(key.message);
	return misses[(hash ^ (hash >> 32)) % kMissSlots];
}

void Forget(const Miss &key) {
	auto &slot = MissSlot(key);
	if (slot == key) {
		slot.reset();
	}
	const auto i = filteredMessages.find(key.dialog);
	if (i != filteredMessages.end() && i->second.erase(key.message)
			&& i->second.empty()) {
		filteredMessages.erase(i);
	}
}

std::set<std::pair<uint64, uint64>> dialogsWithHiddenBlockedMessages; // purely for show / hide filtered messages

std::shared_ptr<const Cache> buildCache() {
	const auto filters = AyuDatabase::getAllRegexFilters();
	const auto exclusions = AyuDatabase::getAllFiltersExclusions();

	auto shared = std::vector<HashablePattern>();
	auto byDialogId = std::unordered_map<ID, std::vector<ReversiblePattern>>();

	for (const auto &filter : filters) {
		if (!filter.enabled || filter.text.empty()) {
			continue;
		}

		auto flags = int(UREGEX_MULTILINE);
		if (filter.caseInsensitive) {
			flags |= UREGEX_CASE_INSENSITIVE;
		}

		auto status = U_ZERO_ERROR;
		const auto pattern = icu::RegexPattern::compile(
			icu::UnicodeString::fromUTF8(filter.text),
			flags,
			status);
		if (!pattern) {
			continue;
		}

		if (filter.dialogId) {
			byDialogId[*filter.dialogId].push_back({
				std::shared_ptr<icu::RegexPattern>(pattern),
				filter.reversed,
			});
		} else {
			shared.push_back({
				filter.id,
				{
					std::shared_ptr<icu::RegexPattern>(pattern),
					filter.reversed,
				},
			});
		}
	}

	auto exclByDialogId = buildExclusions(exclusions, shared);
	auto result = std::make_shared<Cache>();
	result->sharedPatterns = std::move(shared);
	result->patternsByDialogId = std::move(byDialogId);
	result->exclusionsByDialogId = std::move(exclByDialogId);

	return result;
}

void rebuildCache() {
	const auto rebuildLock = std::lock_guard(rebuildMutex);
	auto next = buildCache();
	{
		const auto cacheLock = std::lock_guard(cacheMutex);
		const auto filteredLock = std::lock_guard(filteredMessagesMutex);
		cache = std::move(next);
		filteredMessages.clear();
		misses.fill(std::nullopt);
		dialogsWithHiddenBlockedMessages.clear();
	}
}

ExclusionsByDialogId buildExclusions(
		const std::vector<RegexFilterGlobalExclusion> &exclusions,
		const std::vector<HashablePattern> &shared) {
	auto exclusionsByDialogId = ExclusionsByDialogId();

	for (const auto &exclusion : exclusions) {
		auto &exclusionSet = exclusionsByDialogId[exclusion.dialogId];

		for (const auto &filter : shared) {
			if (filter.id == exclusion.filterId) {
				exclusionSet.insert(filter);
				break;
			}
		}
	}
	return exclusionsByDialogId;
}

std::shared_ptr<const Cache> snapshot() {
	{
		const auto lock = std::lock_guard(cacheMutex);
		if (cache) {
			return cache;
		}
	}

	const auto rebuildLock = std::lock_guard(rebuildMutex);
	{
		const auto lock = std::lock_guard(cacheMutex);
		if (cache) {
			return cache;
		}
	}

	auto next = buildCache();
	const auto lock = std::lock_guard(cacheMutex);
	if (!cache) {
		cache = std::move(next);
	}
	return cache;
}

std::optional<bool> isFiltered(not_null<HistoryItem*> item) {
	const auto lock = std::lock_guard(filteredMessagesMutex);
	const auto key = Miss{ FilterKey(item->history()->peer), item->id.bare };
	if (MissSlot(key) == key) {
		return false;
	}
	const auto i = filteredMessages.find(key.dialog);
	if (i != filteredMessages.end() && i->second.contains(key.message)) {
		return true;
	}
	return std::nullopt;
}

bool hasFilteredMessages(not_null<PeerData*> peer) {
	const auto lock = std::lock_guard(filteredMessagesMutex);
	const auto key = FilterKey(peer);
	return dialogsWithHiddenBlockedMessages.contains(key) || filteredMessages.contains(key);
}

void putHiddenBlockedMessage(not_null<HistoryItem*> item) {
	const auto lock = std::lock_guard(filteredMessagesMutex);
	dialogsWithHiddenBlockedMessages.insert(FilterKey(item->history()->peer));
}

void putFiltered(
		not_null<HistoryItem*> item,
		const Data::Group *group,
		bool res,
		const std::shared_ptr<const Cache> &matchedCache) {
	const auto cacheLock = std::lock_guard(cacheMutex);
	if (cache != matchedCache) {
		return;
	}

	const auto filteredLock = std::lock_guard(filteredMessagesMutex);
	const auto key = Miss{ FilterKey(item->history()->peer), item->id.bare };
	if (!res) {
		Forget(key);
		MissSlot(key) = key;
		return;
	}
	auto &dialog = filteredMessages[key.dialog];
	const auto mark = [&](int64 message) {
		const auto matched = Miss{ key.dialog, message };
		auto &slot = MissSlot(matched);
		if (slot == matched) {
			slot.reset();
		}
		dialog.insert(message);
	};
	mark(key.message);
	if (group) {
		for (const auto &groupItem : group->items) {
			mark(groupItem->id.bare);
		}
	}
}

void invalidateSingle(not_null<HistoryItem*> item) {
	Forget({ FilterKey(item->history()->peer), item->id.bare });
}

void invalidate(not_null<HistoryItem*> item) {
	const auto lock = std::lock_guard(filteredMessagesMutex);
	if (const auto group = item->history()->owner().groups().find(item)) {
		for (const auto &groupItem : group->items) {
			invalidateSingle(groupItem);
		}
	} else {
		invalidateSingle(item);
	}
}

} // namespace FiltersCacheController
