#pragma once

#include <cstddef>
#include <initializer_list>
#include <string_view>

namespace OSV::Bystanders
{
	inline constexpr std::size_t kSlots = 32;

	inline bool AudienceRole(std::string_view a_role)
	{
		for (const auto word : { std::string_view("onlooker"), std::string_view("bystander"),
				 std::string_view("watcher"), std::string_view("spectator"), std::string_view("audience") }) {
			if (!a_role.starts_with(word)) continue;
			auto suffix = a_role.substr(word.size());
			if (suffix.starts_with('s')) suffix.remove_prefix(1);
			if (suffix.empty() || suffix.front() == '_' || suffix.front() == '-' ||
				(suffix.front() >= '0' && suffix.front() <= '9')) return true;
		}
		return false;
	}

	struct Protection
	{
		bool cast;
		bool follower;
		bool spectator;
		bool currentSpeaker;
		bool sceneOrAlias;
		bool essentialOrProtected;
		bool child;
		bool guard;
		bool horseOrCreature;
		bool combatOrHostile;

		bool Eligible() const
		{
			return !(cast || follower || spectator || currentSpeaker || sceneOrAlias || essentialOrProtected || child || guard || horseOrCreature || combatOrHostile);
		}
	};

	class Session
	{
	public:
		void Start(bool a_enabled, bool a_public) { _active = a_enabled && !a_public; }

		// A threat or a newly protected actor ends the session for this run, even if the danger passes.
		bool Continue(bool a_enabled, bool a_threat, bool a_protected)
		{
			_active = _active && a_enabled && !a_threat && !a_protected;
			return _active;
		}

		void End() { _active = false; }
		bool Active() const { return _active; }

	private:
		bool _active = false;
	};
}
