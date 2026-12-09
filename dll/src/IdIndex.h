#pragma once

#include <algorithm>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace OSV
{
	// Fold ASCII identifier letters independently of the process locale.
	inline std::string FoldId(std::string_view a_id)
	{
		std::string key(a_id);
		for (auto& c : key)
			if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
		return key;
	}

	// Add in load order. An exact spelling always wins, even in an ambiguous group.
	class IdIndex
	{
	public:
		// Returns the first spelling only when a second distinct spelling makes the group ambiguous.
		std::string Add(const std::string& a_id)
		{
			auto& ids = _ids[FoldId(a_id)];
			if (std::ranges::find(ids, a_id) != ids.end()) return {};
			ids.push_back(a_id);
			return ids.size() == 2 ? ids.front() : std::string();
		}

		std::string Resolve(const std::string& a_id) const
		{
			if (const auto id = Find(a_id)) return *id;
			return a_id;
		}

		const std::string* Find(const std::string& a_id) const
		{
			const auto it = _ids.find(FoldId(a_id));
			if (it == _ids.end()) return nullptr;
			const auto& ids = it->second;
			const auto exact = std::ranges::find(ids, a_id);
			return exact == ids.end() ? &ids.front() : &*exact;
		}

	private:
		std::map<std::string, std::vector<std::string>> _ids;
	};
}
