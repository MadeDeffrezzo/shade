#pragma once
#include <QtCore/QString>
#include <QtCore/QByteArray>
struct sqlite3;
namespace Shade::Privacy {
enum class Flag { Encrypt, Pin, Clipboard, Retention, Proxy, Export };
bool Get(Flag flag);
bool Set(Flag flag, bool enabled);
int Days();
void SetDays(int days);
bool Authorize();
QByteArray Password();
bool Unlock(sqlite3 *db);
bool Prepare(const char *path);
bool Encrypted();
void Start();
void Purge();
QString Unpack(const QString &source, const QString &dest, QByteArray password);
}
