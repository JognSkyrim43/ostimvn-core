#pragma once
// Whether a scene's furniture fits the running thread (SceneNavigate.cpp JumpToNode: jumps, prop fallbacks, the replay
// warp). Pure, so dll/tests can run it; the type tree comes in as a predicate (Scenes::FurnitureChildOf in the DLL).
#include <functional>
#include <optional>
#include <string>

namespace OSV::FurnitureFit
{
	// a_childOf(type, of): OStim's isChildOf (type is `of` or one of its subtypes; "" and "none" are the root).
	using ChildOf = std::function<bool(const std::string&, const std::string&)>;

	inline bool IsNone(const std::string& a_type)
	{
		return a_type.empty() || ((a_type.size() == 4) && (a_type[0] | 0x20) == 'n' && (a_type[1] | 0x20) == 'o' &&
		                             (a_type[2] | 0x20) == 'n' && (a_type[3] | 0x20) == 'e');
	}

	// "" when a scene for a_want furniture may play; else why not ("is for a doublebed, the thread is on a singlebed").
	// With the thread's own furniture type known (a_thread), OStim's navigation rule decides: the thread's type must be
	// the scene's type or a subtype of it. A singlebed and a doublebed are siblings under "bed": neither takes the
	// other's scenes; both take "bed" and standing ("none") scenes; a thread with no furniture takes no furniture scene.
	// Only when the thread's type is unknown does the running scene's type (a_running) stand in, loosely: refused only
	// when neither is a child of the other (a "bed" scene may be on a doublebed).
	inline std::string Refusal(const std::string& a_want, const std::optional<std::string>& a_thread,
		const std::optional<std::string>& a_running, const ChildOf& a_childOf)
	{
		const auto wantText = IsNone(a_want) ? std::string(" is for no furniture") : " is for a " + a_want;
		if (a_thread) {
			if (IsNone(*a_thread)) return IsNone(a_want) ? std::string() : wantText + ", the thread has no furniture";
			if (a_childOf(*a_thread, a_want)) return {};
			return wantText + ", the thread is on a " + *a_thread;
		}
		if (a_running && !a_childOf(*a_running, a_want) && !a_childOf(a_want, *a_running))
			return wantText + ", the running scene " + (IsNone(*a_running) ? std::string("has no furniture") : "is on a " + *a_running);
		return {};
	}
}
