#pragma once

#include <nlohmann/json.hpp>
#include <algorithm>
#include <regex>

namespace OSV::Summon
{
	inline constexpr std::size_t kMax = 4;

	struct Effect
	{
		std::string base, key, at;
		bool fx = true;
		bool dismiss = true;
	};

	inline std::string Parse(const nlohmann::json& a_value, std::vector<Effect>& a_out)
	{
		static const std::regex form(R"([^|]+\.(esm|esp|esl)\|[0-9a-f]{6})", std::regex::icase);
		static const std::regex key(R"([a-z][a-z0-9_-]{0,31})");
		const auto list = a_value.is_array() ? a_value : nlohmann::json::array({ a_value });
		if (list.empty() || list.size() > kMax) return "expected one summon or an array of 1 to 4 summons";
		std::vector<Effect> effects;
		for (const auto& item : list) {
			if (!item.is_object()) return "expected a summon object";
			for (const auto& [name, value] : item.items()) {
				if (name != "base" && name != "as" && name != "at" && name != "fx" && name != "dismiss")
					return "unknown summon field '" + name + "'";
				if (!value.is_string()) return "summon." + name + " must be a string";
			}
			Effect e{ item.value("base", ""), item.value("as", ""), item.value("at", "player") };
			if (!std::regex_match(e.base, form)) return "summon.base must be an NPC_ form ID (plugin|6 hex digits)";
			if (e.key == "player" || !std::regex_match(e.key, key)) return "summon.as must be a non-player actor key";
			if (!std::regex_match(e.at, key)) return "summon.at must be player or an actor key";
			const auto fx = item.value("fx", "conjure");
			if (fx != "conjure" && fx != "none") return "summon.fx must be conjure or none";
			const auto dismiss = item.value("dismiss", "end");
			if (dismiss != "end" && dismiss != "never") return "summon.dismiss must be end or never";
			if (std::ranges::any_of(effects, [&](const Effect& other) { return other.key == e.key; }))
				return "summon.as repeats actor key '" + e.key + "'";
			e.fx = fx == "conjure";
			e.dismiss = dismiss == "end";
			effects.push_back(std::move(e));
		}
		a_out = std::move(effects);
		return {};
	}
}
