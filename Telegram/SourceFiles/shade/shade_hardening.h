/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Shade {

// Process-wide exploit mitigations, called first thing in main().
void HardenProcess();

} // namespace Shade
