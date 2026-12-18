#pragma once

#include <atomic>

namespace Shade::Metrics {

inline std::atomic<int> AvatarPlayers = 0;
inline std::atomic<int> PhotoViews = 0;
inline std::atomic<int> DocumentViews = 0;
inline std::atomic<int64> SharedBytes = 0;
inline std::atomic<int> SharedHits = 0;

} // namespace Shade::Metrics
