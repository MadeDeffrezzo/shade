/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
// Included at the end of ayu/data/ayu_database.cpp: uses its storage
// filename. Searches own separate read-only connections.
#include "shade/shade_messages_log_db.h"
#include <QtCore/QSaveFile>
#include <QtCore/QTemporaryFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QDateTime>

#include "shade/shade_archive.ipp"

namespace Shade::LogDb {

struct Search {
	std::mutex mutex;
	sqlite3 *db = nullptr;
	std::array<ID, 2> last = {};
	~Search() {
		if (db) {
			crl::async([connection = db] { sqlite3_close(connection); });
		}
	}
};

std::shared_ptr<Search> NewSearch() {
	return std::make_shared<Search>();
}

namespace {

bool IndexWords(Search &search, ID user, bool edited) {
	auto &last = search.last[edited ? 1 : 0];
	const auto table = std::string(edited ? "EditedMessage" : "DeletedMessage");
	const auto index = std::string(edited ? "edit_words" : "delete_words");
	const auto create = "CREATE VIRTUAL TABLE IF NOT EXISTS temp." + index
		+ " USING fts5(text,content='',tokenize='unicode61')";
	if (sqlite3_exec(search.db, create.c_str(), nullptr, nullptr, nullptr) != SQLITE_OK) {
		return false;
	}
	const auto maximum = "SELECT max(fakeId) FROM " + table;
	sqlite3_stmt *stmt = nullptr;
	if (sqlite3_prepare_v2(search.db, maximum.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
		return false;
	}
	const auto ok = sqlite3_step(stmt) == SQLITE_ROW;
	const auto next = ok ? sqlite3_column_int64(stmt, 0) : 0;
	sqlite3_finalize(stmt);
	if (!ok || next <= last) {
		return ok;
	}
	const auto add = "INSERT INTO temp." + index
		+ "(rowid,text) SELECT fakeId,text FROM " + table
		+ " WHERE fakeId>" + std::to_string(last) + " AND fakeId<=" + std::to_string(next)
		+ " AND userId=" + std::to_string(user);
	if (sqlite3_exec(search.db, add.c_str(), nullptr, nullptr, nullptr) != SQLITE_OK) {
		return false;
	}
	last = next;
	return true;
}


[[nodiscard]] std::string LikePattern(const std::string &search) {
	auto escaped = std::string();
	escaped.reserve(search.size());
	for (const auto c : search) {
		if (c == '%' || c == '_' || c == '\\') {
			escaped += '\\';
		}
		escaped += c;
	}
	return '%' + escaped + '%';
}

std::string ReadText(sqlite3_stmt *stmt, int index) {
	const auto data = sqlite3_column_text(stmt, index);
	return data ? std::string(reinterpret_cast<const char*>(data),
		sqlite3_column_bytes(stmt, index)) : std::string();
}

std::vector<Entry> Read(const Query &q, bool edited) {
	if (q.cancelled && q.cancelled->load()) {
		return {};
	}
	auto lock = std::unique_lock<std::mutex>();
	if (q.words) {
		lock = std::unique_lock<std::mutex>(q.words->mutex);
		if (q.cancelled && q.cancelled->load()) {
			return {};
		}
	}
	auto db = q.words ? q.words->db : nullptr;
	if (!db) {
		const auto opened = sqlite3_open_v2(storage.filename().c_str(), &db,
			SQLITE_OPEN_READONLY | SQLITE_OPEN_FULLMUTEX, nullptr);
		if (opened != SQLITE_OK || !Privacy::Unlock(db)) {
			sqlite3_close(db);
			return {};
		}
		if (q.words) {
			q.words->db = db;
		}
	}
	const auto release = gsl::finally([&] {
		sqlite3_progress_handler(db, 0, nullptr, nullptr);
		if (!q.words) {
			sqlite3_close(db);
		}
	});
	sqlite3_busy_timeout(db, 1000);
	if (q.cancelled) {
		sqlite3_progress_handler(db, 1000, [](void *flag) -> int {
			return static_cast<std::atomic_bool*>(flag)->load();
		}, q.cancelled.get());
	}
	const auto words = q.words && IndexWords(*q.words, q.userId, edited);
	if (q.cancelled && q.cancelled->load()) {
		return {};
	}
	// Without the account index keep the rowid walk for all chats.
	auto indexed = false;
	if (!q.dialogId && !words) {
		sqlite3_stmt *check = nullptr;
		const auto lookup = edited
			? "SELECT 1 FROM sqlite_master WHERE type='index' AND name='shade_edited_account'"
			: "SELECT 1 FROM sqlite_master WHERE type='index' AND name='shade_deleted_account'";
		if (sqlite3_prepare_v2(db, lookup, -1, &check, nullptr) == SQLITE_OK) {
			indexed = sqlite3_step(check) == SQLITE_ROW;
		}
		sqlite3_finalize(check);
	}
	auto sql = std::string(
		"SELECT m.fakeId,m.dialogId,m.topicId,m.fromId,m.messageId,"
		"m.date,m.entityCreateDate,m.text");
	// Seek the next revision by message index and rowid, outside page filters.
	if (edited) {
		sql += ",(SELECT n.text FROM EditedMessage n WHERE n.userId=m.userId"
			" AND n.dialogId=m.dialogId AND n.messageId=m.messageId"
			" AND n.fakeId>m.fakeId ORDER BY n.fakeId LIMIT 1)";
	}
	if (words) {
		// Let FTS5 walk backwards from this page and stop at LIMIT instead
		// of materializing all matches (including previous pages) for IN.
		sql += edited
			? " FROM temp.edit_words w CROSS JOIN EditedMessage m ON m.fakeId=w.rowid"
			  " WHERE edit_words MATCH ?5"
			: " FROM temp.delete_words w CROSS JOIN DeletedMessage m ON m.fakeId=w.rowid"
			  " WHERE delete_words MATCH ?5";
		sql += " AND w.rowid<?3 AND m.userId=?1";
	} else {
		sql += edited ? " FROM EditedMessage m" : " FROM DeletedMessage m";
		sql += (q.dialogId || indexed) ? " WHERE m.userId=?1" : " WHERE m.userId+0=?1";
		sql += " AND m.fakeId<?3";
		if (!q.search.empty()) {
			sql += " AND m.text LIKE ?5 ESCAPE '\\'";
		}
	}
	sql += " AND m.entityCreateDate<?4";
	if (q.dialogId) {
		sql += " AND m.dialogId=?2";
	}
	if (q.authorId) {
		sql += " AND m.fromId=?7";
	}
	if (q.sinceDate) {
		sql += " AND m.entityCreateDate>=?8";
	}
	sql += words
		? " ORDER BY w.rowid DESC LIMIT ?6"
		: " ORDER BY m.fakeId DESC LIMIT ?6";
	sqlite3_stmt *stmt = nullptr;
	const auto prepared = sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
	const auto statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>(
		stmt, sqlite3_finalize);
	const auto pattern = words
		? (u"\""_q + QString::fromStdString(q.search).replace(u"\""_q, u"\"\""_q)
			+ u"\""_q).toStdString()
		: LikePattern(q.search);
	if (prepared != SQLITE_OK
		|| sqlite3_bind_int64(stmt, 1, q.userId)
		|| (q.dialogId && sqlite3_bind_int64(stmt, 2, q.dialogId))
		|| sqlite3_bind_int64(stmt, 3, q.beforeFakeId
			? q.beforeFakeId : std::numeric_limits<ID>::max())
		|| sqlite3_bind_int(stmt, 4, q.beforeDate
			? q.beforeDate : std::numeric_limits<int>::max())
		|| (!q.search.empty() && sqlite3_bind_text(
			stmt, 5, pattern.data(), int(pattern.size()), SQLITE_TRANSIENT))
		|| sqlite3_bind_int(stmt, 6, q.limit)
		|| (q.authorId && sqlite3_bind_int64(stmt, 7, q.authorId))
		|| (q.sinceDate && sqlite3_bind_int(stmt, 8, q.sinceDate))) {
		LOG(("Shade: log prepare failed: %1").arg(sqlite3_errcode(db)));
		return {};
	}
	auto result = std::vector<Entry>();
	result.reserve(std::clamp(q.limit, 0, 100));
	auto status = 0;
	while ((status = sqlite3_step(stmt)) == SQLITE_ROW) {
		auto &entry = result.emplace_back();
		entry.fakeId = sqlite3_column_int64(stmt, 0);
		entry.dialogId = sqlite3_column_int64(stmt, 1);
		entry.topicId = sqlite3_column_int64(stmt, 2);
		entry.fromId = sqlite3_column_int64(stmt, 3);
		entry.messageId = sqlite3_column_int(stmt, 4);
		entry.date = sqlite3_column_int(stmt, 5);
		entry.eventDate = sqlite3_column_int(stmt, 6);
		entry.text = ReadText(stmt, 7);
		if (edited && sqlite3_column_type(stmt, 8) != SQLITE_NULL) {
			entry.newer = ReadText(stmt, 8);
			entry.newerKnown = true;
		}
	}
	if (status != SQLITE_DONE) {
		if (status != SQLITE_INTERRUPT) {
			LOG(("Shade: log read failed: %1").arg(status));
		}
		return {};
	}
	return result;
}

} // namespace

namespace {

QString Perform(Task task, ID account, const QString &path, const QByteArray &password = {}) {
	const auto failed = u"Операция не выполнена. Проверьте доступ и место на диске."_q;
	sqlite3 *db = nullptr;
	const auto status = sqlite3_open_v2(storage.filename().c_str(), &db,
		task == Task::Optimize ? SQLITE_OPEN_READWRITE : SQLITE_OPEN_READONLY, nullptr);
	const auto handle = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>(db, sqlite3_close);
	if (status != SQLITE_OK || !Privacy::Unlock(db)) {
		return failed;
	}
	sqlite3_busy_timeout(db, 2000);
	if (task == Task::Optimize) {
		if (sqlite3_exec(db, "PRAGMA optimize=0x10002;", nullptr, nullptr, nullptr) != SQLITE_OK) {
			return failed;
		}
		sqlite3_wal_checkpoint_v2(db, nullptr, SQLITE_CHECKPOINT_PASSIVE, nullptr, nullptr);
		return u"Обслуживание завершено"_q;
	}
	const auto protect = !password.isEmpty();
	Privacy::Archive archive;
	if (protect && !archive.open(path, password)) return failed;
	if (protect && task == Task::Backup) {
		if (Privacy::Encrypted()) {
			const auto backup = sqlite3_backup_init(archive.db(), "main", db, "main");
			if (!backup) return failed;
			const auto ok = sqlite3_backup_step(backup, -1) == SQLITE_DONE;
			if (sqlite3_backup_finish(backup) != SQLITE_OK || !ok) return failed;
		} else if (!archive.writeSnapshot(db)) {
			return failed;
		}
		return archive.finish(path) ? u"Защищённая копия создана"_q : failed;
	}
	if (task == Task::Backup && Privacy::Encrypted()) {
		return u"Включите экспорт с паролем для зашифрованной базы."_q;
	}
	if (task == Task::Backup) {
		auto tmp = QTemporaryFile(path + u".XXXXXX"_q);
		if (!tmp.open()) {
			return failed;
		}
		tmp.close();
		sqlite3 *out = nullptr;
		auto ok = sqlite3_open_v2(tmp.fileName().toUtf8().constData(), &out,
			SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK;
		if (ok) {
			const auto backup = sqlite3_backup_init(out, "main", db, "main");
			ok = backup && sqlite3_backup_step(backup, -1) == SQLITE_DONE;
			if (backup && sqlite3_backup_finish(backup) != SQLITE_OK) {
				ok = false;
			}
		}
		sqlite3_close(out);
		if (!ok || !tmp.rename(path)) {
			return failed;
		}
		tmp.setAutoRemove(false);
		return u"Резервная копия создана"_q;
	}
	const auto stats = task == Task::Stats;
	const auto check = task == Task::Check;
	const auto sql = check ? "PRAGMA integrity_check(1)"
		: stats ? "SELECT (SELECT count(*) FROM DeletedMessage WHERE userId=?1),"
			"(SELECT count(*) FROM EditedMessage WHERE userId=?1),"
			"(SELECT sum(length(CAST(text AS BLOB))) FROM DeletedMessage WHERE userId=?1),"
			"(SELECT sum(length(CAST(text AS BLOB))) FROM EditedMessage WHERE userId=?1)"
		: "SELECT dialogId,fromId,messageId,entityCreateDate,text FROM DeletedMessage WHERE userId=?1";
	sqlite3_stmt *stmt = nullptr;
	const auto prepared = sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr);
	const auto query = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>(stmt, sqlite3_finalize);
	if (prepared != SQLITE_OK || (!check && (!account || sqlite3_bind_int64(stmt, 1, account)))) {
		return failed;
	}
	if (stats || check) {
		if (sqlite3_step(stmt) != SQLITE_ROW) {
			return failed;
		}
		if (check) {
			return ReadText(stmt, 0) == "ok" ? u"База прошла проверку целостности"_q
				: u"Обнаружены ошибки базы. Сохраните копию."_q;
		}
		return u"Аккаунт · удалений %1, правок %2, текстов %3 МиБ"_q
			.arg(sqlite3_column_int64(stmt, 0)).arg(sqlite3_column_int64(stmt, 1))
			.arg((sqlite3_column_int64(stmt, 2) + sqlite3_column_int64(stmt, 3)) / 1048576., 0, 'f', 1);
	}
	const auto html = task == Task::Html;
	auto file = QSaveFile(path);
	if (QFileInfo::exists(path) || (protect ? !archive.begin() : !file.open(QIODevice::WriteOnly))) {
		return failed;
	}
	const auto write = [&](const QByteArray &data) {
		if (protect) archive.write(data);
		else file.write(data);
	};
	write(html ? "<!doctype html><meta charset=utf-8><title>Shade</title><style>body{max-width:52em;margin:auto;font:16px system-ui}article{border-bottom:1px solid #999;padding:1em}p{white-space:pre-wrap;overflow-wrap:anywhere}</style>" : "[");
	auto count = 0;
	auto result = 0;
	while ((result = sqlite3_step(stmt)) == SQLITE_ROW) {
		const auto chat = QString::number(sqlite3_column_int64(stmt, 0));
		const auto author = QString::number(sqlite3_column_int64(stmt, 1));
		const auto id = sqlite3_column_int(stmt, 2);
		const auto date = QDateTime::fromSecsSinceEpoch(sqlite3_column_int64(stmt, 3), Qt::UTC)
			.toString(Qt::ISODate);
		const auto text = QString::fromStdString(ReadText(stmt, 4));
		if (html) {
			write(u"<article><b>%1 · %2 · %3 · #%4</b><p>%5</p></article>"_q
				.arg(date, chat, author).arg(id).arg(text.toHtmlEscaped()).toUtf8());
		} else {
			if (count) {
				write(",\n");
			}
			write(QJsonDocument(QJsonObject{
				{ u"chat"_q, chat }, { u"author"_q, author }, { u"id"_q, id },
				{ u"deletedAt"_q, date }, { u"text"_q, text }
			}).toJson(QJsonDocument::Compact));
		}
		++count;
	}
	write(html ? "\n" : "]\n");
	return (result == SQLITE_DONE && !QFileInfo::exists(path) && (protect ? archive.finish(path) : file.commit()))
		? u"Экспортировано записей: %1"_q.arg(count) : failed;
}

} // namespace

void Run(Task task, ID account, QString path, Fn<void(QString)> done, QByteArray password) {
	static auto running = std::atomic_bool(false);
	if (running.exchange(true)) {
		done(u"Дождитесь окончания предыдущей операции"_q);
		return;
	}
	AyuDatabase::scheduleRead([task, account, password = std::move(password), path = std::move(path), done = std::move(done)]() mutable {
		auto result = Perform(task, account, path, password);
		running.store(false);
		crl::on_main([done = std::move(done), result = std::move(result)]() mutable {
			done(std::move(result));
		});
	});
}

void BuildIndexes(Fn<void(bool)> done) {
	static auto running = std::atomic_bool(false);
	if (running.exchange(true)) {
		done(false);
		return;
	}
	AyuDatabase::WriteQueue().async([done = std::move(done)]() mutable {
		sqlite3 *db = nullptr;
		auto ok = sqlite3_open_v2(storage.filename().c_str(), &db,
			SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK && Privacy::Unlock(db);
		if (ok) {
			sqlite3_busy_timeout(db, 2000);
			// fakeId is the INTEGER PRIMARY KEY and implicitly ends each index.
			ok = sqlite3_exec(db,
				"BEGIN IMMEDIATE;"
				"CREATE INDEX IF NOT EXISTS shade_deleted_account ON DeletedMessage(userId);"
				"CREATE INDEX IF NOT EXISTS shade_edited_account ON EditedMessage(userId);"
				"CREATE INDEX IF NOT EXISTS shade_deleted_dialog ON DeletedMessage(userId,dialogId);"
				"CREATE INDEX IF NOT EXISTS shade_edited_dialog ON EditedMessage(userId,dialogId);"
				"COMMIT;", nullptr, nullptr, nullptr) == SQLITE_OK;
			if (ok) {
				sqlite3_exec(db, "PRAGMA optimize;", nullptr, nullptr, nullptr);
				sqlite3_wal_checkpoint_v2(db, nullptr, SQLITE_CHECKPOINT_PASSIVE, nullptr, nullptr);
			}
		}
		sqlite3_close(db);
		running.store(false);
		crl::on_main([done = std::move(done), ok]() mutable { done(ok); });
	});
}

std::vector<Entry> Deleted(const Query &query) {
	return Read(query, false);
}

std::vector<Entry> Edited(const Query &query) {
	return Read(query, true);
}

} // namespace Shade::LogDb
