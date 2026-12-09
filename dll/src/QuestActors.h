#pragma once

#include "IdIndex.h"

namespace OSV
{
	struct QuestNpc
	{
		std::string id, ref;
	};

	class QuestActors
	{
	public:
		void Add(const std::string& a_key, QuestNpc a_npc)
		{
			_ids.Add(a_key);
			_npcs[a_key] = std::move(a_npc);
		}

		const QuestNpc* Find(const std::string& a_key) const
		{
			const auto it = _npcs.find(a_key);
			return it == _npcs.end() ? nullptr : &it->second;
		}

		std::string ResolveNearbyId(const std::string& a_id) const
		{
			if (a_id.find('|') != std::string::npos || a_id.find(':') == std::string::npos) return a_id;
			const auto npc = Find(_ids.Resolve(a_id));
			return npc ? npc->id : std::string();
		}

	private:
		IdIndex _ids;
		std::map<std::string, QuestNpc> _npcs;
	};
}
