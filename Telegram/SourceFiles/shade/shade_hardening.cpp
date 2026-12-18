/*
This file is part of Shade, a Telegram Desktop fork based on AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "shade/shade_hardening.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif // Q_OS_WIN

namespace Shade {

void HardenProcess() {
#ifdef Q_OS_WIN
	// Stop the process instead of continuing with a corrupted heap.
	HeapSetInformation(
		nullptr,
		HeapEnableTerminationOnCorruption,
		nullptr,
		0);

	// Randomize every allocation and move DLLs built without ASLR. Images
	// without relocations still load, so old shell extensions keep working.
	auto aslr = PROCESS_MITIGATION_ASLR_POLICY();
	aslr.EnableBottomUpRandomization = 1;
	aslr.EnableForceRelocateImages = 1;
	aslr.EnableHighEntropy = 1;
	SetProcessMitigationPolicy(ProcessASLRPolicy, &aslr, sizeof(aslr));

	// No DLLs from network shares or written by sandboxed processes.
	auto images = PROCESS_MITIGATION_IMAGE_LOAD_POLICY();
	images.NoRemoteImages = 1;
	images.NoLowMandatoryLabelImages = 1;
	SetProcessMitigationPolicy(
		ProcessImageLoadPolicy,
		&images,
		sizeof(images));
#endif // Q_OS_WIN
}

} // namespace Shade
