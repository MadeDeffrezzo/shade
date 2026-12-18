#pragma once

namespace Shade {

enum class Feature {
	DialogVideo, ChatVideo, DialogMotion, LogPictures, CompactLog,
	PageLog, BackgroundTrim, PressureTrim, WebSocket, WebAlternates,
	SecureHttp, RememberRoute, DirectWeb, LimitAvatarFps,
	SlideChats, SendAnimation, BlurWallpaper, Translucent, CompactDialogs,
	StaticScroll, PauseMedia, SimpleScroll, Minimal, AdaptiveRam, Battery,
	WeakDevice, LowPreload, Maintenance, Monitor, AdaptiveRoute, FullText, SharePhotos,
	PruneVideoAvatars, TrimUserpics, LightPhotoPreload,
	SmallVideoThreads, BoundDecodeQueue, BatchRepaints,
	FastBackgroundTrim, WarnOpenMiniApp, Count
};

enum class Option { Budget, Fps, Revisions, Route, MediaRoute, Count };
[[nodiscard]] int Choice(Option key);
void Choose(Option key, int index);
bool SavingResources();
void UpdatePressure(bool active);
int Recommended(int dc, bool media, int round);
void RouteAttempt(int dc, int route, bool success, int ms);
QString DiagnosticText();
void SampleResources();
QString UsageHistory();
[[nodiscard]] bool ScrollEffectsEnabled();
[[nodiscard]] bool Enabled(Feature feature);
void SetEnabled(Feature feature, bool value);
[[nodiscard]] int Profile();
void SetProfile(int value);
[[nodiscard]] int PreferredRoute(int dc);
void RecordRoute(int dc, int route, int latency);
[[nodiscard]] QString PerformanceSummary();
[[nodiscard]] QString RouteSummary();
void ClearIdleCaches();
void ResetRoutes();

} // namespace Shade
