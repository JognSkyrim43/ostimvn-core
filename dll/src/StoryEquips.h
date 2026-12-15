#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

// The equip objects (OStim's OActor.EquipObject types: toys, plugs, rings, a strap-on) the playing story has put on
// and not taken off, per actor. A beat's `positions` makes OStim NG migrate the thread (Scene::Positions): OStim
// takes the old thread's equip objects off and the new thread starts with none, so OStim VN puts these back on the
// same actors (by FormID, never by slot: the migration reorders the slots). OStim's type names are case-insensitive
// (it lowercases them), and equipping a type that is already on does nothing, so a story that re-equips the same
// item on a later beat keeps one entry and one item.
namespace OSV::StoryEquips
{
	inline std::string Fold(std::string a_type)
	{
		for (auto& c : a_type)
			if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
		return a_type;
	}

	class Ledger
	{
	public:
		void Equip(std::uint32_t a_actor, const std::string& a_type)
		{
			if (!a_type.empty()) _on[a_actor].insert(Fold(a_type));
		}

		void Unequip(std::uint32_t a_actor, const std::string& a_type)
		{
			const auto it = _on.find(a_actor);
			if (it == _on.end()) return;
			it->second.erase(Fold(a_type));
			if (it->second.empty()) _on.erase(it);
		}

		void Clear() { _on.clear(); }

		// (actor FormID, type) for every item still on, in a stable order
		std::vector<std::pair<std::uint32_t, std::string>> Items() const
		{
			std::vector<std::pair<std::uint32_t, std::string>> out;
			for (const auto& [actor, types] : _on)
				for (const auto& t : types) out.emplace_back(actor, t);
			return out;
		}

	private:
		std::map<std::uint32_t, std::set<std::string>> _on;
	};
}
