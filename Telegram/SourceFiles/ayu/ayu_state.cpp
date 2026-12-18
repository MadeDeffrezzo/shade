// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ayu_state.h"

#include "ayu/ayu_settings.h"
#include "main/main_session.h"
#include <map>

namespace AyuState {
namespace {

std::map<std::pair<uint64, PeerId>, std::unordered_set<MsgId>> hiddenMessages;
Main::Session *disableGhostModeOnStoryCloseSession = nullptr;

} // namespace

void hide(not_null<HistoryItem*> item) {
	const auto history = item->history();
	hiddenMessages[{ history->session().uniqueId(), history->peer->id }].insert(item->id);
}

bool isHidden(not_null<HistoryItem*> item) {
	const auto history = item->history();
	const auto it = hiddenMessages.find({ history->session().uniqueId(), history->peer->id });
	return it != hiddenMessages.end() && it->second.contains(item->id);
}

void setDisableGhostModeOnStoryClose(Main::Session *session) {
	disableGhostModeOnStoryCloseSession = session;
}

void disableGhostModeOnStoryClose(Main::Session *session) {
	if (disableGhostModeOnStoryCloseSession != session) {
		return;
	}
	disableGhostModeOnStoryCloseSession = nullptr;
	if (session) {
		AyuSettings::ghost(session).setGhostModeEnabled(false);
	}
}

} // namespace AyuState
