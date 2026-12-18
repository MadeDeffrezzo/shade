// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ayu_worker.h"

#include "ayu/data/entities.h"
#include "ayu/ayu_settings.h"
#include "base/flat_map.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_user.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "apiwrap.h"

namespace AyuWorker {
namespace {

constexpr auto kInterval = crl::time(3000);

std::unordered_map<ID, bool> state;

void RunOnce();

base::Timer &WorkerTimer() {
	static auto timer = base::Timer([] {
		RunOnce();
	});
	return timer;
}

// Shade: the timer is cancelled while no account needs it, so restart it
// when "send offline packet after online" gets enabled for an account.
base::flat_map<
	not_null<Main::Session*>,
	GhostModeAccountSettings*> WatchedGhostSettings;

void WatchGhostSettings(
		not_null<Main::Session*> session,
		GhostModeAccountSettings &ghost) {
	const auto i = WatchedGhostSettings.find(session);
	if (i != end(WatchedGhostSettings) && i->second == &ghost) {
		return;
	}
	const auto firstTime = (i == end(WatchedGhostSettings));
	WatchedGhostSettings[session] = &ghost;
	if (firstTime) {
		session->lifetime().add([=] {
			WatchedGhostSettings.remove(session);
		});
	}
	ghost.sendOfflinePacketAfterOnlineChanges(
	) | rpl::on_next([](bool enabled) {
		if (enabled && !WorkerTimer().isActive()) {
			WorkerTimer().callEach(kInterval);
		}
	}, session->lifetime());
}

void LateInit() {
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			const auto id = session->userId().bare;
			state[id] = true;
		}
	}
}

void RunOnce() {
	if (!Core::IsAppLaunched()
		|| !Core::App().domain().started()
		|| Core::Quitting()) {
		return;
	}

	if (state.empty()) {
		LateInit();
	}

	const auto t = base::unixtime::now();

	// Shade: no wakeups every 3 seconds while no account needs them,
	// markAsOnline() starts the timer again.
	auto needed = false;

	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (account) {
			if (const auto session = account->maybeSession()) {
				const auto id = session->userId().bare;
				if (!state.contains(id)) {
					state[id] = true;
				}

				auto &ghost = AyuSettings::ghost(session);
				WatchGhostSettings(session, ghost);
				if (!ghost.sendOfflinePacketAfterOnline()) {
					continue;
				}
				needed = true;

				if (state[id] || session->user()->lastseen().isOnline(t)) {
					session->api().request(MTPaccount_UpdateStatus(
						MTP_bool(true)
					)).send();
					state[id] = false;

					DEBUG_LOG(("[AyuGram] Sent offline for account with id %1").arg(id));
				}
			}
		}
	}
	if (!needed) {
		WorkerTimer().cancel();
	}
}

} // namespace

void markAsOnline(not_null<Main::Session*> session) {
	state[session->userId().bare] = true;
	WorkerTimer().cancel();
	WorkerTimer().callEach(kInterval);
}

void initialize() {
	WorkerTimer().callEach(kInterval);
}

} // namespace AyuWorker
