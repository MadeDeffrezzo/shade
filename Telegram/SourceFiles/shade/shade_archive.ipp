// Password-protected exports. Text is streamed into an encrypted SQLite3MC
// database. A plaintext snapshot uses bounded chunks from one read transaction.
extern "C" int shade_snapshot_chunk(sqlite3*, sqlite3_int64, unsigned char*, int, int*);
extern "C" int sqlite3mc_config_cipher(sqlite3*, const char*, const char*, int);
namespace Shade::Privacy {
bool ArchiveKey(sqlite3 *db, const QByteArray &password) {
	if (password.isEmpty() || sqlite3mc_config_cipher(db, "chacha20", "kdf_iter", 600000) != 600000) return false;
	const auto phrase = QByteArray("Shade-export-v1:") + password;
	return sqlite3_key(db, phrase.constData(), int(phrase.size())) == SQLITE_OK;
}
class Archive {
public:
	~Archive() { close(); }
	bool open(const QString &path, const QByteArray &password) {
		_temp.setFileTemplate(path + QStringLiteral(".XXXXXX"));
		if (!_temp.open()) return false;
		_temp.close();
		return sqlite3_open_v2(_temp.fileName().toUtf8().constData(), &_db,
				SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK
			&& !password.isEmpty()
			&& ArchiveKey(_db, password);
	}
	sqlite3 *db() { return _db; }
	bool begin() {
		return sqlite3_exec(_db, "BEGIN;CREATE TABLE ShadeExport(data BLOB NOT NULL);",
				nullptr, nullptr, nullptr) == SQLITE_OK
			&& sqlite3_prepare_v2(_db, "INSERT INTO ShadeExport VALUES(?)", -1, &_insert, nullptr) == SQLITE_OK;
	}
	bool write(const QByteArray &data) {
		if (!_ok) return false;
		return _ok = sqlite3_bind_blob(_insert, 1, data.constData(), int(data.size()), SQLITE_TRANSIENT) == SQLITE_OK
			&& sqlite3_step(_insert) == SQLITE_DONE && sqlite3_reset(_insert) == SQLITE_OK;
	}
	bool writeSnapshot(sqlite3 *source) {
		if (!begin() || sqlite3_exec(source, "BEGIN", nullptr, nullptr, nullptr) != SQLITE_OK) {
			return false;
		}
		const auto endRead = gsl::finally([&] {
			sqlite3_exec(source, "ROLLBACK", nullptr, nullptr, nullptr);
		});
		if (sqlite3_exec(source, "PRAGMA main.page_count", nullptr, nullptr, nullptr) != SQLITE_OK) {
			return false;
		}
		auto chunk = QByteArray(1024 * 1024, Qt::Uninitialized);
		auto offset = sqlite3_int64(0);
		while (true) {
			auto size = 0;
			const auto code = shade_snapshot_chunk(source, offset,
				reinterpret_cast<unsigned char*>(chunk.data()), int(chunk.size()), &size);
			if ((code != SQLITE_OK && code != SQLITE_DONE) || size <= 0
					|| !write(QByteArray::fromRawData(chunk.constData(), size))) {
				return false;
			}
			if (code == SQLITE_DONE) return true;
			offset += size;
		}
	}
	bool finish(const QString &path) {
		if (!_ok || (_insert && sqlite3_exec(_db, "COMMIT", nullptr, nullptr, nullptr) != SQLITE_OK)) return false;
		close();
		if (!_temp.rename(path)) return false;
		_temp.setAutoRemove(false);
		return true;
	}
private:
	void close() {
		sqlite3_finalize(_insert);
		_insert = nullptr;
		sqlite3_close(_db);
		_db = nullptr;
	}
	QTemporaryFile _temp;
	sqlite3 *_db = nullptr;
	sqlite3_stmt *_insert = nullptr;
	bool _ok = true;
};

QString Unpack(const QString &source, const QString &dest, QByteArray password) {
	const auto failed = QStringLiteral("Неверный пароль, повреждённый архив или ошибка записи.");
	const auto success = QStringLiteral("Расшифрованная копия сохранена.");
	sqlite3 *db = nullptr;
	const auto opened = sqlite3_open_v2(source.toUtf8().constData(), &db, SQLITE_OPEN_READONLY, nullptr);
	const auto handle = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>(db, sqlite3_close);
	if (opened != SQLITE_OK || password.isEmpty() || QFileInfo::exists(dest)
		|| !ArchiveKey(db, password)
		|| sqlite3_exec(db, "PRAGMA trusted_schema=OFF;SELECT count(*) FROM sqlite_master", nullptr, nullptr, nullptr) != SQLITE_OK) return failed;
	sqlite3_stmt *stmt = nullptr;
	if (sqlite3_prepare_v2(db, "SELECT data FROM ShadeExport ORDER BY rowid", -1, &stmt, nullptr) != SQLITE_OK) {
		// Native encrypted copy of a protected local database.
		if (sqlite3_exec(db, "SELECT fakeId FROM DeletedMessage LIMIT 1", nullptr, nullptr, nullptr) != SQLITE_OK) return failed;
		Archive copy;
		if (!copy.open(dest, password)) return failed;
		auto backup = sqlite3_backup_init(copy.db(), "main", db, "main");
		if (!backup) return failed;
		const auto ok = sqlite3_backup_step(backup, -1) == SQLITE_DONE;
		if (sqlite3_backup_finish(backup) != SQLITE_OK || !ok
			|| sqlite3_exec(copy.db(), "PRAGMA journal_mode=DELETE;", nullptr, nullptr, nullptr) != SQLITE_OK
			|| sqlite3_rekey(copy.db(), nullptr, 0) != SQLITE_OK) return failed;
		return copy.finish(dest) ? success : failed;
	}
	const auto cleanup = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>(stmt, sqlite3_finalize);
	QSaveFile out(dest);
	if (!out.open(QIODevice::WriteOnly)) return failed;
	int result = 0;
	while ((result = sqlite3_step(stmt)) == SQLITE_ROW) {
		const auto data = static_cast<const char*>(sqlite3_column_blob(stmt, 0));
		const auto size = sqlite3_column_bytes(stmt, 0);
		if (!data || out.write(data, size) != size) return failed;
	}
	return (result == SQLITE_DONE && !QFileInfo::exists(dest) && out.commit()) ? success : failed;
}
} // namespace Shade::Privacy
