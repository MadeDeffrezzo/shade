/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ayu/data/entities.h"
#include <atomic>
#include <memory>

// Reads the deleted and edited messages AyuGram saves in tdata/ayudata.db.
// Implemented in shade_messages_log_db.ipp, which is compiled as a part of
// ayu/data/ayu_database.cpp, where the database storage is defined.
namespace Shade::LogDb {

struct Entry {
	ID fakeId = 0;
	ID dialogId = 0;
	ID topicId = 0;
	ID fromId = 0;
	int messageId = 0;
	int date = 0; // When the message was sent.
	int eventDate = 0; // When it was deleted or edited.
	std::string text; // Deleted text, or the text before the edit.
	std::string newer; // Edits only: the next revision, if it is saved.
	bool newerKnown = false;
};

struct Search;
std::shared_ptr<Search> NewSearch();

struct Query {
	ID userId = 0;
	ID dialogId = 0; // All chats when 0.
	ID beforeFakeId = 0; // From the newest when 0.
	ID authorId = 0;
	int sinceDate = 0;
	int beforeDate = 0; // Any date when 0.
	std::string search;
	int limit = 50;
	std::shared_ptr<std::atomic_bool> cancelled;
	std::shared_ptr<Search> words;
};

// Indexing is explicit: a large database can require extra disk space.
enum class Task { Check, Stats, Backup, Json, Html, Optimize };
void Run(Task task, ID account, QString path, Fn<void(QString)> done, QByteArray password = {});
void BuildIndexes(Fn<void(bool)> done);

// Newest first.
[[nodiscard]] std::vector<Entry> Deleted(const Query &query);
[[nodiscard]] std::vector<Entry> Edited(const Query &query);

} // namespace Shade::LogDb
