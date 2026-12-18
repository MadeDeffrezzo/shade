/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "shade/shade_translate.h"

#include "boxes/translate_box.h"
#include "core/click_handler_types.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_menu_icons.h"

namespace Shade {

void AddMonospaceTranslateAction(
		not_null<Ui::PopupMenu*> menu,
		const ClickHandlerPtr &link,
		HistoryItem *item,
		not_null<Window::SessionController*> controller,
		bool hasCopyRestriction) {
	if (!link
		|| !item
		|| !dynamic_cast<MonospaceClickHandler*>(link.get())) {
		return;
	}
	const auto text = TextWithEntities{ link->copyToClipboardText() };
	if (Ui::SkipTranslate(text)) {
		return;
	}
	const auto peer = item->history()->peer;
	const auto weak = base::make_weak(controller);
	menu->addAction(tr::lng_context_translate(tr::now), [=] {
		if (const auto strong = weak.get()) {
			strong->show(Box(
				Ui::TranslateBox,
				peer,
				MsgId(),
				text,
				hasCopyRestriction));
		}
	}, &st::menuIconTranslate);
}

} // namespace Shade
