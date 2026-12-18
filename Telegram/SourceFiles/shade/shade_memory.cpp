/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "shade/shade_memory.h"
#include "shade/shade_performance.h"
#include "shade/shade_metrics.h"
#include "shade/shade_messages_log_db.h"
#include <deque>
#include <QtCore/QFileInfo>
#include <QtCore/QDateTime>
#include <QtCore/QThread>

#include "ayu/ayu_settings.h"
#include "ayu/data/ayu_database.h"
#include "ayu/features/forward/ayu_forward.h"
#include "base/timer.h"
#include "base/network_reachability.h"
#include "calls/calls_instance.h"
#include "data/data_channel.h"
#include "core/application.h"
#include "data/data_session.h"
#include "data/data_histories.h"
#include "data/data_chat.h"
#include "data/data_peer.h"
#include "dialogs/dialogs_key.h"
#include "history/history.h"
#include "shade/shade_eviction.h"
#include "history/history_inner_widget.h"
#include "ui/emoji_config.h"
#include "window/window_session_controller.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_instance.h"
#include "shade/shade_settings.h"

#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QWindow>
#include <QtGui/QPixmapCache>

#ifdef Q_OS_WIN
#include <windows.h>
#include <malloc.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#endif // Q_OS_WIN

namespace Shade {
namespace {

// How often the windows are checked.
constexpr auto kCheckDelay = crl::time(30 * 1000);
QDateTime LastTrim;
int Evicted = 0;
bool Trimming = false;
struct Measurement {
	crl::time time = 0;
	int ram = 0;
	double cpu = 0;
};
std::deque<Measurement> Samples;
int BeforeTrim = 0;
int Released = 0;
int StartupMs = 0;

int WorkingMiB() {
#ifdef Q_OS_WIN
	auto pm = PROCESS_MEMORY_COUNTERS();
	if (GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof(pm))) {
		return int(pm.WorkingSetSize >> 20);
	}
#endif
	return 0;
}

// Old messages of chats that are not shown are freed, except the newest
// ones and the ones that came in the last minutes.
constexpr auto kEvictKeepNewest = 30;
constexpr auto kEvictMinAge = TimeId(10 * 60);
constexpr auto kEvictPerHistory = 5000;
constexpr auto kEvictPerSlice = 256;
constexpr auto kEvictPerPass = 20000;

// Messages keep coming while the windows are hidden, so the memory is given
// back again from time to time.
constexpr auto kTrimAgainDelay = crl::time(15 * 60 * 1000);

[[nodiscard]] rpl::event_stream<> &TrimRequestsStream() {
	static auto result = rpl::event_stream<>();
	return result;
}

[[nodiscard]] rpl::variable<bool> &InBackgroundVariable() {
	static auto result = rpl::variable<bool>(false);
	return result;
}

#ifdef Q_OS_WIN
// The structure and the class value are defined here: the SDK declares them
// only for newer target Windows versions. SetProcessInformation is looked up
// at runtime, so older systems just skip it.
struct PowerThrottlingState {
	ULONG version = 1;
	ULONG controlMask = 0;
	ULONG stateMask = 0;
};
constexpr auto kProcessPowerThrottling = 4;
constexpr auto kPowerThrottlingExecutionSpeed = ULONG(0x1);
#endif // Q_OS_WIN

// Lets Windows run the process on efficient cores at a lower clock while
// nothing is on the screen (EcoQoS).
void SetEcoMode(bool enabled) {
#ifdef Q_OS_WIN
	static auto current = false;
	if (current == enabled) {
		return;
	}
	using Method = BOOL(WINAPI*)(HANDLE, int, LPVOID, DWORD);
	static const auto method = reinterpret_cast<Method>(GetProcAddress(
		GetModuleHandleW(L"kernel32.dll"),
		"SetProcessInformation"));
	if (!method) {
		return;
	}
	auto state = PowerThrottlingState();
	state.controlMask = kPowerThrottlingExecutionSpeed;
	state.stateMask = enabled ? kPowerThrottlingExecutionSpeed : 0;
	if (method(
			GetCurrentProcess(),
			kProcessPowerThrottling,
			&state,
			sizeof(state))) {
		current = enabled;
	}
#endif // Q_OS_WIN
}

// Calls and music must not get slower when the windows are hidden.
[[nodiscard]] bool PlaysSound() {
	if (Core::App().calls().inCall() || Core::App().calls().inGroupCall()) {
		return true;
	}
	const auto player = Media::Player::instance();
	for (const auto type : { AudioMsgId::Type::Song, AudioMsgId::Type::Voice }) {
		if (Media::Player::IsActive(player->getState(type).state)) {
			return true;
		}
	}
	return false;
}

} // namespace

// Nothing is on the screen: no main window, media viewer, picture in
// picture or call window is shown.
bool AllWindowsHidden() {
	for (const auto window : QGuiApplication::topLevelWindows()) {
		if (window->isVisible()
			&& !(window->windowStates() & Qt::WindowMinimized)) {
			return false;
		}
	}
	return true;
}

rpl::producer<> TrimRequests() {
	return TrimRequestsStream().events();
}

bool InBackground() {
	return InBackgroundVariable().current();
}

rpl::producer<bool> InBackgroundValue() {
	return InBackgroundVariable().value();
}

void UpdateBackgroundState() {
	if (Core::Quitting()) {
		SetEcoMode(false);
		return;
	}
	const auto hidden = AllWindowsHidden();
	InBackgroundVariable() = hidden;
	SetEcoMode(hidden && !PlaysSound());
}

namespace {

// Free heap pages always go back to the system: this pages nothing out.
// The working set is emptied only when asked to or when the RAM is low,
// so useful data is not paged out on machines with ample free RAM.
void ReleaseToSystem(bool trimWorkingSet = false) {
	QPixmapCache::clear();
#ifdef Q_OS_WIN
	_heapmin();
	HeapCompact(GetProcessHeap(), 0);
	MEMORYSTATUSEX memory = {};
	memory.dwLength = sizeof(memory);
	if (trimWorkingSet
		|| (Enabled(Feature::PressureTrim)
			&& GlobalMemoryStatusEx(&memory)
			&& memory.dwMemoryLoad >= 90)) {
		SetProcessWorkingSetSize(GetCurrentProcess(), SIZE_T(-1), SIZE_T(-1));
	}
#endif // Q_OS_WIN
}

[[nodiscard]] bool CanEvictFrom(
		not_null<History*> history,
		const base::flat_set<not_null<History*>> &keep,
		const base::flat_set<PeerId> &playing) {
	const auto peer = history->peer;
	const auto channel = peer->asChannel();
	const auto deletedNotSaved = Shade::TooLargeToSaveDeleted(peer)
		|| !AyuSettings::getInstance().saveDeletedMessages()
		|| (channel && !channel->amIn());
	return deletedNotSaved
		&& !history->isForum()
		&& !peer->isMonoforum()
		&& !peer->isSelf()
		&& history->blocks.empty()
		&& !history->delegateMixin()->hasCurrent()
		&& !keep.contains(history)
		&& !history->maybeMessages()
		&& !playing.contains(peer->id);
}

struct EvictionBatch {
	base::weak_ptr<Main::Session> session;
	std::vector<PeerId> peers;
};

struct EvictionPass {
	EvictionPlan plan;
	std::vector<EvictionBatch> batches;
	int remaining = kEvictPerPass;
	int historyRemaining = kEvictPerHistory;
};

[[nodiscard]] auto ActiveHistories(not_null<Main::Session*> session) {
	auto keep = base::flat_set<not_null<History*>>();
	const auto add = [&](PeerData *peer) {
		if (peer) {
			if (const auto h = session->data().historyLoaded(peer)) {
				keep.emplace(h);
			}
		}
	};
	for (const auto &controller : session->windows()) {
		if (const auto h = controller->activeChatCurrent().owningHistory()) {
			keep.emplace(h);
			add(h->peer->migrateFrom());
			add(h->peer->migrateToOrMe());
		}
	}
	return keep;
}

void ContinueEviction(std::shared_ptr<EvictionPass> pass) {
	if (Core::Quitting() || !Enabled(Feature::BackgroundTrim) || !AllWindowsHidden()) {
		Trimming = false;
		return;
	}
	if (pass->batches.empty() || pass->remaining <= 0 || AyuForward::isAnyForwarding()) {
		Trimming = false;
		ReleaseToSystem();
		Released = BeforeTrim - WorkingMiB();
		return;
	}
	const auto deadline = crl::now() + 4;
	auto &batch = pass->batches.back();
	if (const auto session = batch.session.get()) {
		const auto keep = ActiveHistories(session);
		auto playing = base::flat_set<PeerId>();
		const auto player = Media::Player::instance();
		for (const auto type : { AudioMsgId::Type::Song, AudioMsgId::Type::Voice }) {
			if (const auto peer = player->current(type).contextId().peer) {
				playing.emplace(peer);
			}
		}
		auto budget = std::min(pass->remaining, kEvictPerSlice);
		while (!batch.peers.empty() && budget > 0) {
			const auto history = session->data().historyLoaded(batch.peers.back());
			const auto limit = std::min(budget, pass->historyRemaining);
			auto count = 0;
			if (history && CanEvictFrom(history, keep, playing)) {
				ActiveEviction = &pass->plan;
				const auto reset = gsl::finally([] { ActiveEviction = nullptr; });
				count = history->evictForMemory(kEvictKeepNewest, kEvictMinAge, limit);
			}
			// A complete album may exceed the requested slice.
			Evicted += count;
			budget -= count;
			pass->remaining -= count;
			pass->historyRemaining -= count;
			if (count < limit || pass->historyRemaining <= 0) {
				pass->plan = {};
				batch.peers.pop_back();
				pass->historyRemaining = kEvictPerHistory;
			}
			if (crl::now() >= deadline) {
				break;
			}
		}
	}
	if (!batch.session || batch.peers.empty()) {
		pass->plan = {};
		pass->historyRemaining = kEvictPerHistory;
		pass->batches.pop_back();
	}
	QTimer::singleShot(10, [pass] { ContinueEviction(pass); });
}

// Returns false when nothing was started: quitting or a pass is running.
bool Trim() {
	if (Core::Quitting() || Trimming) {
		return false;
	}
	Trimming = true;
	BeforeTrim = WorkingMiB();
	Evicted = 0;
	LastTrim = QDateTime::currentDateTime();
	TrimRequestsStream().fire({});
	const auto pass = std::make_shared<EvictionPass>();
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			// Chats shown in a window keep their messages views.
			const auto keep = ActiveHistories(session);
			session->data().histories().unloadNotShown(keep);
			session->data().destroyDetachedDeletedItems();
			auto &batch = pass->batches.emplace_back();
			batch.session = base::make_weak(session);
			session->data().histories().enumerate([&](not_null<History*> h) {
				if (h->blocks.empty() && !keep.contains(h)) {
					batch.peers.push_back(h->peer->id);
				}
			});
			session->data().unloadAllHeavyViewParts();
		}
	}
	Ui::Emoji::UnloadLazySprites();
	AyuDatabase::releaseMemory();
	// Some of the unloaded media is destroyed later on the main thread.
	crl::on_main([pass] { ContinueEviction(pass); });
	return true;
}

} // namespace

void ClearIdleCaches() {
	if (Core::Quitting()) {
		return;
	}
	TrimRequestsStream().fire({});
	Ui::Emoji::UnloadLazySprites();
	AyuDatabase::releaseMemory();
	// The user asked for it, so the working set is emptied as well.
	// Some of the unloaded media is destroyed later on the main thread.
	crl::on_main([] {
		if (!Core::Quitting()) {
			ReleaseToSystem(true);
		}
	});
}

void SampleResources() {
	const auto now = crl::now();
	const auto ram = WorkingMiB();
	const auto limit = std::array{ 0, 300, 500, 750, 1024 }[Choice(Option::Budget)];
	auto battery = false;
	auto high = false;
	auto cpu = 0.;
#ifdef Q_OS_WIN
	auto power = SYSTEM_POWER_STATUS();
	battery = Enabled(Feature::Battery) && GetSystemPowerStatus(&power) && !power.ACLineStatus;
	auto memory = MEMORYSTATUSEX();
	memory.dwLength = sizeof(memory);
	high = Enabled(Feature::AdaptiveRam) && GlobalMemoryStatusEx(&memory)
		&& memory.dwMemoryLoad >= 85;
	if (Enabled(Feature::Monitor)) {
		auto created = FILETIME(), finished = FILETIME(), kernel = FILETIME(), user = FILETIME();
		if (GetProcessTimes(GetCurrentProcess(), &created, &finished, &kernel, &user)) {
			const auto ticks = [](FILETIME t) {
				return (uint64(t.dwHighDateTime) << 32) + t.dwLowDateTime;
			};
			static auto stamp = crl::time(0);
			static auto last = uint64(0);
			const auto total = ticks(user) + ticks(kernel);
			if (stamp && now > stamp) {
				cpu = (total - last) / (100. * (now - stamp)
					* std::max(QThread::idealThreadCount(), 1));
			}
			last = total;
			stamp = now;
		}
	}
#endif
	static auto limited = false;
	limited = (limit && ram > (limited ? limit * 9 / 10 : limit))
		|| high;
	UpdatePressure(limited || battery);
	static const auto original = QPixmapCache::cacheLimit();
	static auto lastLimit = original;
	const auto budget = SavingResources() ? std::max(1, original / 2) : original;
	if (budget != lastLimit) {
		QPixmapCache::setCacheLimit(budget);
		lastLimit = budget;
	}
	if (Enabled(Feature::Monitor)) {
		Samples.push_back({ now, ram, cpu });
		while (!Samples.empty() && (Samples.size() > 120 || Samples.front().time < now - 3600000)) {
			Samples.pop_front();
		}
	} else {
		Samples.clear();
	}
}

QString UsageHistory() {
	if (Samples.empty() || !Enabled(Feature::Monitor)) {
		return {};
	}
	// Only the resources dialog and diagnostics display these counts.
	// Avoid walking every account on each background sampling tick.
	static auto countedAt = crl::time(0);
	static auto histories = 0;
	static auto views = 0;
	if (!countedAt || countedAt != Samples.back().time) {
		countedAt = Samples.back().time;
		histories = views = 0;
		for (const auto &[index, account] : Core::App().domain().accounts()) {
			if (const auto session = account->maybeSession()) {
				session->data().histories().enumerate([](not_null<History*> h) {
					++histories;
					for (const auto &block : h->blocks) {
						views += int(block->messages.size());
					}
				});
			}
		}
	}
	auto chart = [](bool cpu) {
		const auto levels = u"▁▂▃▄▅▆▇█"_q;
		auto high = 0.;
		auto result = QString();
		const auto value = [=](const Measurement &s) { return cpu ? s.cpu : double(s.ram); };
		for (const auto &s : Samples) {
			high = std::max(high, value(s));
		}
		const auto step = (Samples.size() + 23) / 24;
		for (auto i = size_t(0); i < Samples.size(); i += step) {
			auto peak = 0.;
			for (auto j = i; j < std::min(i + step, Samples.size()); ++j) {
				peak = std::max(peak, value(Samples[j]));
			}
			result += levels.at(high ? int(7 * peak / high) : 0);
		}
		return result + u" · "_q + QString::number(high, 'f', cpu ? 2 : 0);
	};
	return u"\nПики за %1 мин\nОЗУ %2 МиБ\nCPU %3 %\nИсторий %4 · сообщений в блоках %5"_q
		.arg((Samples.back().time - Samples.front().time) / 60000)
		.arg(chart(false), chart(true)).arg(histories).arg(views);
}

QString DiagnosticText() {
	auto text = u"Shade 7.5.1\n"_q + PerformanceSummary() + u"\n\nage_seconds,ram_mib,cpu_percent\n"_q;
	if (Enabled(Feature::Monitor)) {
		for (const auto &sample : Samples) {
			text += u"%1,%2,%3\n"_q.arg((crl::now() - sample.time) / 1000)
				.arg(sample.ram).arg(sample.cpu, 0, 'f', 3);
		}
	}
	return text;
}

QString PerformanceSummary() {
	auto text = QString();
#ifdef Q_OS_WIN
	auto counters = PROCESS_MEMORY_COUNTERS_EX();
	if (GetProcessMemoryInfo(GetCurrentProcess(),
			reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters))) {
		text += u"Пик ОЗУ · %1 МиБ\n"_q.arg(qulonglong(counters.PeakWorkingSetSize >> 20));
		text += u"Оперативная память · %1 МиБ\nЧастная память · %2 МиБ\n"_q
			.arg(qulonglong(counters.WorkingSetSize >> 20))
			.arg(qulonglong(counters.PrivateUsage >> 20));
	}
	auto created = FILETIME(), exited = FILETIME(), kernel = FILETIME(), user = FILETIME();
	if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
		const auto ticks = [](FILETIME t) {
			return (uint64(t.dwHighDateTime) << 32) + t.dwLowDateTime;
		};
		const auto total = ticks(kernel) + ticks(user);
		const auto now = crl::now();
		static auto previous = uint64(0);
		static auto stamp = crl::time(0);
		if (stamp && now > stamp) {
			const auto ratio = (total - previous) / (100. * (now - stamp)
				* std::max(QThread::idealThreadCount(), 1));
			text += u"Процессор · %1 %\n"_q.arg(ratio, 0, 'f', 1);
		}
		previous = total;
		stamp = now;
	}
#endif
	const auto db = u"./tdata/ayudata.db"_q;
	text += u"База журнала · %1 МиБ\nФайл WAL · %2 МиБ\n"_q
		.arg(QFileInfo(db).size() >> 20)
		.arg(QFileInfo(db + u"-wal"_q).size() >> 20);
	text += LastTrim.isValid()
		? u"Очистка · %1, выгружено сообщений: %2"_q
			.arg(LastTrim.toString(u"HH:mm:ss"_q)).arg(Evicted)
		: u"Автоочистки ещё не было"_q;
	text += u"\nКеш Qt · лимит %1 КиБ\nЗапуск до инициализации Shade · %2 мс"_q
		.arg(QPixmapCache::cacheLimit()).arg(StartupMs);
	if (LastTrim.isValid() && !Trimming) {
		text += u"\nСнижение рабочего набора · %1 МиБ"_q.arg(Released);
	}
	text += u"\nВидеоаватары · %1\nФото · %2, документы · %3\nПовторы фото · %4 (%5 МиБ за сеанс)"_q
		.arg(Metrics::AvatarPlayers.load()).arg(Metrics::PhotoViews.load())
		.arg(Metrics::DocumentViews.load()).arg(Metrics::SharedHits.load())
		.arg(Metrics::SharedBytes.load() >> 20);
	return text + UsageHistory() + u"\n\nПоследние прямые подключения"_q + RouteSummary();
}

void StartMemoryTrimmer(rpl::lifetime &lifetime) {
#ifdef Q_OS_WIN
	auto created = FILETIME(), exitTime = FILETIME(), kernel = FILETIME(), user = FILETIME();
	if (GetProcessTimes(GetCurrentProcess(), &created, &exitTime, &kernel, &user)) {
		auto now = FILETIME();
		GetSystemTimeAsFileTime(&now);
		const auto ticks = [](FILETIME t) {
			return (uint64(t.dwHighDateTime) << 32) + t.dwLowDateTime;
		};
		StartupMs = int((ticks(now) - ticks(created)) / 10000);
	}
#endif
	struct State {
		base::Timer timer;
		crl::time lastTrim = 0;
		crl::time hiddenSince = 0;
		bool trimmed = false;
	};
	const auto state = lifetime.make_state<State>();
	const auto network = base::NetworkReachability::Instance();
	network->availableChanges() | rpl::on_next([network](bool available) {
		if (!available && Enabled(Feature::DirectWeb) && !Core::Quitting()) {
			ResetRoutes();
		}
	}, lifetime);

	// The windows are checked all the time: a minimized window does not
	// always make the app inactive, so the activation state is not enough.
	state->timer.setCallback([=] {
		if (Core::Quitting()) {
			return;
		}
		UpdateBackgroundState();
		SampleResources();
		if (SavingResources() && Enabled(Feature::BackgroundTrim) && !Trimming
			&& !InBackground() && !PlaysSound() && !AyuForward::isAnyForwarding()) {
			auto &domain = Core::App().domain();
			for (const auto &[index, account] : domain.accounts()) {
				if (account.get() != &domain.active()) {
					const auto session = account->maybeSession();
					if (session && session->windows().empty()) {
						session->data().unloadAllHeavyViewParts();
					}
				}
			}
		}
		static auto maintained = crl::time(0);
		if (InBackground() && Enabled(Feature::Maintenance)
			&& (!maintained || crl::now() - maintained > 24 * 3600000)) {
			maintained = crl::now();
			LogDb::Run(LogDb::Task::Optimize, 0, {}, [](QString) {});
		}
		if (!InBackground() || !Enabled(Feature::BackgroundTrim)) {
			state->trimmed = false;
			state->hiddenSince = 0;
			return;
		}
		if (!state->hiddenSince) {
			state->hiddenSince = crl::now();
		}
		const auto normalDelay = std::array{ 0, 30, 270 }[Profile()];
		const auto delay = SavingResources()
			? 0
			: (Enabled(Feature::FastBackgroundTrim)
				? std::min(normalDelay, 30)
				: normalDelay) * 1000;
		if (crl::now() - state->hiddenSince < delay) {
			return;
		}
		// A pass that is still running does not count as a new trim.
		if ((!state->trimmed
			|| (crl::now() - state->lastTrim >= (SavingResources() ? kTrimAgainDelay / 3 : kTrimAgainDelay)))
			&& Trim()) {
			state->trimmed = true;
			state->lastTrim = crl::now();
		}
	});
	state->timer.callEach(kCheckDelay);
}

} // namespace Shade
