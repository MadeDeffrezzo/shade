/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class PeerData;

namespace Window {
class SessionController;
} // namespace Window

namespace Shade {

// Deleted and edited messages saved by AyuGram from all chats, with
// search and filters by chat and date.
void ShowMessagesLog(
	not_null<Window::SessionController*> controller,
	PeerData *peer = nullptr);

} // namespace Shade
