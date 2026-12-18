#pragma once

#include "shade/shade_performance.h"
#include <crl/crl_queue.h>
#include <crl/crl_on_main.h>
#include <deque>
#include <memory>

namespace Shade {

// Reserve space before requesting cache bytes. Waiting requests retain only
// ids, guards and callbacks, never a buffer. All accounting is on the UI
// thread; the last consumer can release its reservation on any thread.
struct DecodeReservation;
using DecodeTicket = std::shared_ptr<DecodeReservation>;
using StartDecodeRead = FnMut<void(DecodeTicket)>;

struct DecodeReservation final {
	explicit DecodeReservation(int64 size) : bytes(size) {}
	~DecodeReservation();
	const int64 bytes;
};

namespace DecodeQueue {
struct Pending {
	int64 bytes;
	StartDecodeRead start;
};
struct State {
	std::deque<Pending> waiting;
	int64 used = 0;
};
inline State &Current() {
	static const auto state = new State();
	return *state;
}
inline void Pump() {
	auto &state = Current();
	const auto budget = int64(SavingResources() ? 16 : 32) * 1024 * 1024;
	while (!state.waiting.empty()) {
		const auto size = state.waiting.front().bytes;
		// An oversized source must still make progress, alone.
		if (state.used && size > budget - state.used) {
			break;
		}
		auto next = std::move(state.waiting.front().start);
		state.waiting.pop_front();
		state.used += size;
		next(std::make_shared<DecodeReservation>(size));
	}
}
} // namespace DecodeQueue

inline DecodeReservation::~DecodeReservation() {
	crl::on_main([size = bytes] {
		DecodeQueue::Current().used -= size;
		DecodeQueue::Pump();
	});
}

inline void ReadForDecode(int64 reserve, StartDecodeRead start) {
	if (reserve <= 0 || !Enabled(Feature::BoundDecodeQueue)) {
		start(nullptr);
		return;
	}
	DecodeQueue::Current().waiting.push_back({ reserve, std::move(start) });
	DecodeQueue::Pump();
}

inline crl::queue &ImageDecodeQueue() {
	static const auto result = new crl::queue();
	return *result;
}

template <typename Callback>
void DecodeImage(Callback &&callback) {
	if (SavingResources()) {
		ImageDecodeQueue().async(std::forward<Callback>(callback));
	} else {
		crl::async(std::forward<Callback>(callback));
	}
}

} // namespace Shade
