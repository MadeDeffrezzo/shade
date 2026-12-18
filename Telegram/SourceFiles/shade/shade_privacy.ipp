#include "shade/shade_privacy.h"
#include <QtCore/QSettings>
#include <QtCore/QTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QDateTime>
#include <QtCore/QSaveFile>
#include <QtGui/QClipboard>
#include <QtWidgets/QApplication>
#include <QtWidgets/QInputDialog>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMessageBox>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#ifdef Q_OS_WIN
#include <windows.h>
#include <wincrypt.h>
#pragma comment(lib, "crypt32.lib")
#endif

extern "C" int sqlite3_key(sqlite3*, const void*, int);
extern "C" int sqlite3_rekey(sqlite3*, const void*, int);
namespace Shade::Privacy {
namespace {
QSettings Config() {
	return QSettings(QStringLiteral("./tdata/shade-privacy.ini"), QSettings::IniFormat);
}
QString Name(Flag flag) {
	static const char *names[] = { "encrypt", "pin", "clipboard", "retention", "proxy", "export" };
	return QString::fromLatin1(names[int(flag)]);
}
QByteArray Key;
std::atomic<int> Strict{-1};
QByteArray Protect(QByteArray bytes, bool seal) {
#ifdef Q_OS_WIN
	DATA_BLOB in{ DWORD(bytes.size()), reinterpret_cast<BYTE*>(bytes.data()) }, out{};
	if (seal ? CryptProtectData(&in, L"Shade", nullptr, nullptr, nullptr,
			CRYPTPROTECT_UI_FORBIDDEN, &out)
		: CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr,
			CRYPTPROTECT_UI_FORBIDDEN, &out)) {
		auto result = QByteArray(reinterpret_cast<char*>(out.pbData), out.cbData);
		SecureZeroMemory(out.pbData, out.cbData);
		LocalFree(out.pbData);
		return result;
	}
#endif
	return {};
}
QByteArray Prompt(bool pin, bool repeat) {
	auto title = pin ? QStringLiteral("PIN журнала") : QStringLiteral("Пароль экспорта");
	auto value = QInputDialog::getText(QApplication::activeWindow(), title,
		pin ? QStringLiteral("Введите PIN из 6–12 цифр")
			: QStringLiteral("Введите пароль от 12 символов"), QLineEdit::Password);
	if (value.isEmpty()) return {};
	if (pin ? (value.size() < 6 || value.size() > 12
			|| std::any_of(value.cbegin(), value.cend(), [](QChar c) {
				return c.unicode() < 48 || c.unicode() > 57;
			})) : value.size() < 12) {
		QMessageBox::warning(nullptr, title, QStringLiteral("Неверная длина или формат."));
		return {};
	}
	if (repeat && value != QInputDialog::getText(QApplication::activeWindow(),
			title, QStringLiteral("Повторите ввод"), QLineEdit::Password)) {
		QMessageBox::warning(nullptr, title, QStringLiteral("Значения не совпадают."));
		return {};
	}
	return value.toUtf8();
}
QByteArray Random(int n) {
	auto b = QByteArray(n, 0);
	return RAND_bytes(reinterpret_cast<unsigned char*>(b.data()), n) == 1 ? b : QByteArray();
}
QByteArray Hash(QByteArray pass, const QByteArray &salt) {
	auto h = QByteArray(32, 0);
	const auto ok = PKCS5_PBKDF2_HMAC(pass.constData(), int(pass.size()),
		reinterpret_cast<const unsigned char*>(salt.constData()), int(salt.size()),
		600000, EVP_sha256(), int(h.size()), reinterpret_cast<unsigned char*>(h.data()));
	OPENSSL_cleanse(pass.data(), pass.size());
	return ok == 1 ? h : QByteArray();
}
} // namespace
bool Get(Flag flag) {
	if (flag == Flag::Proxy && Strict.load() >= 0) return Strict.load() != 0;
	auto c = Config();
	const auto result = flag == Flag::Pin ? c.contains(Name(flag))
		: c.value(Name(flag), false).toBool();
	if (flag == Flag::Proxy) {
		auto expected = -1;
		Strict.compare_exchange_strong(expected, int(result));
		return Strict.load() != 0;
	}
	return result;
}
int Days() {
	const auto n = Config().value(QStringLiteral("days"), 30).toInt();
	return (n == 7 || n == 90) ? n : 30;
}
void SetDays(int days) {
	Config().setValue(QStringLiteral("days"), days);
}
bool Authorize() {
	auto c = Config();
	if (!c.contains(Name(Flag::Pin))) return c.status() == QSettings::NoError;
	static auto busy = false;
	if (busy) return false;
	const auto now = QDateTime::currentSecsSinceEpoch();
	if (c.value(QStringLiteral("retry")).toLongLong() > now) {
		QMessageBox::warning(nullptr, QStringLiteral("Shade"), QStringLiteral("Слишком много попыток. Повторите через минуту."));
		return false;
	}
	busy = true;
	auto pin = Prompt(true, false);
	busy = false;
	if (pin.isEmpty()) return false;
	const auto expected = Protect(c.value(Name(Flag::Pin)).toByteArray(), false);
	const auto actual = Hash(std::move(pin), expected.left(16));
	if (expected.size() != 48 || actual.size() != 32
		|| CRYPTO_memcmp(expected.constData() + 16, actual.constData(), 32)) {
		const auto n = c.value(QStringLiteral("attempts")).toInt()+1;
		if (n >= 5) c.setValue(QStringLiteral("retry"), QDateTime::currentSecsSinceEpoch()+60);
		c.setValue(QStringLiteral("attempts"), n);
		QMessageBox::warning(nullptr, QStringLiteral("Shade"), QStringLiteral("Не удалось подтвердить PIN."));
		return false;
	}
	c.remove(QStringLiteral("attempts"));
	c.remove(QStringLiteral("retry"));
	return true;
}
QByteArray Password() {
	return Prompt(false, true);
}
bool Set(Flag flag, bool enabled) {
	auto c = Config();
	if (flag != Flag::Clipboard && flag != Flag::Proxy && !Authorize()) return false;
	if (flag == Flag::Pin) {
		if (enabled) {
			auto pass = Prompt(true, true);
			auto salt = Random(16);
			if (pass.isEmpty() || salt.size() != 16) return false;
			const auto hash = Hash(std::move(pass), salt);
			if (hash.size() != 32) return false;
			const auto sealed = Protect(salt + hash, true);
			if (sealed.isEmpty()) return false;
			c.setValue(Name(flag), sealed);
		} else {
			c.remove(Name(flag));
		}
	} else {
		if (flag == Flag::Encrypt && enabled && !c.contains(QStringLiteral("key"))) {
			auto key = Random(32);
			if (key.size() != 32) return false;
			auto sealed = Protect(key, true);
			if (sealed.isEmpty() || Protect(sealed, false) != key) return false;
			c.setValue(QStringLiteral("key"), sealed);
		}
		if (flag == Flag::Encrypt) c.setValue(QStringLiteral("decrypt"), !enabled);
		c.setValue(Name(flag), enabled);
	}
	c.sync();
	if (c.status() != QSettings::NoError) return false;
	if (flag == Flag::Proxy) Strict.store(int(enabled));
	return true;
}
bool Encrypted() { return !Key.isEmpty(); }
bool Unlock(sqlite3 *db) {
	return Key.isEmpty() || sqlite3_key(db, Key.constData(), int(Key.size())) == SQLITE_OK;
}
bool Prepare(const char *path) {
	auto c = Config();
	auto f = QFile(QString::fromUtf8(path));
	const auto hasData = f.exists() && f.size() > 0;
	if (hasData && !f.open(QIODevice::ReadOnly)) return false;
	const auto encrypted = hasData && f.read(16) != QByteArray("SQLite format 3\0", 16);
	f.close();
	const auto want = Get(Flag::Encrypt);
	if (c.status() != QSettings::NoError) return false;
	if (!encrypted && !want) return true;
	const auto key = Protect(c.value(QStringLiteral("key")).toByteArray(), false);
	if (key.size() != 32 || (encrypted && !want && !c.value(QStringLiteral("decrypt")).toBool())) return false;
	sqlite3 *db = nullptr;
	const auto code = sqlite3_open(path, &db);
	const auto close = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>(db, sqlite3_close);
	if (code != SQLITE_OK) return false;
	const auto valid = [&] {
		sqlite3_stmt *stmt = nullptr;
		const auto ok = sqlite3_prepare_v2(db, "PRAGMA quick_check(1)", -1, &stmt, nullptr) == SQLITE_OK
			&& sqlite3_step(stmt) == SQLITE_ROW && QByteArray(reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0))) == "ok";
		sqlite3_finalize(stmt);
		return ok;
	};
	if (encrypted && sqlite3_key(db, key.constData(), int(key.size())) != SQLITE_OK) return false;
	if (want && !hasData) {
		if (sqlite3_key(db, key.constData(), int(key.size())) != SQLITE_OK) return false;
	} else if (encrypted != want) {
		if (!valid() || sqlite3_exec(db, "PRAGMA journal_mode=DELETE;PRAGMA synchronous=FULL;", nullptr, nullptr, nullptr) != SQLITE_OK
			|| sqlite3_rekey(db, want ? key.constData() : nullptr, want ? int(key.size()) : 0) != SQLITE_OK
			|| !valid()) return false;
	} else if (sqlite3_exec(db, "SELECT count(*) FROM sqlite_master", nullptr, nullptr, nullptr) != SQLITE_OK) return false;
	Key = want ? key : QByteArray();
	c.remove(QStringLiteral("decrypt"));
	return true;
}
void Start() {
#ifdef Q_OS_WIN
	const auto clip = QApplication::clipboard();
	const auto clearTimer = new QTimer(clip);
	clearTimer->setSingleShot(true);
	const auto sequence = std::make_shared<DWORD>(0);
	QObject::connect(clearTimer, &QTimer::timeout, clip, [=] {
		if (Get(Flag::Clipboard) && GetClipboardSequenceNumber() == *sequence) {
			clip->clear();
		}
	});
	QObject::connect(clip, &QClipboard::dataChanged, clearTimer, [=] {
		clearTimer->stop();
		if (!Get(Flag::Clipboard)) return;
		DWORD pid = 0;
		GetWindowThreadProcessId(GetClipboardOwner(), &pid);
		*sequence = GetClipboardSequenceNumber();
		if (*sequence && pid == GetCurrentProcessId()) {
			clearTimer->start(60000);
		}
	});
#endif
	auto timer = new QTimer(qApp);
	QObject::connect(timer, &QTimer::timeout, timer, [] { Purge(); });
	timer->start(3600000);
	QTimer::singleShot(15000, timer, [] { Purge(); });
}
} // namespace Shade::Privacy
