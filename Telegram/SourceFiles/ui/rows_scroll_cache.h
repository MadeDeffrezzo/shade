/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/flat_map.h"
#include "base/timer.h"

namespace Ui {

class RowsScrollCache final {
public:
	explicit RowsScrollCache(Fn<void()> stopped);

	void markScrolling();
	[[nodiscard]] bool scrolling() const {
		return _scrolling;
	}
	[[nodiscard]] bool empty() const {
		return _images.empty();
	}
	[[nodiscard]] bool tryPaintCached(
		QPainter &p,
		uint64 rowId,
		QSize physicalSize) const;

	template <typename PaintToImage>
	void paintRow(
			QPainter &p,
			uint64 rowId,
			QSize physicalSize,
			int ratio,
			PaintToImage &&paintToImage) {
		if (!tryPaintCached(p, rowId, physicalSize)) {
			paintNewRow(p, rowId, physicalSize, ratio, paintToImage);
		}
	}

	template <typename PaintToImage>
	void paintNewRow(
			QPainter &p,
			uint64 rowId,
			QSize physicalSize,
			int ratio,
			PaintToImage &&paintToImage) {
		if ((_images.size() > kLimit || _memory > kMemoryLimit)
			&& !_images.contains(rowId)) {
			clear();
		}
		auto image = QImage(physicalSize, QImage::Format_RGB32);
		image.setDevicePixelRatio(ratio);
		paintToImage(image);
		p.drawImage(0, 0, image);
		auto &slot = _images[rowId];
		_memory += image.sizeInBytes() - slot.sizeInBytes();
		slot = std::move(image);
	}

	void invalidate(uint64 rowId);
	void clear();

private:
	static constexpr auto kLimit = 256;
	static constexpr auto kMemoryLimit = 32 * 1024 * 1024;

	base::flat_map<uint64, QImage> _images;
	base::Timer _stopTimer;
	int64 _memory = 0;
	bool _scrolling = false;

};

} // namespace Ui
