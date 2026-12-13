#pragma once
#include <algorithm>
#include <cstddef>
#include <optional>
#include <vector>

// The swap at the end of a seated watch (SceneSwap.cpp; docs/api.md section 12, "Swap places"): one NPC leaves the
// main scene for the seat and the player takes their place. Pure parts, tested in dll/tests/SwapPlan.cpp.
namespace OSV::SwapPlan
{
	// The main thread's slots after the swap: the player takes the leaver's slot and everyone else keeps theirs (OStim's
	// MigrateThread with the same actor count keeps the order it is given). Only main-thread actors count: the leaver is
	// bound to the next story's seat role on its own (by FormID), never sorted into a slot. nullopt when the leaver is not
	// in the thread, or the player already is.
	template <class A>
	std::optional<std::vector<A>> Arrange(const std::vector<A>& a_live, const A& a_leaver, const A& a_player)
	{
		if (a_leaver == a_player || std::ranges::find(a_live, a_player) != a_live.end()) return std::nullopt;
		const auto it = std::ranges::find(a_live, a_leaver);
		if (it == a_live.end()) return std::nullopt;
		auto out = a_live;
		out[static_cast<std::size_t>(it - a_live.begin())] = a_player;
		return out;
	}

	// A slot's sex ('M', 'F', '*' any) takes an actor's sex as OStim fills slots ('M', 'F', 'B': a female OStim lets take
	// either sex's slot)
	constexpr bool SexFits(char a_slot, char a_actor) { return a_actor == 'B' || a_slot == '*' || a_slot == a_actor; }

	enum class Mode { Same, Rebuild };

	// Same: the live node takes the new actors as they stand (every slot's sex here; its types and actor requirements are
	// a_restFits), so OStim's migration keeps the node. Rebuild: the main thread is stopped and started again. OStim's
	// migration never checks the sexes itself: it would play a wrong-sex node.
	inline Mode ModeFor(const std::vector<char>& a_nodeSexes, const std::vector<char>& a_actorSexes, bool a_restFits)
	{
		if (!a_restFits || a_nodeSexes.empty() || a_nodeSexes.size() != a_actorSexes.size()) return Mode::Rebuild;
		for (std::size_t i = 0; i < a_nodeSexes.size(); ++i)
			if (!SexFits(a_nodeSexes[i], a_actorSexes[i])) return Mode::Rebuild;
		return Mode::Same;
	}

	constexpr const char* ModeName(Mode a_mode) { return a_mode == Mode::Same ? "same" : "rebuild"; }
}
