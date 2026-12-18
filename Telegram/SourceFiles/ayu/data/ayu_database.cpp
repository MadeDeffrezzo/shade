// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "shade/shade_performance.h"
#include "ayu/data/ayu_database.h"

#include "ayu/data/entities.h"
#include "ayu/libs/sqlite/sqlite_orm.h"
#include "base/unixtime.h"

#include <crl/crl_on_main.h>
#include <crl/crl_queue.h>
#include <crl/crl_async.h>
#include <tuple>

#include <limits>
#include <mutex>

#include "shade/shade_privacy.ipp"

using namespace sqlite_orm;

namespace {

constexpr auto kLatestVersion = 1;

std::mutex databaseMutex;

auto storage = make_storage(
	"./tdata/ayudata.db",
	make_table<SchemaVersion>(
		"SchemaVersion",
		make_column("id", &SchemaVersion::id, primary_key()),
		make_column("version", &SchemaVersion::version)
	),
	make_index(
		"idx_deleted_message_userId_dialogId_topicId_messageId",
		column<DeletedMessage>(&DeletedMessage::userId),
		column<DeletedMessage>(&DeletedMessage::dialogId),
		column<DeletedMessage>(&DeletedMessage::topicId),
		column<DeletedMessage>(&DeletedMessage::messageId)),
	make_index(
		"idx_deleted_message_userId_dialogId_messageId",
		column<DeletedMessage>(&DeletedMessage::userId),
		column<DeletedMessage>(&DeletedMessage::dialogId),
		column<DeletedMessage>(&DeletedMessage::messageId)),
	make_index(
		"idx_edited_message_userId_dialogId_messageId",
		column<EditedMessage>(&EditedMessage::userId),
		column<EditedMessage>(&EditedMessage::dialogId),
		column<EditedMessage>(&EditedMessage::messageId)),
	make_table<DeletedMessage>(
		"DeletedMessage",
		make_column("fakeId", &DeletedMessage::fakeId, primary_key().autoincrement()),
		make_column("userId", &DeletedMessage::userId),
		make_column("dialogId", &DeletedMessage::dialogId),
		make_column("groupedId", &DeletedMessage::groupedId),
		make_column("peerId", &DeletedMessage::peerId),
		make_column("fromId", &DeletedMessage::fromId),
		make_column("topicId", &DeletedMessage::topicId),
		make_column("messageId", &DeletedMessage::messageId),
		make_column("date", &DeletedMessage::date),
		make_column("flags", &DeletedMessage::flags),
		make_column("editDate", &DeletedMessage::editDate),
		make_column("views", &DeletedMessage::views),
		make_column("fwdFlags", &DeletedMessage::fwdFlags),
		make_column("fwdFromId", &DeletedMessage::fwdFromId),
		make_column("fwdName", &DeletedMessage::fwdName),
		make_column("fwdDate", &DeletedMessage::fwdDate),
		make_column("fwdPostAuthor", &DeletedMessage::fwdPostAuthor),
		make_column("replyFlags", &DeletedMessage::replyFlags),
		make_column("replyMessageId", &DeletedMessage::replyMessageId),
		make_column("replyPeerId", &DeletedMessage::replyPeerId),
		make_column("replyTopId", &DeletedMessage::replyTopId),
		make_column("replyForumTopic", &DeletedMessage::replyForumTopic),
		make_column("replySerialized", &DeletedMessage::replySerialized),
		make_column("entityCreateDate", &DeletedMessage::entityCreateDate),
		make_column("text", &DeletedMessage::text),
		make_column("textEntities", &DeletedMessage::textEntities),
		make_column("mediaPath", &DeletedMessage::mediaPath),
		make_column("hqThumbPath", &DeletedMessage::hqThumbPath),
		make_column("documentType", &DeletedMessage::documentType),
		make_column("documentSerialized", &DeletedMessage::documentSerialized),
		make_column("thumbsSerialized", &DeletedMessage::thumbsSerialized),
		make_column("documentAttributesSerialized", &DeletedMessage::documentAttributesSerialized),
		make_column("mimeType", &DeletedMessage::mimeType)
	),
	make_table<EditedMessage>(
		"EditedMessage",
		make_column("fakeId", &EditedMessage::fakeId, primary_key().autoincrement()),
		make_column("userId", &EditedMessage::userId),
		make_column("dialogId", &EditedMessage::dialogId),
		make_column("groupedId", &EditedMessage::groupedId),
		make_column("peerId", &EditedMessage::peerId),
		make_column("fromId", &EditedMessage::fromId),
		make_column("topicId", &EditedMessage::topicId),
		make_column("messageId", &EditedMessage::messageId),
		make_column("date", &EditedMessage::date),
		make_column("flags", &EditedMessage::flags),
		make_column("editDate", &EditedMessage::editDate),
		make_column("views", &EditedMessage::views),
		make_column("fwdFlags", &EditedMessage::fwdFlags),
		make_column("fwdFromId", &EditedMessage::fwdFromId),
		make_column("fwdName", &EditedMessage::fwdName),
		make_column("fwdDate", &EditedMessage::fwdDate),
		make_column("fwdPostAuthor", &EditedMessage::fwdPostAuthor),
		make_column("replyFlags", &EditedMessage::replyFlags),
		make_column("replyMessageId", &EditedMessage::replyMessageId),
		make_column("replyPeerId", &EditedMessage::replyPeerId),
		make_column("replyTopId", &EditedMessage::replyTopId),
		make_column("replyForumTopic", &EditedMessage::replyForumTopic),
		make_column("replySerialized", &EditedMessage::replySerialized),
		make_column("entityCreateDate", &EditedMessage::entityCreateDate),
		make_column("text", &EditedMessage::text),
		make_column("textEntities", &EditedMessage::textEntities),
		make_column("mediaPath", &EditedMessage::mediaPath),
		make_column("hqThumbPath", &EditedMessage::hqThumbPath),
		make_column("documentType", &EditedMessage::documentType),
		make_column("documentSerialized", &EditedMessage::documentSerialized),
		make_column("thumbsSerialized", &EditedMessage::thumbsSerialized),
		make_column("documentAttributesSerialized", &EditedMessage::documentAttributesSerialized),
		make_column("mimeType", &EditedMessage::mimeType)
	),
	make_table<DeletedDialog>(
		"DeletedDialog",
		make_column("fakeId", &DeletedDialog::fakeId, primary_key().autoincrement()),
		make_column("userId", &DeletedDialog::userId),
		make_column("dialogId", &DeletedDialog::dialogId),
		make_column("peerId", &DeletedDialog::peerId),
		make_column("folderId", &DeletedDialog::folderId),
		make_column("topMessage", &DeletedDialog::topMessage),
		make_column("lastMessageDate", &DeletedDialog::lastMessageDate),
		make_column("flags", &DeletedDialog::flags),
		make_column("entityCreateDate", &DeletedDialog::entityCreateDate)
	),
	make_table<RegexFilter>(
		"RegexFilter",
		make_column("id", &RegexFilter::id, primary_key()),
		make_column("text", &RegexFilter::text),
		make_column("enabled", &RegexFilter::enabled),
		make_column("reversed", &RegexFilter::reversed),
		make_column("caseInsensitive", &RegexFilter::caseInsensitive),
		make_column("dialogId", &RegexFilter::dialogId)
	),
	make_table<RegexFilterGlobalExclusion>(
		"RegexFilterGlobalExclusion",
		make_column("fakeId", &RegexFilterGlobalExclusion::fakeId, primary_key().autoincrement()),
		make_column("dialogId", &RegexFilterGlobalExclusion::dialogId),
		make_column("filterId", &RegexFilterGlobalExclusion::filterId)
	),
	make_table<SpyMessageRead>(
		"SpyMessageRead",
		make_column("fakeId", &SpyMessageRead::fakeId, primary_key().autoincrement()),
		make_column("userId", &SpyMessageRead::userId),
		make_column("dialogId", &SpyMessageRead::dialogId),
		make_column("messageId", &SpyMessageRead::messageId),
		make_column("entityCreateDate", &SpyMessageRead::entityCreateDate)
	),
	make_table<SpyMessageContentsRead>(
		"SpyMessageContentsRead",
		make_column("fakeId", &SpyMessageContentsRead::fakeId, primary_key().autoincrement()),
		make_column("userId", &SpyMessageContentsRead::userId),
		make_column("dialogId", &SpyMessageContentsRead::dialogId),
		make_column("messageId", &SpyMessageContentsRead::messageId),
		make_column("entityCreateDate", &SpyMessageContentsRead::entityCreateDate)
	)
);

void MigrateToV1(decltype(storage) &storage) {
	// drop RegexFilter table as we've added primary_key()
	storage.drop_table_if_exists("RegexFilter");
}

void RunMigrations(decltype(storage) &storage) {
	const auto migrations = std::map<int, Fn<void(decltype(storage) &)>>{
		{ 1, MigrateToV1 },
	};

	auto currentVersion = 0;
	try {
		if (const auto versionRow = storage.get_pointer<SchemaVersion>(1)) {
			currentVersion = versionRow->version;
		} else {
			storage.insert(SchemaVersion{1, 0});
		}
	} catch (...) {
		LOG(("No SchemaVersion, assuming 0"));
		storage.insert(SchemaVersion{1, 0});
	}

	if (currentVersion >= kLatestVersion) {
		LOG(("Database is ok"));
		return;
	}

	LOG(("Database version: %1. Latest version: %2.")
		.arg(currentVersion)
		.arg(kLatestVersion));

	for (auto v = currentVersion + 1; v <= kLatestVersion; ++v) {
		if (migrations.contains(v)) {
			try {
				LOG(("Migration for version: %1").arg(v));
				storage.begin_transaction();

				migrations.at(v)(storage);

				storage.update_all(
					set(c(&SchemaVersion::version) = v),
					where(c(&SchemaVersion::id) == 1));
				storage.commit();
				LOG(("Applied migration for version: %1.").arg(v));
			} catch (...) {
				storage.rollback();
				LOG(("Failed to apply migration for version: %1.").arg(v));
				throw;
			}
		}
	}
}

} // namespace

namespace AyuDatabase {
namespace {

void RelocateDatabaseFiles(const QString &target, bool keepOriginal) {
	const auto suffixes = {
		u".db"_q,
		u".db-shm"_q,
		u".db-wal"_q,
	};
	for (const auto &suffix : suffixes) {
		const auto path = u"./tdata/ayudata"_q + suffix;
		if (!QFile::exists(path)) {
			continue;
		}
		const auto destination = target + suffix;
		const auto done = keepOriginal
			? QFile::copy(path, destination)
			: QFile::rename(path, destination);
		if (!done) {
			LOG(("Failed to relocate %1 to %2").arg(path, destination));
		}
	}
}

void RecreateDatabase() {
	moveCurrentDatabase();
	try {
		storage.sync_schema(true);
		storage.replace(SchemaVersion{1, kLatestVersion});
	} catch (const std::exception &ex) {
		LOG(("Failed to recreate database: %1").arg(ex.what()));
	}
}

void SyncSchema() {
	const auto simulated = storage.sync_schema_simulate(true);
	for (const auto &[table, result] : simulated) {
		if (result == sync_schema_result::dropped_and_recreated) {
			LOG(("Table %1 will be recreated, backing up the database.")
				.arg(QString::fromStdString(table)));
			RelocateDatabaseFiles(
				u"./tdata/ayudata_backup_%1"_q.arg(base::unixtime::now()),
				true);
			break;
		}
	}
	storage.sync_schema(true);
}

// Shade: saving deleted and edited messages runs on one background queue,
// so the UI thread never waits for the disk. The queue keeps the order of
// writes, and the reads still take databaseMutex.
[[nodiscard]] crl::queue &WriteQueue() {
	static const auto result = new crl::queue();
	return *result;
}

// Deleted messages from one pass of the event loop, saved as one
// transaction: a moderated group deletes hundreds at once. Main thread only.
[[nodiscard]] std::vector<DeletedMessage> &PendingDeleted() {
	static auto result = std::vector<DeletedMessage>();
	return result;
}

void SendPendingDeleted() {
	auto &pending = PendingDeleted();
	if (pending.empty()) {
		return;
	}
	WriteQueue().async([messages = std::exchange(pending, {})] {
		std::lock_guard lock(databaseMutex);
		try {
			storage.begin_transaction();
			for (const auto &message : messages) {
				storage.insert(message);
			}
			storage.commit();
		} catch (const std::exception &ex) {
			try {
				storage.rollback();
			} catch (...) {
			}
			LOG(("Failed to save deleted messages for some reason: %1"
				).arg(ex.what()));
		}
	});
}

struct EditBatch {
	std::vector<EditedMessage> items;
	size_t bytes = 0;
};

EditBatch &PendingEdits() {
	static auto batch = EditBatch();
	return batch;
}

// The caller holds databaseMutex. Keep the insertion order; only deduplicate
// the keys for which the retention limit must be checked.
bool StoreEdits(const EditedMessage *first, const EditedMessage *last, int cap) {
	try {
		auto keys = base::flat_set<std::tuple<ID, ID, int>>();
		storage.begin_transaction();
		for (auto i = first; i != last; ++i) {
			storage.insert(*i);
			keys.emplace(i->userId, i->dialogId, i->messageId);
		}
		for (const auto &[user, dialog, id] : keys) {
			const auto same = [&] {
				return column<EditedMessage>(&EditedMessage::userId) == user
					and column<EditedMessage>(&EditedMessage::dialogId) == dialog
					and column<EditedMessage>(&EditedMessage::messageId) == id;
			};
			const auto key = column<EditedMessage>(&EditedMessage::fakeId);
			const auto cutoff = storage.select(key, where(same()),
				order_by(key).desc(), limit(1, offset(cap)));
			if (!cutoff.empty()) {
				storage.remove_all<EditedMessage>(where(same() and key <= cutoff.front()));
			}
		}
		storage.commit();
		return true;
	} catch (const std::exception &ex) {
		try {
			storage.rollback();
		} catch (...) {
		}
		LOG(("Shade: saving revisions failed: %1").arg(ex.what()));
		return false;
	}
}

void SendPendingEdits() {
	auto &batch = PendingEdits();
	if (batch.items.empty()) {
		return;
	}
	batch.bytes = 0;
	const auto cap = std::array{ 100, 200, 500, 1000 }[Shade::Choice(Shade::Option::Revisions)];
	WriteQueue().async([items = std::exchange(batch.items, {}), cap] {
		std::lock_guard lock(databaseMutex);
		if (!StoreEdits(items.data(), items.data() + items.size(), cap) && items.size() > 1) {
			// One malformed row should not drop unrelated edits in the batch.
			for (const auto &item : items) {
				StoreEdits(&item, &item + 1, cap);
			}
		}
	});
}

} // namespace

void releaseMemory() {
	WriteQueue().async([] {
		std::lock_guard lock(databaseMutex);
		try {
			storage.db_release_memory();
		} catch (...) {
		}
	});
}

void scheduleRead(std::function<void()> action) {
	SendPendingDeleted();
	SendPendingEdits();
	WriteQueue().async([action = std::move(action)]() mutable {
		crl::async(std::move(action));
	});
}

void flush() {
	SendPendingDeleted();
	SendPendingEdits();
	WriteQueue().sync([] {});
}

void moveCurrentDatabase() {
	RelocateDatabaseFiles(
		u"./tdata/ayudata_%1"_q.arg(base::unixtime::now()),
		false);
}

void initialize() {
	std::lock_guard lock(databaseMutex);
	const auto stop = [] {
		QMessageBox::critical(nullptr, QStringLiteral("Shade"),
			QStringLiteral("Не удалось открыть журнал или изменить шифрование. Проверьте профиль Windows, место на диске и файлы ayudata.db и shade-privacy.ini. База не будет пересоздана."));
		std::exit(1);
	};
	if (!Shade::Privacy::Prepare(storage.filename().c_str())) stop();
	storage.on_open = [](sqlite3 *db) {
		if (!Shade::Privacy::Unlock(db)) throw std::runtime_error("Journal key unavailable");
	};
	try {
		storage.open_forever();
	} catch (...) {
		stop();
	}
	Shade::Privacy::Start();
	try {
		SyncSchema();

		RunMigrations(storage);

		SyncSchema();
	} catch (const std::exception &ex) {
		LOG(("Database initialization failed: %1").arg(ex.what()));
		stop();
	}

	// Shade: a write-ahead log without a disk flush on every commit,
	// so saving deleted and edited messages does not block the UI.
	try {
		storage.pragma.journal_mode(journal_mode::WAL);
		storage.pragma.synchronous(1); // NORMAL
	} catch (const std::exception &ex) {
		LOG(("Shade: failed to tune the database: %1").arg(ex.what()));
	}
}

void addEditedMessage(EditedMessage message) {
	// Main thread. Flush on the next event-loop turn, or sooner on a burst.
	auto &batch = PendingEdits();
	const auto first = batch.items.empty();
	batch.bytes += message.text.size() + message.textEntities.size();
	batch.items.push_back(std::move(message));
	if (batch.items.size() >= 64 || batch.bytes >= 512 * 1024) {
		SendPendingEdits();
	} else if (first) {
		crl::on_main([] { SendPendingEdits(); });
	}
}

std::vector<EditedMessage> getEditedMessages(
		ID userId,
		ID dialogId,
		ID messageId,
		ID minId,
		ID maxId,
		int totalLimit) {
	std::lock_guard lock(databaseMutex);
	try {
		const auto lo = minId ? minId : std::numeric_limits<ID>::min();
		const auto hi = maxId ? maxId : std::numeric_limits<ID>::max();
		return storage.get_all<EditedMessage>(
			where(
				column<EditedMessage>(&EditedMessage::userId) == userId
				and column<EditedMessage>(&EditedMessage::dialogId) == dialogId
				and column<EditedMessage>(&EditedMessage::messageId) == messageId
				and column<EditedMessage>(&EditedMessage::fakeId) > lo
				and column<EditedMessage>(&EditedMessage::fakeId) < hi
			),
			order_by(column<EditedMessage>(&EditedMessage::fakeId)).desc(),
			limit(totalLimit)
		);
	} catch (const std::exception &ex) {
		LOG(("Failed to get edited messages: %1").arg(ex.what()));
		return {};
	}
}

bool hasRevisions(ID userId, ID dialogId, ID messageId) {
	std::lock_guard lock(databaseMutex);
	try {
		return !storage.select(
			columns(column<EditedMessage>(&EditedMessage::messageId)),
			where(
				column<EditedMessage>(&EditedMessage::userId) == userId
				and column<EditedMessage>(&EditedMessage::dialogId) == dialogId
				and column<EditedMessage>(&EditedMessage::messageId) == messageId
			),
			limit(1)
		).empty();
	} catch (const std::exception &ex) {
		LOG(("Failed to check if message has revisions: %1").arg(ex.what()));
		return false;
	}
}

void removeEditedMessage(ID fakeId) {
	SendPendingEdits();
	WriteQueue().async([=] {
		std::lock_guard lock(databaseMutex);
		try {
			storage.remove_all<EditedMessage>(
				where(column<EditedMessage>(&EditedMessage::fakeId) == fakeId)
			);
		} catch (const std::exception &ex) {
			LOG(("Failed to remove edited message: %1").arg(ex.what()));
		}
	});
}

void addDeletedMessage(DeletedMessage message) {
	auto &pending = PendingDeleted();
	const auto first = pending.empty();
	pending.push_back(std::move(message));
	if (first) {
		crl::on_main([] {
			SendPendingDeleted();
		});
	}
}

std::vector<DeletedMessage> getDeletedMessages(
		ID userId,
		ID dialogId,
		ID topicId,
		ID minId,
		ID maxId,
		int totalLimit,
		const std::string &searchQuery) {
	std::lock_guard lock(databaseMutex);
	try {
		const auto lo = minId ? minId : std::numeric_limits<ID>::min();
		const auto hi = maxId ? maxId : std::numeric_limits<ID>::max();
		const auto id = column<DeletedMessage>(&DeletedMessage::messageId);
		const auto range = column<DeletedMessage>(&DeletedMessage::userId) == userId
			and column<DeletedMessage>(&DeletedMessage::dialogId) == dialogId
			and id > lo and id < hi;
		const auto fetch = [&](auto condition) {
			return storage.get_all<DeletedMessage>(where(std::move(condition)),
				order_by(id).desc(), limit(totalLimit));
		};
		const auto search = [&](auto condition) {
			if (searchQuery.empty()) {
				return fetch(std::move(condition));
			}
			auto pattern = std::string("%");
			pattern.reserve(searchQuery.size() + 2);
			for (const auto ch : searchQuery) {
				if (ch == '%' || ch == '_' || ch == '\\') {
					pattern += '\\';
				}
				pattern += ch;
			}
			pattern += '%';
			return fetch(std::move(condition) and like(
				column<DeletedMessage>(&DeletedMessage::text), pattern, "\\"));
		};
		return topicId
			? search(range and column<DeletedMessage>(&DeletedMessage::topicId) == topicId)
			: search(range);
	} catch (const std::exception &ex) {
		LOG(("Failed to get deleted messages: %1").arg(ex.what()));
		return {};
	}
}

bool hasDeletedMessages(ID userId, ID dialogId, ID topicId) {
	std::lock_guard lock(databaseMutex);
	try {
		return !storage.select(
			columns(column<DeletedMessage>(&DeletedMessage::dialogId)),
			where(
				column<DeletedMessage>(&DeletedMessage::userId) == userId
				and column<DeletedMessage>(&DeletedMessage::dialogId) == dialogId
				and (column<DeletedMessage>(&DeletedMessage::topicId) == topicId or topicId == 0)
			),
			limit(1)
		).empty();
	} catch (const std::exception &ex) {
		LOG(("Failed to check if dialog has deleted message: %1").arg(ex.what()));
		return false;
	}
}

void removeDeletedMessage(ID userId, ID dialogId, ID messageId) {
	SendPendingDeleted(); // Not to save it again after the removal.
	WriteQueue().async([=] {
		std::lock_guard lock(databaseMutex);
		try {
			storage.remove_all<DeletedMessage>(
				where(
					column<DeletedMessage>(&DeletedMessage::userId) == userId
					and column<DeletedMessage>(&DeletedMessage::dialogId) == dialogId
					and column<DeletedMessage>(&DeletedMessage::messageId) == messageId
				)
			);
		} catch (const std::exception &ex) {
			LOG(("Failed to remove deleted message: %1").arg(ex.what()));
		}
	});
}

void clearDeletedMessages(ID userId, ID dialogId, ID topicId) {
	SendPendingDeleted(); // Not to save them again after the clearing.
	WriteQueue().async([=] {
		std::lock_guard lock(databaseMutex);
		try {
			storage.remove_all<DeletedMessage>(
				where(
					column<DeletedMessage>(&DeletedMessage::userId) == userId
					and column<DeletedMessage>(&DeletedMessage::dialogId) == dialogId
					and (column<DeletedMessage>(&DeletedMessage::topicId) == topicId or topicId == 0)
				)
			);
		} catch (const std::exception &ex) {
			LOG(("Failed to clear deleted messages: %1").arg(ex.what()));
		}
	});
}

template<typename T>
std::vector<T> getAllT() {
	std::lock_guard lock(databaseMutex);
	try {
		return storage.get_all<T>();
	} catch (const std::exception &ex) {
		LOG(("Failed to get all: %1").arg(ex.what()));
		return {};
	}
}

std::vector<RegexFilter> getAllRegexFilters() {
	return getAllT<RegexFilter>();
}

std::vector<RegexFilterGlobalExclusion> getAllFiltersExclusions() {
	return getAllT<RegexFilterGlobalExclusion>();
}

std::vector<RegexFilter> getExcludedByDialogId(ID dialogId) {
	std::lock_guard lock(databaseMutex);
	try {
		return storage.get_all<RegexFilter>(
			where(in(
				&RegexFilter::id,
				storage.select(
					columns(&RegexFilterGlobalExclusion::filterId),
					where(is_equal(
						&RegexFilterGlobalExclusion::dialogId,
						dialogId))))));
	} catch (const std::exception &ex) {
		LOG(("Failed to get excluded by dialog id: %1").arg(ex.what()));
		return {};
	}
}

int getCount() {
	std::lock_guard lock(databaseMutex);
	try {
		return storage.count<RegexFilter>();
	} catch (const std::exception &ex) {
		LOG(("Failed to get count: %1").arg(ex.what()));
		return 0;
	}
}

RegexFilter getById(std::vector<char> id) {
	std::lock_guard lock(databaseMutex);
	try {
		return storage.get<RegexFilter>(std::move(id));
	} catch (const std::exception &ex) {
		LOG(("Failed to get filters by id: %1").arg(ex.what()));
		return {};
	}
}

std::vector<RegexFilter> getShared() {
	std::lock_guard lock(databaseMutex);
	try {
		return storage.get_all<RegexFilter>(
			where(is_null(column<RegexFilter>(&RegexFilter::dialogId)))
		);
	} catch (const std::exception &ex) {
		LOG(("Failed to get shared filters: %1").arg(ex.what()));
		return {};
	}
}

std::vector<RegexFilter> getByDialogId(ID dialogId) {
	std::lock_guard lock(databaseMutex);
	try {
		return storage.get_all<RegexFilter>(
			where(column<RegexFilter>(&RegexFilter::dialogId) == dialogId)
		);
	} catch (const std::exception &ex) {
		LOG(("Failed to get filters by dialog id: %1").arg(ex.what()));
		return {};
	}
}

void addRegexFilter(const RegexFilter &filter) {
	std::lock_guard lock(databaseMutex);
	try {
		storage.begin_transaction();
		storage.replace(filter); // we're using replace as we set std::vector<char> as primary key
		storage.commit();
	} catch (const std::exception &ex) {
		try {
			storage.rollback();
		} catch (...) {
		}
		LOG(("Failed to save regex filter for some reason: %1").arg(ex.what()));
	}
}

void addRegexExclusion(const RegexFilterGlobalExclusion &exclusion) {
	std::lock_guard lock(databaseMutex);
	try {
		storage.begin_transaction();
		storage.insert(exclusion);
		storage.commit();
	} catch (const std::exception &ex) {
		try {
			storage.rollback();
		} catch (...) {
		}
		LOG(("Failed to save regex filter exclusion for some reason: %1").arg(ex.what()));
	}
}

void updateRegexFilter(const RegexFilter &filter) {
	std::lock_guard lock(databaseMutex);
	try {
		storage.update_all(
			set(
				c(&RegexFilter::text) = filter.text,
				c(&RegexFilter::enabled) = filter.enabled,
				c(&RegexFilter::reversed) = filter.reversed,
				c(&RegexFilter::caseInsensitive) = filter.caseInsensitive,
				c(&RegexFilter::dialogId) = filter.dialogId
			),
			where(c(&RegexFilter::id) == filter.id)
		);
	} catch (const std::exception &ex) {
		LOG(("Failed to update regex filter for some reason: %1").arg(ex.what()));
	}
}

void deleteFilter(const std::vector<char> &id) {
	std::lock_guard lock(databaseMutex);
	try {
		storage.remove_all<RegexFilter>(
			where(column<RegexFilter>(&RegexFilter::id) == id)
		);
	} catch (const std::exception &ex) {
		LOG(("Failed to delete regex filter for some reason: %1").arg(ex.what()));
	}
}

void deleteExclusionsByFilterId(const std::vector<char> &id) {
	std::lock_guard lock(databaseMutex);
	try {
		storage.remove_all<RegexFilterGlobalExclusion>(
			where(column<RegexFilterGlobalExclusion>(&RegexFilterGlobalExclusion::filterId) == id)
		);
	} catch (const std::exception &ex) {
		LOG(("Failed to delete regex filter exclusion by filter id for some reason: %1").arg(ex.what()));
	}
}

void deleteExclusion(ID dialogId, std::vector<char> filterId) {
	std::lock_guard lock(databaseMutex);
	try {
		storage.remove_all<RegexFilterGlobalExclusion>(
			where(
				column<RegexFilterGlobalExclusion>(&RegexFilterGlobalExclusion::filterId) == filterId
				and column<RegexFilterGlobalExclusion>(&RegexFilterGlobalExclusion::dialogId) == dialogId
			)
		);
	} catch (const std::exception &ex) {
		LOG(("Failed to delete regex filter exclusion for some reason: %1").arg(ex.what()));
	}
}

void deleteAllFilters() {
	std::lock_guard lock(databaseMutex);
	try {
		storage.remove_all<RegexFilter>();
	} catch (const std::exception &ex) {
		LOG(("Failed to delete all regex filter for some reason: %1").arg(ex.what()));
	}
}

void deleteAllExclusions() {
	std::lock_guard lock(databaseMutex);
	try {
		storage.remove_all<RegexFilterGlobalExclusion>();
	} catch (const std::exception &ex) {
		LOG(("Failed to delete all regex filter exclusions for some reason: %1").arg(ex.what()));
	}
}

bool hasFilters() {
	std::lock_guard lock(databaseMutex);
	try {
		return !storage.select(
			columns(column<RegexFilter>(&RegexFilter::id)),
			limit(1)
		).empty();
	} catch (const std::exception &ex) {
		LOG(("Failed to check if there's any filters: %1").arg(ex.what()));
		return false;
	}
}

bool hasPerDialogFilters() {
	std::lock_guard lock(databaseMutex);
	try {
		return !storage.select(
				columns(column<RegexFilter>(&RegexFilter::id)),
				where(is_not_null(column<RegexFilter>(&RegexFilter::dialogId))),
				limit(1)
			).empty()
			|| !storage.select(
				columns(column<RegexFilterGlobalExclusion>(&RegexFilterGlobalExclusion::fakeId)),
				limit(1)
			).empty();
	} catch (const std::exception &ex) {
		LOG(("Failed to check if there's any filters: %1").arg(ex.what()));
		return false;
	}
}

} // namespace AyuDatabase

// Shade: queries for the messages log, they use the storage above.
#include "shade/shade_messages_log_db.ipp"

void Shade::Privacy::Purge() {
	if (!Get(Flag::Retention)) return;
	AyuDatabase::WriteQueue().async([] {
		if (!Get(Flag::Retention)) return;
		const auto cutoff = QDateTime::currentSecsSinceEpoch() - qint64(Days()) * 86400;
		std::lock_guard lock(databaseMutex);
		sqlite3 *db = nullptr;
		if (sqlite3_open_v2(storage.filename().c_str(), &db, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK
			&& Unlock(db)) {
			sqlite3_busy_timeout(db, 2000);
			const auto sql = QByteArray("BEGIN IMMEDIATE;")
				+ "DELETE FROM DeletedMessage WHERE entityCreateDate>0 AND entityCreateDate<" + QByteArray::number(cutoff)
				+ ";DELETE FROM EditedMessage WHERE entityCreateDate>0 AND entityCreateDate<" + QByteArray::number(cutoff) + ";COMMIT;";
			if (sqlite3_exec(db, sql.constData(), nullptr, nullptr, nullptr) != SQLITE_OK) {
				LOG(("Shade: journal retention deferred"));
			}
		}
		sqlite3_close(db);
	});
}
