/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "shade/shade_performance.h"
#include "ui/rows_scroll_cache.h"
#include <QtGui/QPainter>

namespace Ui {
namespace {

constexpr auto kStopTimeout = std::array{ 80, 120, 180 };

} // namespace

RowsScrollCache::RowsScrollCache(Fn<void()> stopped) {
	_stopTimer.setCallback([=] {
		_scrolling = false;
		clear();
		stopped();
	});
}

void RowsScrollCache::markScrolling() {
	const auto profile = Shade::SavingResources() ? 0 : Shade::Profile();
	if (!profile && _memory >= kMemoryLimit / 2) {
		clear();
	}
	_scrolling = true;
	_stopTimer.callOnce(kStopTimeout[profile]);
}

bool RowsScrollCache::tryPaintCached(
		QPainter &p,
		uint64 rowId,
		QSize physicalSize) const {
	const auto i = _images.find(rowId);
	if (i == end(_images) || i->second.size() != physicalSize) {
		return false;
	}
	p.drawImage(0, 0, i->second);
	return true;
}

void RowsScrollCache::invalidate(uint64 rowId) {
	if (const auto i = _images.find(rowId); i != end(_images)) {
		_memory -= i->second.sizeInBytes();
		_images.erase(i);
	}
}

void RowsScrollCache::clear() {
	_images.clear();
	_memory = 0;
}

} // namespace Ui
