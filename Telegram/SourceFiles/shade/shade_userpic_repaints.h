#pragma once

#include "base/timer.h"
#include "rpl/lifetime.h"
#include "data/data_peer_id.h"
#include "shade/shade_performance.h"
#include <algorithm>
#include <array>
#include <utility>
#include <span>
#include <vector>

namespace Shade {

// Coalesce bursts without postponing the last frame on a busy download.
inline auto DownloadRepaint(rpl::lifetime &lifetime, Fn<void()> repaint) {
	const auto timer = lifetime.make_state<base::Timer>();
	timer->setCallback(repaint);
	return [timer, repaint = std::move(repaint)] {
		if (!Enabled(Feature::BatchRepaints)) {
			timer->cancel();
			repaint();
		} else if (!timer->isActive()) {
			timer->callOnce(16);
		}
	};
}

// One pending frame per widget. Retain ids, never the peers or their players.
class UserpicRepaints final {
public:
	template <typename Callback>
	void request(PeerId id, Callback repaint) {
		const auto limit = Enabled(Feature::LimitAvatarFps);
		if (!limit && !Enabled(Feature::BatchRepaints)) {
			repaint(std::span<const PeerId>(&id, 1));
			return;
		}
		const auto i = std::lower_bound(_pending.begin(), _pending.end(), id);
		if (i == _pending.end() || *i != id) {
			_pending.insert(i, id);
		}
		if (_timer.isActive()) {
			return;
		}
		_timer.setCallback([this, repaint] {
			_last = crl::now();
			auto frame = std::exchange(_pending, {});
			repaint(std::span<const PeerId>(frame));
		});
		const auto interval = limit
			? std::array{ 34, 17, 12, 9 }[Choice(Option::Fps)]
			: 0;
		_timer.callOnce(std::max<crl::time>(1, _last + interval - crl::now()));
	}

private:
	std::vector<PeerId> _pending;
	crl::time _last = 0;
	base::Timer _timer;
};

} // namespace Shade
