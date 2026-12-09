#pragma once

namespace OSV
{
	// A story that failed (the Director's FAIL: furniture refused, a scene it could not reach...) leaves the thread it
	// cannot play on. When OStim VN started that thread it ends it, so the menu closes and the actors are released. A
	// thread the player started in OStim itself (Show = all) is handed back running.
	constexpr bool EndThreadAfterFailure(bool a_failed, bool a_completed, bool a_owned) { return a_failed && !a_completed && a_owned; }

	static_assert(EndThreadAfterFailure(true, false, true));
	static_assert(!EndThreadAfterFailure(true, false, false));
	static_assert(!EndThreadAfterFailure(false, false, true));
	static_assert(!EndThreadAfterFailure(true, true, true));
}
