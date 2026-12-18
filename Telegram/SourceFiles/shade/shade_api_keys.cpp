/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "shade/shade_api_keys.h"

#include "config.h"
#include "settings.h"
#include "core/application.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtGui/QIntValidator>
#include <QtWidgets/QDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincrypt.h>
#include <dwmapi.h>
#pragma comment(lib, "crypt32.lib")
#endif // Q_OS_WIN

namespace Shade {
namespace {

// Written instead of the keys when Telegram did not accept them.
constexpr auto kRejected = "rejected";

constexpr auto kStyle = R"(
QDialog { background: #17212b; }
QLabel { color: #f5f5f5; font-size: 10pt; }
QLabel#title { font-size: 15pt; font-weight: 600; }
QLabel#about { color: #8a9aab; }
QLabel#error { color: #ef5b5b; }
QLineEdit {
	background: #242f3d;
	color: #f5f5f5;
	border: 1px solid #2b3a4a;
	border-radius: 8px;
	padding: 9px 12px;
	font-size: 11pt;
	selection-background-color: #2f6ea5;
}
QLineEdit:focus { border-color: #5288c1; }
QPushButton {
	background: #5288c1;
	color: white;
	border: none;
	border-radius: 8px;
	padding: 10px;
	font-size: 11pt;
	font-weight: 600;
}
QPushButton:hover { background: #5f95ce; }
QPushButton:pressed { background: #4a7bb0; }
)";

[[nodiscard]] QString KeysPath() {
	return cWorkingDir() + u"tdata/shade_api"_q;
}

#ifdef Q_OS_WIN
// The keys file can be read only by the same Windows user (DPAPI).
[[nodiscard]] QByteArray Protect(const QByteArray &data, bool encrypt) {
	auto in = DATA_BLOB{
		DWORD(data.size()),
		reinterpret_cast<BYTE*>(const_cast<char*>(data.data())),
	};
	auto out = DATA_BLOB();
	const auto ok = encrypt
		? CryptProtectData(
			&in,
			L"Shade",
			nullptr,
			nullptr,
			nullptr,
			CRYPTPROTECT_UI_FORBIDDEN,
			&out)
		: CryptUnprotectData(
			&in,
			nullptr,
			nullptr,
			nullptr,
			nullptr,
			CRYPTPROTECT_UI_FORBIDDEN,
			&out);
	if (!ok) {
		return QByteArray();
	}
	auto result = QByteArray(
		reinterpret_cast<const char*>(out.pbData),
		int(out.cbData));
	LocalFree(out.pbData);
	return result;
}

void UseDarkTitleBar(QWidget *window) {
	auto dark = BOOL(TRUE);
	DwmSetWindowAttribute(
		reinterpret_cast<HWND>(window->winId()),
		DWMWA_USE_IMMERSIVE_DARK_MODE,
		&dark,
		sizeof(dark));
}
#else // Q_OS_WIN
[[nodiscard]] QByteArray Protect(const QByteArray &data, bool) {
	return data;
}

void UseDarkTitleBar(QWidget *window) {
}
#endif // Q_OS_WIN

[[nodiscard]] bool Apply(const QString &id, const QString &hash) {
	static const auto kHash = QRegularExpression(u"^[0-9a-f]{32}$"_q);
	const auto value = id.trimmed().toInt();
	const auto normalized = hash.trimmed().toLower();
	if (value <= 0 || !kHash.match(normalized).hasMatch()) {
		return false;
	}
	ApiId = value;
	ApiHash = normalized;
	return true;
}

// Returns true when the saved keys were loaded, sets rejected when
// Telegram refused the previous ones.
[[nodiscard]] bool Load(bool &rejected) {
	auto file = QFile(KeysPath());
	if (!file.open(QIODevice::ReadOnly)) {
		return false;
	}
	const auto data = file.readAll();
	if (data == kRejected) {
		rejected = true;
		return false;
	}
	const auto parts = QString::fromUtf8(Protect(data, false)).split(':');
	return (parts.size() == 2) && Apply(parts[0], parts[1]);
}

void Write(const QByteArray &data) {
	QDir().mkpath(cWorkingDir() + u"tdata"_q);
	auto file = QSaveFile(KeysPath());
	if (!data.isEmpty() && file.open(QIODevice::WriteOnly)) {
		file.write(data);
		file.commit();
	}
}

void Save() {
	Write(Protect(
		(QString::number(ApiId) + ':' + ApiHash).toUtf8(),
		true));
}

[[nodiscard]] bool Ask(bool rejected) {
	auto dialog = QDialog();
	dialog.setWindowTitle(u"Shade"_q);
	dialog.setWindowFlag(Qt::WindowContextHelpButtonHint, false);
	dialog.setStyleSheet(QString::fromUtf8(kStyle));
	dialog.setFixedWidth(440);
	UseDarkTitleBar(&dialog);

	const auto layout = new QVBoxLayout(&dialog);
	layout->setContentsMargins(32, 28, 32, 28);
	layout->setSpacing(12);

	const auto title = new QLabel(u"Добро пожаловать в Shade"_q);
	title->setObjectName(u"title"_q);
	// Rich text links ignore the style sheet, so the color goes inline.
	const auto about = new QLabel(u"Shade подключается к Telegram с вашими "
		"собственными ключами. Получите их один раз на "
		"<a style=\"color: #5eb5f7; text-decoration: none\" "
		"href=\"https://my.telegram.org/apps\">my.telegram.org</a> "
		"→ API development tools. Ключи хранятся зашифрованными "
		"и доступны только вашей учётной записи Windows."_q);
	about->setObjectName(u"about"_q);
	about->setWordWrap(true);
	about->setTextFormat(Qt::RichText);
	about->setOpenExternalLinks(true);

	const auto id = new QLineEdit();
	id->setPlaceholderText(u"api_id"_q);
	id->setValidator(
		new QIntValidator(1, std::numeric_limits<int>::max(), id));
	const auto hash = new QLineEdit();
	hash->setPlaceholderText(u"api_hash"_q);
	hash->setMaxLength(32);
	const auto error = new QLabel(rejected
		? u"Telegram не принял прошлые ключи. Проверьте api_id "
			"и api_hash на my.telegram.org."_q
		: QString());
	error->setObjectName(u"error"_q);
	error->setWordWrap(true);
	error->setVisible(rejected);
	const auto submit = new QPushButton(u"Продолжить"_q);
	submit->setDefault(true);

	layout->addWidget(title);
	layout->addWidget(about);
	layout->addSpacing(6);
	layout->addWidget(id);
	layout->addWidget(hash);
	layout->addWidget(error);
	layout->addSpacing(6);
	layout->addWidget(submit);

	QObject::connect(submit, &QPushButton::clicked, &dialog, [&] {
		if (Apply(id->text(), hash->text())) {
			dialog.accept();
		} else {
			error->setText(u"api_id — это число, api_hash — "
				"32 символа (0–9, a–f)."_q);
			error->show();
		}
	});
	return (dialog.exec() == QDialog::Accepted);
}

} // namespace

bool EnsureApiKeys() {
	auto rejected = false;
	if (Load(rejected)) {
		return true;
	} else if (!Ask(rejected)) {
		return false;
	}
	Save();
	return true;
}

bool HandleApiKeysError(const QString &type) {
	if (type != u"API_ID_INVALID"_q && type != u"API_ID_PUBLISHED_FLOOD"_q) {
		return false;
	}
	Write(kRejected);
	Core::Restart();
	return true;
}

} // namespace Shade
