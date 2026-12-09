#pragma once

#include "IdIndex.h"

#include <optional>
#include <utility>

namespace OSV
{
	class QuestEventNames
	{
	public:
		void AddPack(const std::string& a_pack) { _packs.Add(a_pack); }

		void Add(const std::string& a_pack, const std::string& a_event)
		{
			AddPack(a_pack);
			_events[a_pack].Add(a_event);
		}

		std::optional<std::pair<std::string, std::string>> Resolve(const std::string& a_pack, const std::string& a_event) const
		{
			const auto pack = _packs.Resolve(a_pack);
			const auto events = _events.find(pack);
			if (events == _events.end()) return std::nullopt;
			const auto event = events->second.Find(a_event);
			if (!event) return std::nullopt;
			return std::pair{ pack, *event };
		}

	private:
		IdIndex _packs;
		std::map<std::string, IdIndex> _events;
	};
}
