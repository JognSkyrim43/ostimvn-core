#pragma once

#include <algorithm>
#include <ranges>

namespace OSV::SceneFallback
{
	// Eligibility can depend on live furniture and actors. Only check the
	// prop plugin for playable candidates, in the order the author supplied.
	template <std::ranges::forward_range Scenes, class Eligible, class HasProps>
	auto FirstPlayable(const Scenes& a_scenes, Eligible a_eligible, HasProps a_hasProps)
	{
		return std::ranges::find_if(a_scenes, [&](const auto& candidate) {
			return a_eligible(candidate) && a_hasProps(candidate);
		});
	}
}
