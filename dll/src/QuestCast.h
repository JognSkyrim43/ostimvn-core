#pragma once

#include "IdIndex.h"
#include <nlohmann/json.hpp>

namespace OSV
{
	// The speaker is already in the conversation. Resolve the other named actors using each role's radius.
	template <class Actor, class FindNearby>
	std::vector<Actor*> ResolveQuestCast(const nlohmann::json& a_story, Actor* a_speaker, std::string_view a_speakerId, FindNearby a_findNearby)
	{
		std::vector<Actor*> actors;
		if (!a_speaker) return actors;
		actors.push_back(a_speaker);
		if (!a_story.is_object() || !a_story.contains("cast") || !a_story["cast"].is_object()) return actors;
		const auto& requirements = a_story.value("requires", nlohmann::json::object());
		const auto nearby = requirements.is_object() ? requirements.value("nearby", nlohmann::json::object()) : nlohmann::json::object();
		const auto speakerId = FoldId(a_speakerId);
		for (const auto& [role, entry] : a_story["cast"].items()) {
			if (!entry.is_object() || !entry.contains("id") || !entry["id"].is_string() || entry.value("optional", false)) continue;
			const auto& id = entry["id"].get_ref<const std::string&>();
			if (id == "player" || FoldId(id) == speakerId || actors.size() >= 4) continue;
			const float radius = nearby.is_object() && nearby.contains(role) && nearby[role].is_number() ? nearby[role].get<float>() : 2000.0f;
			if (const auto actor = a_findNearby(id, radius); actor && std::ranges::find(actors, actor) == actors.end())
				actors.push_back(actor);
		}
		return actors;
	}
}
