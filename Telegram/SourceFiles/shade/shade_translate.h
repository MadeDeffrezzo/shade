/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class HistoryItem;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Shade {

// Adds "Translate" to the context menu of monospace text in a message,
// so it can be translated without selecting it first.
void AddMonospaceTranslateAction(
	not_null<Ui::PopupMenu*> menu,
	const ClickHandlerPtr &link,
	HistoryItem *item,
	not_null<Window::SessionController*> controller,
	bool hasCopyRestriction);

} // namespace Shade
