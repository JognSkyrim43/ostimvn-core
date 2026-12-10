#include "PCH.h"
#include "QuestMarkers.h"

#include <cstring>

namespace OSV::QuestMarkers
{
	namespace
	{
		std::mutex g_lock;
		std::vector<RE::ObjectRefHandle> g_cast;

		RE::ObjectRefHandle& ResolveTarget(RE::TESQuestTarget* a_target, RE::ObjectRefHandle& a_result,
			bool a_allowPickUpActor, const RE::TESQuest* a_quest)
		{
			auto& target = a_target->GetTargetRef(a_result, a_allowPickUpActor, a_quest);
			const std::scoped_lock lock(g_lock);
			if (target && std::ranges::find(g_cast, target) != g_cast.end()) target.reset();
			return target;
		}
	}

	void SetCast(std::span<const RE::ActorHandle> a_cast)
	{
		const std::scoped_lock lock(g_lock);
		g_cast.assign(a_cast.begin(), a_cast.end());
	}

	void Install()
	{
		// HUDMarkerManager::UpdateQuests resolves the objective reference before routing it or calling AddMarker.
		// An empty reference skips this target for both the compass and the floating marker. The objective,
		// its aliases and the player's tracking choices remain owned by Skyrim, including across saves.
		const auto update = REL::VariantID(50826, 51691, 0x8B2BD0).address();
		const auto resolve = RELOCATION_ID(24815, 25284).address();   // TESQuestTarget::GetTargetRef
		const auto end = REL::VariantOffset(0x114, 0x180, 0x114).offset();   // up to the AddMarker call
		std::uintptr_t site = 0;
		for (std::uintptr_t at = update; at + 5 <= update + end; ++at) {
			const auto bytes = reinterpret_cast<const std::uint8_t*>(at);
			if (*bytes != 0xE8) continue;
			std::int32_t displacement;
			std::memcpy(&displacement, bytes + 1, sizeof(displacement));
			if (at + 5 + displacement != resolve) continue;
			if (site) {
				logger::warn("quest markers: multiple target calls in HUD marker update");
				return;
			}
			site = at;
		}
		if (!site) {
			logger::warn("quest markers: target call not found in HUD marker update");
			return;
		}
		SKSE::GetTrampoline().write_call<5>(site, ResolveTarget);
		logger::info("quest markers: HUD target filter installed");
	}
}
