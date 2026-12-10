#pragma once

#include <span>

namespace OSV::QuestMarkers
{
	void Install();
	void SetCast(std::span<const RE::ActorHandle> a_cast);
}
