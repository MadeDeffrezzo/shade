#pragma once

namespace Shade {

// The current synchronous call borrows this plan from the background trim pass.
struct EvictionPlan {
	std::vector<MsgId> newest;
	std::vector<MsgId> remaining;
};
inline thread_local EvictionPlan *ActiveEviction = nullptr;

} // namespace Shade
