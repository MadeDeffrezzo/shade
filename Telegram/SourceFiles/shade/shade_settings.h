/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <array>

class PeerData;
class UserData;

namespace Shade {

// Local only. The session id distinguishes production and test accounts.
[[nodiscard]] bool IncomingCallsEnabled(uint64 account);
void SetIncomingCallsEnabled(uint64 account, bool enabled);

// Notifications about saved messages that someone deleted or edited,
// stored in tdata/shade_settings.json.
[[nodiscard]] bool NotifyDeletedEnabled();
void SetNotifyDeletedEnabled(bool enabled);

[[nodiscard]] bool NotifyEditedEnabled();
void SetNotifyEditedEnabled(bool enabled);

// Deleted and edited messages are not saved in groups with more members
// than this, moderated groups delete hundreds of thousands of messages
// a day. 0 means any group. Gigagroups and supergroups with an unknown
// member count count as too large.
inline constexpr auto kDeletedGroupLimits = std::array{
	0, 200, 1000, 5000, 20000 };
[[nodiscard]] int DeletedGroupLimit();
void SetDeletedGroupLimit(int limit);
[[nodiscard]] bool TooLargeToSaveDeleted(not_null<PeerData*> peer);

// Users whose private chat notifies even when it is muted, separately
// for each account of user->session().
[[nodiscard]] bool AlwaysNotifyEnabled(not_null<UserData*> user);
[[nodiscard]] rpl::producer<bool> AlwaysNotifyValue(
	not_null<UserData*> user);
void SetAlwaysNotifyEnabled(not_null<UserData*> user, bool enabled);

// Users whose private chat is highlighted in the chats list while the last
// message there is theirs, so they wait for a reply. Also per account.
[[nodiscard]] bool HighlightAwaitingEnabled(not_null<UserData*> user);
[[nodiscard]] rpl::producer<bool> HighlightAwaitingValue(
	not_null<UserData*> user);
void SetHighlightAwaitingEnabled(not_null<UserData*> user, bool enabled);

// Chats pinned only in Shade, over the Telegram pins limit. Per account.
[[nodiscard]] bool LocalPinEnabled(not_null<PeerData*> peer);
void SetLocalPinEnabled(not_null<PeerData*> peer, bool enabled);

} // namespace Shade
